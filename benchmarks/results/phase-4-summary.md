# Phase 4 workspace experiment

Source: `e7eab246e6bd3b31960dd17f6b30b0a5036fc3bb`. Raw: [phase-4.json](phase-4.json).

Linux GitHub Actions runner, two-vCPU/1500-MiB container, client and server sharing the quota.
Same binary, W1/H8/Q8, 16 HTTP warmups, three rotated trials of 80 requests per setting.
B1 uses C1/delay 0; B4 uses C8/delay 2ms. Do not compare these host timings with old local phases.

| Trial | Reuse | Max batch | RPS | p50 ms | p95 ms | CPU % of one core | Peak sampled RSS MiB | Growth events after warmup | Failures |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 0 | 1 | 52.17 | 19.18 | 19.73 | 98.5 | 156.30 | 160 | 0 |
| 0 | 1 | 1 | 50.80 | 19.68 | 20.12 | 97.8 | 156.28 | 0 | 0 |
| 0 | 0 | 4 | 53.79 | 148.27 | 150.43 | 102.2 | 160.75 | 40 | 0 |
| 0 | 1 | 4 | 54.15 | 147.55 | 149.21 | 102.9 | 160.57 | 0 | 0 |
| 1 | 1 | 1 | 49.46 | 20.10 | 20.56 | 98.3 | 156.09 | 0 | 0 |
| 1 | 0 | 4 | 53.74 | 148.11 | 151.87 | 103.4 | 160.60 | 40 | 0 |
| 1 | 1 | 4 | 54.07 | 147.48 | 149.67 | 103.4 | 160.61 | 0 | 0 |
| 1 | 0 | 1 | 51.32 | 19.44 | 20.01 | 97.5 | 156.53 | 160 | 0 |
| 2 | 0 | 4 | 53.69 | 148.52 | 149.82 | 103.4 | 160.58 | 40 | 0 |
| 2 | 1 | 4 | 54.15 | 147.19 | 149.22 | 102.9 | 159.95 | 0 | 0 |
| 2 | 0 | 1 | 50.94 | 19.56 | 19.86 | 97.4 | 156.49 | 160 | 0 |
| 2 | 1 | 1 | 51.05 | 19.54 | 20.02 | 98.3 | 156.52 | 0 | 0 |

## Repeated-case medians

| Max batch | Fresh RPS | Reused RPS |
| --- | ---: | ---: |
| 1 | 51.32 | 50.80 |
| 4 | 53.74 | 54.15 |

960/960 timed requests produced correct top-five fixture associations in this run.
At B1, fresh workspaces grew 160 times per 80 calls; at B4, 40 times per 20 full batches.
Reused workspaces grew zero additional times after warmup. These count vector capacity changes, not malloc.
The small throughput differences do not establish a general speedup. Keep reuse for its simpler repeated-storage lifetime.
RSS/native arenas and the per-request/ORT/HTTP allocations remain. p99 is descriptive at this sample size.

## Reload memory observation

- Generation 1: sampled post-request RSS 154.05 MiB.
- Generation 2: sampled post-request RSS 207.84 MiB.
- Generation 3: sampled post-request RSS 250.83 MiB.
- Generation 4: sampled post-request RSS 293.83 MiB.

Peak sampled RSS during the 3-reload sequence: 374.71 MiB.
This sequence shows retention/growth; it does not establish a steady-state bound or a native leak diagnosis.
See the extended reload study and verification notes before drawing conclusions.
