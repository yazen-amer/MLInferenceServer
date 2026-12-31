"""Real CPU model control, failed replacement and reusable-workspace checks."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import http.client
import json
import os
from pathlib import Path
import shutil
import tempfile
import unittest

from integration import floats, free_port, request, start

TOKEN = 'local-test-admin-secret-at-least-32-bytes'


def control(port, path, token=TOKEN):
    connection = http.client.HTTPConnection('127.0.0.1', port, timeout=30)
    try:
        connection.request('POST', path, b'', {'Authorization': 'Bearer ' + token})
        response = connection.getresponse()
        return response.status, json.loads(response.read())
    finally:
        connection.close()


class Lifecycle(unittest.TestCase):
    def infer(self, port, index=0):
        status, body = request(port, 'POST', '/v1/models/resnet18/infer',
                               (ARGS.models/f'input-{index%4}.bin').read_bytes())
        if status == 200:
            reference = floats(ARGS.models/f'expected-{index%4}.bin')
            expected = sorted(range(1000), key=lambda i:(-reference[i],i))[:5]
            self.assertEqual([p['class_id'] for p in body['predictions']], expected)
        return status, body

    def test_admin_disabled_by_default(self):
        with tempfile.TemporaryFile() as log:
            port=free_port(); process=start(ARGS.binary,ARGS.models,port,log)
            try:
                self.assertEqual(control(port,'/admin/drain')[0],404)
                self.assertEqual(self.infer(port)[0],200)
            finally:
                process.terminate();process.wait(timeout=15)

    def test_drain_reload_rollback_and_concurrent_results(self):
        with tempfile.TemporaryDirectory() as directory, tempfile.TemporaryFile() as log:
            models=Path(directory); model=models/'resnet18.onnx'
            shutil.copyfile(ARGS.models/'resnet18.onnx',model)
            env={**os.environ,'MLSERVE_ADMIN_TOKEN':TOKEN}
            port=free_port();process=start(ARGS.binary,models,port,log,
                ('--http-handlers','16','--max-batch-size','4','--batch-delay-ms','2'),env=env)
            try:
                self.assertEqual(control(port,'/admin/drain','wrong')[0],401)
                self.assertEqual(control(port,'/admin/drain')[0],200)
                self.assertEqual(request(port,'GET','/readyz')[0],503)
                self.assertEqual(request(port,'GET','/healthz')[0],200)
                self.assertEqual(self.infer(port)[0],503)
                self.assertEqual(control(port,'/admin/resume')[0],200)
                replacement=models/'next.onnx'
                replacement.write_bytes(b'corrupt replacement')
                replacement.replace(model)
                self.assertEqual(control(port,'/admin/reload')[0],500)
                self.assertEqual(self.infer(port)[1]['model_generation'],1)
                self.assertEqual(request(port,'GET','/readyz')[0],200)
                shutil.copyfile(ARGS.models/'resnet18.onnx',replacement)
                replacement.replace(model)
                with ThreadPoolExecutor(max_workers=9) as pool:
                    requests=[pool.submit(self.infer,port,i) for i in range(8)]
                    loaded=pool.submit(control,port,'/admin/reload')
                    results=[future.result() for future in requests]
                    self.assertEqual(loaded.result()[0],200)
                self.assertTrue(all(status in (200,503) for status,_ in results))
                self.assertTrue(all(body['model_generation'] in (1,2) for status,body in results if status==200))
                self.assertEqual(self.infer(port)[1]['model_generation'],2)
                meta=request(port,'GET','/v1/model')[1]
                self.assertEqual(meta['inflight_requests'],0)
                self.assertEqual(meta['generation'],2)
                print(json.dumps({'concurrent_statuses':[s for s,_ in results],
                                  'generation_after_reload':meta['generation']}))
            finally:
                process.terminate();process.wait(timeout=15)

    def test_fixed_shape_workspace_capacity_stabilizes(self):
        for reuse in (0,1):
            with self.subTest(reuse=reuse), tempfile.TemporaryFile() as log:
                port=free_port();process=start(ARGS.binary,ARGS.models,port,log,
                    ('--inference-workers','1','--max-batch-size','1','--reuse-buffers',str(reuse)))
                try:
                    for index in range(12): self.assertEqual(self.infer(port,index)[0],200)
                    stats=request(port,'GET','/v1/model')[1]['workspace_stats']
                    self.assertEqual(stats['batch_calls'],12)
                    self.assertEqual(stats['capacity_growth_events'],2 if reuse else 24)
                    self.assertGreaterEqual(stats['max_single_worker_input_bytes'],602112)
                    self.assertGreaterEqual(stats['max_single_worker_output_bytes'],4000)
                    print(json.dumps({'reuse':reuse,'workspace_stats':stats}))
                finally:
                    process.terminate();process.wait(timeout=15)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--binary',type=Path,required=True)
    parser.add_argument('--models',type=Path,required=True)
    ARGS=parser.parse_args();ARGS.binary=ARGS.binary.resolve()
    unittest.main(argv=[__file__],verbosity=2)
