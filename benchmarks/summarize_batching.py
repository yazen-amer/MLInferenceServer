"""Render all Phase 3 trials with actual batch fill; Matplotlib is report-only."""
from collections import defaultdict
import json
from pathlib import Path
from statistics import median

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt


def main():
    root=Path(__file__).parent/'results'
    data=json.loads((root/'phase-3.json').read_text())
    groups=defaultdict(list)
    lines=['# Phase 3 CPU batching measurements','','Three warm trials per configuration; W1/H8/Q8 fixed. Each request is one image.',
           'Two-vCPU/1500-MiB container shared with the closed-loop client. Sixteen concurrent warmups,',
           'then 80 measured requests per case. All ranges, failures and actual model-call counts remain visible.',
           'P99 from 80 observations is descriptive, not an SLO. See [method](../../docs/verification/phase-3.md).','',
           '| Bmax | Delay ms | Clients | Trial | RPS | p50/p95/p99 ms | Queue p95 ms | Actual N mean | Model calls | CPU % | RSS MiB | Failures |',
           '| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |']
    for row in data['trials']:
        key=(row['max_batch_size'],row['batch_delay_ms'],row['clients'])
        groups[key].append(row)
        histogram={int(n):count for n,count in row['actual_batch_histogram'].items()}
        good=sum(r['success'] for r in row['records'])
        assert sum(n*count for n,count in histogram.items())==good
        calls=sum(histogram.values())
        latency='/'.join(f"{row['latency_us'][p]/1000:.2f}" for p in ('p50','p95','p99'))
        lines.append(f"| {key[0]} | {key[1]} | {key[2]} | {row['trial']} | {row['successful_rps']:.2f} | "
                     f"{latency} | {row['queue_wait_us']['p95']/1000:.2f} | {good/calls:.2f} | "
                     f"{calls} | {row['server_cpu_percent_one_core']:.1f} | "
                     f"{row['memory']['peak_sampled_rss_kib']/1024:.1f} | {row['failures']} |")
    lines+=['','## Across-trial comparison','','| Bmax/delay/clients | Median RPS | RPS min–max | Median trial p95 ms |',
            '| --- | --- | --- | --- |']
    fig,axes=plt.subplots(1,2,figsize=(12,4),layout='constrained')
    labels=[]
    for x,(key,rows) in enumerate(sorted(groups.items())):
        rates=[r['successful_rps'] for r in rows]
        tails=[r['latency_us']['p95']/1000 for r in rows]
        label=f'B{key[0]}/{key[1]}ms/C{key[2]}'
        labels.append(label)
        lines.append(f'| {label} | {median(rates):.2f} | {min(rates):.2f}–{max(rates):.2f} | {median(tails):.2f} |')
        for ax,values in zip(axes,(rates,tails)):
            ax.scatter([x]*len(values),values,color='navy',alpha=.7)
            ax.plot([x-.2,x+.2],[median(values)]*2,color='black')
    for ax,title in zip(axes,('Successful requests/second','Request p95 milliseconds')):
        ax.set(xticks=range(len(labels)),xticklabels=labels,title=title,ylim=(0,None))
        ax.tick_params(axis='x',labelrotation=45)
        ax.grid(axis='y',alpha=.2)
    fig.suptitle('All warm trials; dots = observations, line = median')
    fig.savefig(root/'phase-3-tradeoffs.svg')
    plt.close(fig)
    lines+=['','![All throughput and tail observations](phase-3-tradeoffs.svg)','',
            'Batching did not establish a throughput improvement over the matched batch-one CPU control.',
            'A single closed-loop client formed size-one batches and still paid configured formation waiting.',
            'Larger maxima often produced partial batches. Configuration is an upper bound, not an achieved N.',
            'Default serving remains Bmax=1/delay=0; batching is opt-in with explicit flags.',
            'These results do not generalize to GPUs, different models or other arrival patterns.','',
            'CPU uses 100% per core. RSS is sampled process memory, including runtime allocations.',
            'Actual model calls are deduplicated by shared execution windows; per-request engine durations',
            'must not be summed as independent calls. All histograms and raw timings are in [JSON](phase-3.json).','']
    (root/'phase-3-summary.md').write_text('\n'.join(lines),encoding='utf-8')


if __name__=='__main__':main()
