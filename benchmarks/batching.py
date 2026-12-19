"""Same-binary batch-one versus dynamic batches; every warm loopback trial retained."""
import argparse
from collections import Counter
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform

from concurrency import run


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--binary',type=Path,default=Path('/work/build/mlserve'))
    parser.add_argument('--models',type=Path,default=Path('/models'))
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--requests',type=int,default=80)
    args=parser.parse_args()
    if args.output.exists() or args.requests<8 or args.requests%8:
        parser.error('new output path and positive multiple-of-eight requests required')
    args.binary=args.binary.resolve()
    manifest=json.loads((args.models/'manifest.json').read_text())
    for name,digest in manifest['files'].items():
        assert hashlib.sha256((args.models/name).read_bytes()).hexdigest()==digest
    configurations=[(1,0,1),(4,2,1),(1,0,8),(4,0,8),(4,2,8),(4,10,8),(8,2,8)]
    evidence={'phase':3,'captured_utc':datetime.now(timezone.utc).isoformat(),
        'git_revision':os.environ.get('GIT_REVISION','unrecorded'),
        'binary_sha256':hashlib.sha256(args.binary.read_bytes()).hexdigest(),
        'platform':platform.platform(),'cpuinfo':Path('/proc/cpuinfo').read_text(),
        'cpu_max':Path('/sys/fs/cgroup/cpu.max').read_text(),
        'memory_max':Path('/sys/fs/cgroup/memory.max').read_text(),'model_manifest':manifest,
        'method':'W1/H8/Q8, B=1 per request, three rotated trials per Bmax/delay/client configuration; 16 concurrent warmups',
        'limitations':['closed-loop loopback; client/server share 2vCPU/1500MiB',
                       '80 samples per case; p99 is descriptive','batch delay is not a request deadline'],
        'trials':[]}
    args.output.parent.mkdir(parents=True,exist_ok=True)
    for trial in range(3):
        for size,delay,clients in configurations[trial:]+configurations[:trial]:
            args.max_batch_size=size;args.batch_delay_ms=delay;args.warmup_clients=clients
            row=run(args,'queued',1,clients)
            row.update(trial=trial,max_batch_size=size,batch_delay_ms=delay)
            calls={tuple(r['execution_window'].values()):r['execution_batch_size']
                   for r in row['records'] if r['success']}
            row['actual_batch_histogram']=dict(Counter(calls.values()))
            row['unique_model_calls']=len(calls)
            evidence['trials'].append(row)
            args.output.write_text(json.dumps(evidence,indent=2)+'\n')
            print(json.dumps({k:row[k] for k in ('trial','max_batch_size','batch_delay_ms','clients','successful_rps','failures','actual_batch_histogram')}),flush=True)
    if any(r['failures'] for r in evidence['trials']):raise SystemExit('Failures retained')


if __name__=='__main__':main()
