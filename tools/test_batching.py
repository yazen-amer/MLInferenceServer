"""Real dynamic-batch parity and per-request association; no synthetic inference."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from integration import floats, free_port, request, start


class Batching(unittest.TestCase):
    def test_full_logits_for_dynamic_batch_sizes(self):
        for size in (2, 4, 8):
            with self.subTest(size=size), tempfile.NamedTemporaryFile() as packed:
                packed.write(b''.join((OPTIONS.models/f'input-{i%4}.bin').read_bytes()
                                     for i in range(size)))
                packed.flush()
                result = json.loads(subprocess.check_output([
                    str(OPTIONS.binary), '--model', str(OPTIONS.models/'resnet18.onnx'),
                    '--input', packed.name, '--microbenchmark', '1', '--warmup', '0',
                    '--micro-batch-size', str(size)], text=True, timeout=90))
                expected = [x for i in range(size) for x in floats(OPTIONS.models/f'expected-{i%4}.bin')]
                actual = result['last_logits']
                self.assertEqual(len(actual), size*1000)
                errors = [abs(a-b) for a,b in zip(actual,expected)]
                self.assertTrue(all(abs(a-b)<=1e-4+1e-4*abs(b) for a,b in zip(actual,expected)), max(errors))
                print(json.dumps({'batch_size':size,'logits_checked':len(actual),'max_abs_error':max(errors)}))

    def test_sparse_and_concurrent_requests_keep_their_predictions(self):
        port = free_port()
        with tempfile.TemporaryFile() as log:
            process = start(OPTIONS.binary, OPTIONS.models, port, log,
                            ('--max-batch-size','4','--batch-delay-ms','100','--inference-workers','1'))
            try:
                status, sparse = request(port,'POST','/v1/models/resnet18/infer',
                                         (OPTIONS.models/'input-0.bin').read_bytes())
                self.assertEqual(status,200)
                self.assertEqual(sparse['execution_batch_size'],1)
                def send(i):
                    status, body = request(port,'POST','/v1/models/resnet18/infer',
                                          (OPTIONS.models/f'input-{i%4}.bin').read_bytes())
                    expected = floats(OPTIONS.models/f'expected-{i%4}.bin')
                    indices = sorted(range(1000),key=lambda j:(-expected[j],j))[:5]
                    self.assertEqual(status,200)
                    self.assertEqual([p['class_id'] for p in body['predictions']],indices)
                    self.assertTrue(1 <= body['execution_batch_size'] <= 4)
                    return body
                with ThreadPoolExecutor(max_workers=7) as pool: rows=list(pool.map(send,range(7)))
                self.assertTrue(any(r['execution_batch_size']>1 for r in rows))
                print(json.dumps({'http_execution_batch_sizes':[r['execution_batch_size'] for r in rows]}))
            finally:
                process.terminate(); process.wait(timeout=15)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--binary',type=Path,required=True)
    parser.add_argument('--models',type=Path,required=True)
    OPTIONS, rest=parser.parse_known_args()
    OPTIONS.binary=OPTIONS.binary.resolve()
    unittest.main(argv=[__file__,*rest])
