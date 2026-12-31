"""Same-binary serial/queued concurrency experiment; no batching, all trials retained."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import http.client
import json
import os
from pathlib import Path
import platform
import sys
import tempfile
from threading import Barrier
import time

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from integration import floats, free_port, request, start
from baseline import MemorySampler, cpu_seconds, summary


def run(args, mode, workers, clients):
    port=free_port()
    options=('--mode',mode,'--http-handlers','8','--inference-workers',str(workers),'--queue-capacity','8')
    options += ('--max-batch-size',str(getattr(args,'max_batch_size',1)),
                '--batch-delay-ms',str(getattr(args,'batch_delay_ms',0)))
    # Keep earlier phase harnesses on their original allocation baseline.
    options += ('--reuse-buffers',str(int(getattr(args,'reuse_buffers',False))))
    payloads=[(args.models/f'input-{i}.bin').read_bytes() for i in range(4)]
    expected=[]
    for i in range(4):
        logits=floats(args.models/f'expected-{i}.bin')
        expected.append(sorted(range(1000),key=lambda j:(-logits[j],j))[:5])
    with tempfile.TemporaryFile() as log:
        process=start(args.binary,args.models,port,log,options)
        sampler=MemorySampler(process.pid)
        try:
            metadata=request(port,'GET','/v1/model')[1]
            def warm(i):
                if request(port,'POST','/v1/models/resnet18/infer',payloads[i%4])[0]!=200:
                    raise RuntimeError('warmup failed')
            with ThreadPoolExecutor(max_workers=getattr(args,'warmup_clients',1)) as pool:
                list(pool.map(warm, range(16)))
            workspace_before=request(port,'GET','/v1/model')[1]['workspace_stats']
            gate=Barrier(clients)
            def send(client):
                records=[]
                connection=http.client.HTTPConnection('127.0.0.1',port,timeout=30)
                gate.wait()
                try:
                    for index in range(client,args.requests,clients):
                        begin=time.perf_counter_ns()
                        record={'request':index,'client':client,'fixture':index%4}
                        try:
                            connection.request('POST','/v1/models/resnet18/infer',payloads[index%4],
                                               {'Content-Type':'application/octet-stream'})
                            response=connection.getresponse();raw=response.read()
                            record['latency_us']=(time.perf_counter_ns()-begin)/1000
                            body=json.loads(raw)
                            record.update(status=response.status,success=response.status==200 and
                                [p['class_id'] for p in body.get('predictions',[])]==expected[index%4],
                                timings_us=body.get('timings_us'),execution_window=body.get('execution_window'),
                                execution_batch_size=body.get('execution_batch_size',1),batch_index=body.get('batch_index',0))
                        except Exception as error:
                            record.update(success=False,error=str(error),latency_us=(time.perf_counter_ns()-begin)/1000)
                            connection.close()
                            connection=http.client.HTTPConnection('127.0.0.1',port,timeout=30)
                        records.append(record)
                finally:connection.close()
                return records
            cpu_start=cpu_seconds(process.pid);client_cpu=time.process_time();begin=time.perf_counter()
            with ThreadPoolExecutor(max_workers=clients) as pool:
                records=[r for group in pool.map(send,range(clients)) for r in group]
            elapsed=time.perf_counter()-begin
            cpu=cpu_seconds(process.pid)-cpu_start;client_cpu=time.process_time()-client_cpu
            workspace_after=request(port,'GET','/v1/model')[1]['workspace_stats']
        finally:
            memory=sampler.finish()
            process.terminate();process.wait(timeout=15)
        log.seek(0);logs=log.read().decode()
    good=[r for r in records if r['success']]
    windows=[r['execution_window'] for r in good]
    overlap=sum(max(a['start_steady_ns'],b['start_steady_ns']) < min(a['end_steady_ns'],b['end_steady_ns'])
                for i,a in enumerate(windows) for b in windows[i+1:])
    waits=[r['timings_us']['application_queue_wait'] for r in good if r['timings_us']['application_queue_wait'] is not None]
    return {'mode':mode,'workers':workers,'clients':clients,'metadata':metadata,'records':records,
        'wall_seconds':elapsed,'successful_rps':len(good)/elapsed,'failures':len(records)-len(good),
        'latency_us':summary([r['latency_us'] for r in good]),'queue_wait_us':summary(waits),
        'server_cpu_percent_one_core':100*cpu/elapsed,'client_cpu_seconds':client_cpu,
        'memory':memory,'workspace_before':workspace_before,'workspace_after':workspace_after,
        'overlapping_model_call_pairs':overlap,'log':logs}


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--binary',type=Path,default=Path('/work/build/mlserve'))
    parser.add_argument('--models',type=Path,default=Path('/models'))
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--requests',type=int,default=80)
    args=parser.parse_args()
    if args.output.exists() or args.requests<8 or args.requests%8:
        parser.error('new output path and positive multiple-of-eight request count required')
    args.binary=args.binary.resolve()
    manifest=json.loads((args.models/'manifest.json').read_text())
    for name,digest in manifest['files'].items():
        assert hashlib.sha256((args.models/name).read_bytes()).hexdigest()==digest
    evidence={'phase':2,'scope':'same Linux container loopback, fixed closed-loop client counts; no image preprocessing',
        'git_revision':os.environ.get('GIT_REVISION','unrecorded'),'platform':platform.platform(),
        'cpuinfo':Path('/proc/cpuinfo').read_text(),'meminfo':Path('/proc/meminfo').read_text(),
        'harness_sha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        'model_manifest':manifest,'cpu_max':Path('/sys/fs/cgroup/cpu.max').read_text(),
        'memory_max':Path('/sys/fs/cgroup/memory.max').read_text(),'warmup_requests':16,
        'limitations':['client/server share two-vCPU quota','80 samples per case make p99 descriptive only',
                       'transport queue waiting is not app queue waiting','all configurations B=1 and ORT intra-op=1'],
        'trials':[]}
    configurations=[('serial',1,1),('queued',1,1),('queued',1,4),('queued',2,4),('queued',2,8)]
    args.output.parent.mkdir(parents=True,exist_ok=True)
    for trial in range(3):
        order=configurations[trial:]+configurations[:trial]
        for mode,workers,clients in order:
            row=run(args,mode,workers,clients);row['trial']=trial
            evidence['trials'].append(row)
            args.output.write_text(json.dumps(evidence,indent=2)+'\n',encoding='utf-8')
            print(json.dumps({k:row[k] for k in ('trial','mode','workers','clients','successful_rps','failures')}),flush=True)
    if any(row['failures'] for row in evidence['trials']):raise SystemExit('Failures retained in raw results')


if __name__=='__main__':main()
