"""Render every Phase 2 trial. Matplotlib is an optional report-only dependency."""
import json
from pathlib import Path
from statistics import median

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt


def p95(values):
    values = sorted(values)
    position = (len(values)-1)*.95
    low = int(position)
    high = min(low+1, len(values)-1)
    return values[low] + (values[high]-values[low])*(position-low)


def main():
    root = Path(__file__).parent / 'results'
    data = json.loads((root / 'phase-2.json').read_text(encoding='utf-8'))
    lines = ['# Phase 2 concurrency measurements', '',
        'Same binary/model, batch one, ORT intra-op one; three rotated trials per configuration.',
        '16 HTTP warmups then 80 mixed-fixture requests per case. Client/server share two vCPUs',
        'and 1500 MiB. P99 describes these small samples; it is not an SLO. All trials follow.', '',
        '| Mode | Workers | Clients | Trial | Success RPS | Latency p50/p95/p99 ms | Queue p95 ms | Engine p95 ms | CPU % | Peak RSS MiB | Failures |',
        '| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |']
    configs = [('serial', 1, 1), ('queued', 1, 1), ('queued', 1, 4),
               ('queued', 2, 4), ('queued', 2, 8)]
    labels = ['Serial C1', 'W1 C1', 'W1 C4', 'W2 C4', 'W2 C8']
    fig, ax = plt.subplots(figsize=(9, 4), layout='constrained')
    medians = {}
    for index, config in enumerate(configs):
        rows = [r for r in data['trials'] if (r['mode'], r['workers'], r['clients']) == config]
        rates = [r['successful_rps'] for r in rows]
        medians[config] = median(rates)
        ax.scatter([index] * len(rates), rates, color='navy', alpha=.7)
        ax.plot([index-.2, index+.2], [median(rates)]*2, color='black')
        for r in rows:
            latency = '/'.join(f"{r['latency_us'][p]/1000:.2f}" for p in ('p50', 'p95', 'p99'))
            wait = f"{r['queue_wait_us']['p95']/1000:.2f}" if r['queue_wait_us'] else 'N/A'
            memory = r['memory']['peak_sampled_rss_kib']/1024
            engine = p95([sample['timings_us']['engine'] for sample in r['records']
                          if sample['success']])/1000
            lines.append(f"| {r['mode']} | {r['workers']} | {r['clients']} | {r['trial']} | "
                f"{r['successful_rps']:.2f} | {latency} | {wait} | {engine:.2f} | "
                f"{r['server_cpu_percent_one_core']:.1f} | {memory:.1f} | {r['failures']} |")
    ax.set(xticks=range(5), xticklabels=labels, ylabel='Successful requests / second',
           title='All three warm trials; dots = observations, line = median', ylim=(0, None))
    ax.grid(axis='y', alpha=.2)
    fig.savefig(root/'phase-2-throughput.svg')
    plt.close(fig)
    lines += ['', '![Every throughput observation](phase-2-throughput.svg)', '',
        'CPU is server process time/wall time, with 100% meaning one core. The client also uses',
        'the shared quota. RSS is sampled process memory; raw HWM and samples are also retained.',
        'Serial mode bypasses the application queue and forces one handler. Its worker column',
        'denotes one logical execution lane, not a running executor worker (metadata reports zero).', '',
        '| Configuration | Median RPS | Min–max RPS |', '| --- | --- | --- |']
    for label, config in zip(labels, configs):
        rates = [r['successful_rps'] for r in data['trials']
                 if (r['mode'],r['workers'],r['clients']) == config]
        lines.append(f'| {label} | {median(rates):.2f} | {min(rates):.2f}–{max(rates):.2f} |')
    lines += ['', 'Throughput and latency must be read together. Additional clients can hide',
        'transport/handler idle time while increasing queueing. Additional inference workers',
        'can contend for the same two CPU cores; overlap does not guarantee throughput improvement.',
        'These configurations vary both execution and offered concurrency; only matching comparisons',
        'isolate one factor. Three local trials do not establish a universal best configuration.', '',
        'Application wait excludes transport/handler waiting and validation. Engine time measures',
        'the model runner, including its tensor/output handling. All timings, model-call windows,',
        'correctness/failure records, CPU and memory samples remain in [raw JSON](phase-2.json).',
        'Overload 503 behavior is verified separately by the functional tests; this closed-loop',
        'performance matrix is not an open-loop overload/SLO test.', '',
        'See [verification and limits](../../docs/verification/phase-2.md). Rendered with Matplotlib 3.11.2.', '']
    (root/'phase-2-summary.md').write_text('\n'.join(lines), encoding='utf-8')


if __name__ == '__main__':
    main()
