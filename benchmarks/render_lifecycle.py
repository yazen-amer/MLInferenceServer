"""Render all workspace trials without hiding slower or failed rows."""
import argparse
import json
from pathlib import Path
import statistics


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('input', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    evidence = json.loads(args.input.read_text())
    lines = ['# Phase 4 workspace experiment', '',
        f"Source: `{evidence['git_revision']}`. Raw: [{args.input.name}]({args.input.name}).", '',
        'Linux GitHub Actions runner, two-vCPU/1500-MiB container, client and server sharing the quota.',
        'Same binary, W1/H8/Q8, 16 HTTP warmups, three rotated trials of 80 requests per setting.',
        'B1 uses C1/delay 0; B4 uses C8/delay 2ms. Do not compare these host timings with old local phases.', '',
        '| Trial | Reuse | Max batch | RPS | p50 ms | p95 ms | CPU % of one core | Peak sampled RSS MiB | Growth events after warmup | Failures |',
        '| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
    for row in evidence['trials']:
        growth = row['workspace_after']['capacity_growth_events'] - row['workspace_before']['capacity_growth_events']
        lines.append(f"| {row['trial']} | {int(row['reuse_buffers'])} | {row['max_batch_size']} | "
            f"{row['successful_rps']:.2f} | {row['latency_us']['p50']/1000:.2f} | "
            f"{row['latency_us']['p95']/1000:.2f} | {row['server_cpu_percent_one_core']:.1f} | "
            f"{row['memory']['peak_sampled_rss_kib']/1024:.2f} | {growth} | {row['failures']} |")
    lines += ['', '## Repeated-case medians', '', '| Max batch | Fresh RPS | Reused RPS |', '| --- | ---: | ---: |']
    for batch in (1,4):
        values = [statistics.median(row['successful_rps'] for row in evidence['trials']
                  if row['max_batch_size'] == batch and row['reuse_buffers'] == reuse)
                  for reuse in (False,True)]
        lines.append(f'| {batch} | {values[0]:.2f} | {values[1]:.2f} |')
    total = sum(len(row['records']) for row in evidence['trials'])
    correct = sum(record['success'] for row in evidence['trials'] for record in row['records'])
    lines += ['', f'{correct}/{total} timed requests produced correct top-five fixture associations in this run.',
        'At B1, fresh workspaces grew 160 times per 80 calls; at B4, 40 times per 20 full batches.',
        'Reused workspaces grew zero additional times after warmup. These count vector capacity changes, not malloc.',
        'The small throughput differences do not establish a general speedup. Keep reuse for its simpler repeated-storage lifetime.',
        'RSS/native arenas and the per-request/ORT/HTTP allocations remain. p99 is descriptive at this sample size.', '',
        '## Reload memory observation', '']
    for event in evidence['reload_memory']['events']:
        lines.append(f"- Generation {event['generation']}: sampled post-request RSS {event['rss_kib']/1024:.2f} MiB.")
    peak = evidence['reload_memory']['memory']['peak_sampled_rss_kib']/1024
    cycles = len(evidence['reload_memory']['events']) - 1
    lines += ['',f'Peak sampled RSS during the {cycles}-reload sequence: {peak:.2f} MiB.',
        'This sequence shows retention/growth; it does not establish a steady-state bound or a native leak diagnosis.',
        'See the extended reload study and verification notes before drawing conclusions.', '']
    args.output.write_text('\n'.join(lines),encoding='utf-8')


if __name__ == '__main__':
    main()
