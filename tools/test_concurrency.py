"""Concurrent real CPU inference, serial compatibility and real queue admission."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import tempfile
from threading import Barrier
import unittest

from integration import floats, free_port, request, start


class Concurrency(unittest.TestCase):
    def test_parallel_model_results_and_overlap(self):
        with tempfile.TemporaryFile() as log:
            port = free_port()
            process = start(ARGS.binary, ARGS.models, port, log,
                            ('--max-batch-size','1','--batch-delay-ms','0'))
            try:
                def send(index):
                    fixture = index % 4
                    status, body = request(port, 'POST', '/v1/models/resnet18/infer',
                        (ARGS.models / f'input-{fixture}.bin').read_bytes())
                    self.assertEqual(status, 200)
                    ref = floats(ARGS.models / f'expected-{fixture}.bin')
                    top = sorted(range(1000), key=lambda i: (-ref[i], i))[:5]
                    self.assertEqual([p['class_id'] for p in body['predictions']], top)
                    return body['execution_window']
                with ThreadPoolExecutor(max_workers=8) as clients:
                    windows = list(clients.map(send, range(24)))
                overlap = [
                    (i,j) for i,a in enumerate(windows) for j,b in enumerate(windows)
                    if i < j and max(a['start_steady_ns'], b['start_steady_ns']) <
                    min(a['end_steady_ns'], b['end_steady_ns'])]
                self.assertTrue(overlap, 'model calls did not overlap')
                print(f'Observed {len(overlap)} overlapping model-call pairs; all 24 results matched')
            finally:
                process.terminate(); process.wait(timeout=10)

    def test_serial_compatibility_and_queue_admission(self):
        for extra in [('--mode', 'serial'),
                      ('--http-handlers','16','--inference-workers','1','--queue-capacity','1')]:
            port = free_port()
            with tempfile.TemporaryFile() as log:
                process = start(ARGS.binary, ARGS.models, port, log, extra)
                try:
                    if extra[1] == 'serial':
                        status, body = request(port, 'POST', '/v1/models/resnet18/infer',
                            (ARGS.models / 'input-0.bin').read_bytes())
                        self.assertEqual(status, 200)
                        self.assertIsNone(body['timings_us']['application_queue_wait'])
                    else:
                        gate = Barrier(12)
                        payload = (ARGS.models / 'input-2.bin').read_bytes()
                        def send(_):
                            gate.wait()
                            return request(port, 'POST', '/v1/models/resnet18/infer', payload)[0]
                        with ThreadPoolExecutor(max_workers=12) as clients:
                            statuses = list(clients.map(send, range(12)))
                        self.assertIn(503, statuses)
                        self.assertTrue(all(s in (200,503) for s in statuses))
                        self.assertEqual(request(port, 'GET', '/readyz')[0], 200)
                finally:
                    process.terminate(); process.wait(timeout=10)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--models', type=Path, required=True)
    ARGS = parser.parse_args()
    ARGS.binary = ARGS.binary.resolve()
    unittest.main(argv=['test_concurrency.py'], verbosity=2)
