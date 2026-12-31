"""Real-model parity and HTTP contract tests, using only the Python standard library."""
import argparse
import array
import hashlib
import http.client
import json
import math
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time
import unittest


def floats(path):
    values = array.array('f')
    values.frombytes(path.read_bytes())
    return values


def free_port():
    with socket.socket() as connection:
        connection.bind(('127.0.0.1', 0))
        return connection.getsockname()[1]


def request(port, method, path, body=None, content_type='application/octet-stream'):
    connection = http.client.HTTPConnection('127.0.0.1', port, timeout=15)
    try:
        connection.request(method, path, body, {'Content-Type': content_type})
        response = connection.getresponse()
        return response.status, json.loads(response.read())
    finally:
        connection.close()


def start(binary, models, port, log, extra=(), env=None):
    process = subprocess.Popen([str(binary), '--model', str(models / 'resnet18.onnx'),
                                '--port', str(port), *extra], stdout=log, stderr=log, env=env)
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f'server exited before ready, code={process.returncode}')
        try:
            if request(port, 'GET', '/readyz')[0] == 200:
                return process
        except (OSError, ValueError, http.client.HTTPException):
            time.sleep(.05)
    process.kill()
    process.wait()
    raise RuntimeError('server did not become ready')


class Integration(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.binary = OPTIONS.binary.resolve()
        cls.models = OPTIONS.models
        manifest = json.loads((cls.models / 'manifest.json').read_text())
        for name, expected in manifest['files'].items():
            actual = hashlib.sha256((cls.models / name).read_bytes()).hexdigest()
            if actual != expected:
                raise AssertionError(f'fixture checksum mismatch: {name}')
        cls.parity = []
        cls.log = tempfile.TemporaryFile()
        cls.port = free_port()
        cls.process = start(cls.binary, cls.models, cls.port, cls.log)

    @classmethod
    def tearDownClass(cls):
        cls.process.terminate()
        try:
            cls.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            cls.process.kill()
            cls.process.wait()
        cls.log.seek(0)
        print(cls.log.read().decode(), end='')
        cls.log.close()
        if OPTIONS.evidence:
            OPTIONS.evidence.write_text(json.dumps({'parity': cls.parity,
                'tolerance': {'atol': 1e-4, 'rtol': 1e-4},
                'method': 'all 1000 C++ logits vs independent PyTorch eval output'}, indent=2) + '\n')

    def test_all_logits_match_pytorch_for_four_inputs(self):
        for index in range(4):
            with self.subTest(fixture=index):
                raw = subprocess.check_output([str(self.binary), '--model',
                    str(self.models / 'resnet18.onnx'), '--microbenchmark', '1',
                    '--warmup', '0', '--input', str(self.models / f'input-{index}.bin')],
                    timeout=30, text=True)
                result = json.loads(raw)
                expected = floats(self.models / f'expected-{index}.bin')
                actual = result['last_logits']
                self.assertEqual(len(actual), 1000)
                errors = [abs(a - b) for a, b in zip(actual, expected)]
                self.assertTrue(all(math.isfinite(a) and abs(a - b) <= 1e-4 + 1e-4 * abs(b)
                                    for a, b in zip(actual, expected)), max(errors))
                self.parity.append({'fixture': index, 'max_abs_error': max(errors)})

    def test_http_predictions_and_repeated_requests(self):
        for index in [0, 1, 2, 3, 2]:
            status, body = request(self.port, 'POST', '/v1/models/resnet18/infer',
                                   (self.models / f'input-{index}.bin').read_bytes())
            self.assertEqual(status, 200)
            expected = floats(self.models / f'expected-{index}.bin')
            indices = sorted(range(1000), key=lambda i: (-expected[i], i))[:5]
            self.assertEqual([p['class_id'] for p in body['predictions']], indices)
            for prediction, index in zip(body['predictions'], indices):
                self.assertAlmostEqual(prediction['logit'], expected[index], delta=1e-3)
            self.assertEqual(body['batch_size'], 1)
            self.assertGreaterEqual(body['timings_us']['application_queue_wait'], 0)
            self.assertGreater(body['timings_us']['engine'], 0)

    def test_health_and_model_metadata(self):
        self.assertEqual(request(self.port, 'GET', '/healthz')[0], 200)
        status, body = request(self.port, 'GET', '/v1/model')
        self.assertEqual(status, 200)
        self.assertEqual(body['http_handlers'], 8)
        self.assertEqual(body['inference_workers'], 2)
        self.assertEqual(body['mode'], 'queued')
        self.assertEqual(body['input']['shape'], [1, 3, 224, 224])
        self.assertEqual(body['intra_op_threads'], 1)

    def test_invalid_bodies_and_content_type(self):
        route = '/v1/models/resnet18/infer'
        self.assertEqual(request(self.port, 'POST', route, b'bad')[0], 400)
        self.assertEqual(request(self.port, 'POST', route, b'{}', 'application/json')[0], 415)
        for value in [float('nan'), float('inf')]:
            body = struct.pack('<f', value) + bytes(602108)
            self.assertEqual(request(self.port, 'POST', route, body)[0], 400)
        self.assertEqual(request(self.port, 'POST', route, bytes(602113))[0], 413)
        self.assertEqual(request(self.port, 'GET', '/missing')[0], 404)
        self.assertEqual(request(self.port, 'GET', '/readyz')[0], 200)

    def test_bad_models_fail_before_listening(self):
        with tempfile.TemporaryDirectory() as tmp:
            corrupt = Path(tmp) / 'broken.onnx'
            corrupt.write_bytes(b'not an ONNX file')
            for model in [self.models / 'missing.onnx', corrupt, self.models / 'wrong-shape.onnx']:
                result = subprocess.run([str(self.binary), '--model', str(model)],
                                        capture_output=True, timeout=30, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('startup/error', result.stderr)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--models', type=Path, required=True)
    parser.add_argument('--evidence', type=Path)
    OPTIONS, remaining = parser.parse_known_args()
    unittest.main(argv=['integration.py', *remaining], verbosity=2)
