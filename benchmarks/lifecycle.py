"""Phase 4 same-binary workspace trials and repeated-reload RSS observations.

Run alone after builds/tests. All requests, trials, memory samples and failures persist.
Capacity events measure std::vector growth, not malloc, ORT arena use or leak freedom.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import sys
import tempfile
import time

from concurrency import run
from baseline import MemorySampler

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from integration import free_port, request, start
from test_lifecycle import control, TOKEN


def reload_memory(args):
    cycles = getattr(args, 'reload_cycles', 3)
    with tempfile.TemporaryDirectory() as directory, tempfile.TemporaryFile() as log:
        models = Path(directory)
        shutil.copyfile(args.models/'resnet18.onnx', models/'resnet18.onnx')
        port = free_port()
        process = start(args.binary, models, port, log,
                        ('--inference-workers','1','--max-batch-size','4','--batch-delay-ms','2'),
                        env={**os.environ, 'MLSERVE_ADMIN_TOKEN': TOKEN})
        sampler = MemorySampler(process.pid)
        events = []
        try:
            for generation in range(1, cycles + 2):
                if generation > 1:
                    status, body = control(port, '/admin/reload')
                    assert status == 200 and body['generation'] == generation
                for index in range(8):
                    status, body = request(port,'POST','/v1/models/resnet18/infer',
                                          (args.models/f'input-{index%4}.bin').read_bytes())
                    assert status == 200 and body['model_generation'] == generation
                time.sleep(.15)
                events.append({'generation':generation,'monotonic_ns':time.perf_counter_ns(),
                               'rss_kib':sampler.samples[-1]['rss_kib']})
                if hasattr(args, 'output'):
                    args.output.with_suffix('.reload-progress.json').write_text(json.dumps(events,indent=2)+'\n')
        finally:
            memory = sampler.finish()
            process.terminate(); process.wait(timeout=15)
        return {'events':events, 'memory':memory,
                'scope':f'One process, initial session plus {cycles} same-file quiescent reloads; sampled RSS, no leak proof'}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--binary',type=Path,default=Path('/work/build/mlserve'))
    parser.add_argument('--models',type=Path,default=Path('/models'))
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--requests',type=int,default=80)
    parser.add_argument('--reload-cycles',type=int,default=3)
    args = parser.parse_args()
    if args.output.exists() or args.requests < 8 or args.requests % 8 or not 1 <= args.reload_cycles <= 64:
        parser.error('Use a new output and a positive multiple of eight requests')
    args.binary = args.binary.resolve()
    manifest = json.loads((args.models/'manifest.json').read_text())
    for name, digest in manifest['files'].items():
        assert hashlib.sha256((args.models/name).read_bytes()).hexdigest() == digest
    evidence = {'phase':4, 'git_revision':os.environ.get('GIT_REVISION','unrecorded'),
        'platform':platform.platform(), 'model_manifest':manifest,
        'cpu_max':Path('/sys/fs/cgroup/cpu.max').read_text(),
        'memory_max':Path('/sys/fs/cgroup/memory.max').read_text(),
        'harness_sha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        'limitations':['Client/server share two-vCPU quota',
                       '80 requests per case: tail values descriptive, not production SLOs',
                       'Capacity growth is not malloc count; ORT and HTTP still allocate',
                       'RSS is sampled every 50ms; brief peaks may be missed'], 'trials':[]}
    configurations = [(False,1,1),(True,1,1),(False,4,8),(True,4,8)]
    args.output.parent.mkdir(parents=True,exist_ok=True)
    for trial in range(3):
        for reuse,batch,clients in configurations[trial:]+configurations[:trial]:
            args.reuse_buffers = reuse
            args.max_batch_size = batch
            args.batch_delay_ms = 0 if batch == 1 else 2
            args.warmup_clients = clients
            row = run(args,'queued',1,clients)
            row.update(trial=trial,reuse_buffers=reuse,max_batch_size=batch)
            evidence['trials'].append(row)
            args.output.write_text(json.dumps(evidence,indent=2)+'\n')
            print(json.dumps({key:row[key] for key in
                  ('trial','reuse_buffers','max_batch_size','successful_rps','failures')}),flush=True)
    evidence['reload_memory'] = reload_memory(args)
    args.output.write_text(json.dumps(evidence,indent=2)+'\n')
    if any(row['failures'] for row in evidence['trials']):
        raise SystemExit('Failures retained in output')


if __name__ == '__main__':
    main()
