"""Repeated Phase 1 serial baselines. No concurrency or speedup claims.

Run inside the Linux test image, with no simultaneous builds or other benchmarks.
Raw samples and failed requests are retained. This does not measure image decoding.
"""
import argparse
import array
import hashlib
import http.client
import json
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from integration import free_port, start


def summary(values):
    if not values:
        return None
    values = sorted(values)
    def percentile(q):
        position = (len(values) - 1) * q
        lo = int(position)
        hi = min(lo + 1, len(values) - 1)
        return values[lo] + (values[hi] - values[lo]) * (position - lo)
    return {'n': len(values), 'p50': percentile(.5), 'p95': percentile(.95),
            'p99': percentile(.99), 'mean': statistics.mean(values)}


def cpu_seconds(pid):
    stat = Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()
    return (int(stat[11]) + int(stat[12])) / os.sysconf('SC_CLK_TCK')


class MemorySampler:
    def __init__(self, pid):
        self.pid = pid
        self.samples = []
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self.sample, daemon=True)
        self.thread.start()

    def sample(self):
        while not self.stop.is_set():
            try:
                status = Path(f'/proc/{self.pid}/status').read_text().splitlines()
                fields = {line.split(':')[0]: line.split(':')[1].strip() for line in status if ':' in line}
                self.samples.append({'monotonic_ns': time.perf_counter_ns(),
                    'rss_kib': int(fields.get('VmRSS', '0 kB').split()[0]),
                    'hwm_kib': int(fields.get('VmHWM', '0 kB').split()[0])})
            except (OSError, ValueError):
                pass
            self.stop.wait(.05)

    def finish(self):
        self.stop.set()
        self.thread.join()
        return {'peak_sampled_rss_kib': max((s['rss_kib'] for s in self.samples), default=None),
                'peak_observed_hwm_kib': max((s['hwm_kib'] for s in self.samples), default=None),
                'samples': self.samples}


def direct(args, fixture):
    command = [str(args.binary), '--model', str(args.models / 'resnet18.onnx'),
               '--microbenchmark', str(args.requests), '--warmup', str(args.warmup),
               '--input', str(fixture)]
    # Temporary files avoid pipe-buffer deadlock while retaining large raw outputs.
    with tempfile.TemporaryFile() as output, tempfile.TemporaryFile() as errors:
        process = subprocess.Popen(command, stdout=output, stderr=errors)
        memory = MemorySampler(process.pid)
        try:
            code = process.wait(timeout=180)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
            raise
        resources = memory.finish()
        output.seek(0)
        errors.seek(0)
        if code:
            raise RuntimeError(errors.read().decode())
        result = json.load(output)
        result['log'] = errors.read().decode()
    result['latency_us'] = summary(result['samples_us'])
    result['calls_per_second_from_timed_intervals'] = len(result['samples_us']) * 1e6 / sum(result['samples_us'])
    result['memory'] = resources
    return result


def http_trial(args, fixture):
    port = free_port()
    payload = fixture.read_bytes()
    expected = array.array('f')
    expected.frombytes((args.models / fixture.name.replace('input-', 'expected-')).read_bytes())
    top = max(range(1000), key=lambda i: expected[i])
    with tempfile.TemporaryFile() as log:
        process = start(args.binary, args.models, port, log, ("--mode", "serial"))
        sampler = MemorySampler(process.pid)
        connection = http.client.HTTPConnection('127.0.0.1', port, timeout=15)
        records = []
        try:
            for _ in range(args.warmup):
                connection.request('POST', '/v1/models/resnet18/infer', payload,
                                   {'Content-Type': 'application/octet-stream'})
                response = connection.getresponse()
                response.read()
                if response.status != 200:
                    raise RuntimeError('warmup failed')
            server_cpu_start = cpu_seconds(process.pid)
            client_cpu_start = time.process_time()
            wall_start = time.perf_counter()
            for index in range(args.requests):
                begin = time.perf_counter_ns()
                record = {'index': index}
                try:
                    connection.request('POST', '/v1/models/resnet18/infer', payload,
                                       {'Content-Type': 'application/octet-stream'})
                    response = connection.getresponse()
                    data = response.read()
                    record['latency_us'] = (time.perf_counter_ns() - begin) / 1000
                    body = json.loads(data)
                    record['status'] = response.status
                    record['success'] = response.status == 200 and body['predictions'][0]['class_id'] == top
                    record['server_timings_us'] = body.get('timings_us')
                    if not record['success']:
                        record['response'] = body
                except (OSError, ValueError, KeyError, http.client.HTTPException) as error:
                    record.update(success=False, error=str(error),
                                  latency_us=(time.perf_counter_ns() - begin) / 1000)
                    connection.close()
                    connection = http.client.HTTPConnection('127.0.0.1', port, timeout=15)
                records.append(record)
            elapsed = time.perf_counter() - wall_start
            server_cpu = cpu_seconds(process.pid) - server_cpu_start
            client_cpu = time.process_time() - client_cpu_start
        finally:
            connection.close()
            memory = sampler.finish()
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        log.seek(0)
        server_log = log.read().decode()
    successful = [r for r in records if r['success']]
    return {'mode': 'http_loopback_same_container', 'records': records,
            'elapsed_seconds': elapsed, 'successes': len(successful),
            'failures': len(records) - len(successful),
            'successful_requests_per_second': len(successful) / elapsed,
            'successful_latency_us': summary([r['latency_us'] for r in successful]),
            'server_cpu_seconds': server_cpu, 'server_cpu_percent_one_core': 100 * server_cpu / elapsed,
            'client_cpu_seconds': client_cpu, 'memory': memory, 'log': server_log}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--binary', type=Path, default=Path('/work/build/mlserve'))
    parser.add_argument('--models', type=Path, default=Path('/models'))
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--trials', type=int, default=5)
    parser.add_argument('--requests', type=int, default=500)
    parser.add_argument('--warmup', type=int, default=20)
    args = parser.parse_args()
    if min(args.trials, args.requests) < 1 or args.requests + args.warmup >= 1000 or args.warmup < 0:
        parser.error('positive trial/request counts; warmup + requests must be < 1000')
    args.binary = args.binary.resolve()
    manifest = json.loads((args.models / 'manifest.json').read_text())
    for name, expected in manifest['files'].items():
        if hashlib.sha256((args.models / name).read_bytes()).hexdigest() != expected:
            raise SystemExit(f'checksum mismatch: {name}')
    def read(path):
        file = Path(path)
        return file.read_text() if file.exists() else None
    evidence = {'schema_version': 1, 'phase': 1, 'purpose': 'initial serial baseline; no improvement claim',
        'git_revision': os.environ.get('GIT_REVISION', 'unrecorded'),
        'environment': {'platform': platform.platform(), 'python': platform.python_version(),
            'cpuinfo': read('/proc/cpuinfo'), 'meminfo': read('/proc/meminfo'),
            'cpu_max': read('/sys/fs/cgroup/cpu.max'), 'memory_max': read('/sys/fs/cgroup/memory.max'),
            'compiler': subprocess.check_output(['g++', '--version'], text=True),
            'cmake': subprocess.check_output(['cmake', '--version'], text=True)},
        'model_manifest': manifest,
        'config': {'trials': args.trials, 'requests_per_trial': args.requests, 'warmup_requests': args.warmup,
            'client_concurrency': 1, 'http_handlers': 1, 'intra_op_threads': 1, 'batch_size': 1,
            'input_bytes': 602112, 'connection': 'persistent HTTP/1.1', 'percentiles': 'linear interpolation'},
        'limitations': ['generated tensors, not classification accuracy evaluation',
            'client and server share one container CPU quota', 'pre-handler transport waiting is uninstrumented',
            'p99 is descriptive with few tail observations per trial',
            'microbenchmark includes tensor wrapper and output allocation/copy',
            'HTTP timing includes transfer/read, excludes client JSON parsing; trial throughput includes parsing',
            'RSS sampled every 50ms; HWM is OS high-water mark when observed'],
        'trials': []}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    for trial in range(args.trials):
        fixture = args.models / f'input-{trial % 4}.bin'
        # Alternate ordering to avoid systematically giving one path a colder host.
        modes = ['direct', 'http'] if trial % 2 == 0 else ['http', 'direct']
        row = {'trial': trial, 'fixture': fixture.name, 'order': modes}
        for mode in modes:
            row[mode] = direct(args, fixture) if mode == 'direct' else http_trial(args, fixture)
        evidence['trials'].append(row)
        args.output.write_text(json.dumps(evidence, indent=2) + '\n')
        print(json.dumps({'trial': trial, 'direct_us': row['direct']['latency_us'],
                         'http_us': row['http']['successful_latency_us'],
                         'http_rps': row['http']['successful_requests_per_second'],
                         'failures': row['http']['failures']}), flush=True)
    if any(t['http']['failures'] for t in evidence['trials']):
        raise SystemExit('Benchmark includes failures; see raw evidence')


if __name__ == '__main__':
    main()
