# Phase 4 workspace experiment

Source: `b1f614405df03b1f3f18426a791cfdc3aa2cda5e`. Raw: [phase-4-52890481916.json](phase-4-52890481916.json).

Linux GitHub Actions runner, two-vCPU/1500-MiB container, client and server sharing the quota.
Same binary, W1/H8/Q8, 16 HTTP warmups, three rotated trials of 80 requests per setting.
B1 uses C1/delay 0; B4 uses C8/delay 2ms. Do not compare these host timings with old local phases.

| Trial | Reuse | Max batch | RPS | p50 ms | p95 ms | CPU % of one core | Peak sampled RSS MiB | Growth events after warmup | Failures |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 0 | 1 | 29.64 | 33.71 | 33.93 | 99.3 | 156.23 | 160 | 0 |
| 0 | 1 | 1 | 29.60 | 33.75 | 33.92 | 99.1 | 156.62 | 0 | 0 |
| 0 | 0 | 4 | 31.43 | 253.92 | 255.22 | 101.4 | 162.07 | 40 | 0 |
| 0 | 1 | 4 | 31.40 | 254.14 | 256.59 | 102.1 | 160.66 | 0 | 0 |
| 1 | 1 | 1 | 29.67 | 33.65 | 33.85 | 99.8 | 156.64 | 0 | 0 |
| 1 | 0 | 4 | 31.44 | 253.96 | 255.01 | 101.4 | 160.61 | 40 | 0 |
| 1 | 1 | 4 | 31.47 | 253.76 | 255.08 | 101.9 | 160.84 | 0 | 0 |
| 1 | 0 | 1 | 29.37 | 33.65 | 35.15 | 99.5 | 156.34 | 160 | 0 |
| 2 | 0 | 4 | 31.31 | 254.37 | 259.52 | 101.4 | 160.84 | 40 | 0 |
| 2 | 1 | 4 | 31.35 | 254.79 | 256.92 | 101.9 | 160.65 | 0 | 0 |
| 2 | 0 | 1 | 29.50 | 33.82 | 34.10 | 99.2 | 156.51 | 160 | 0 |
| 2 | 1 | 1 | 29.56 | 33.75 | 34.06 | 99.0 | 156.49 | 0 | 0 |

## Repeated-case medians

| Max batch | Fresh RPS | Reused RPS |
| --- | ---: | ---: |
| 1 | 29.50 | 29.60 |
| 4 | 31.43 | 31.40 |

960/960 timed requests produced correct top-five fixture associations in this run.
At B1, fresh workspaces grew 160 times per 80 calls; at B4, 40 times per 20 full batches.
Reused workspaces grew zero additional times after warmup. These count vector capacity changes, not malloc.
The small throughput differences do not establish a general speedup. Keep reuse for its simpler repeated-storage lifetime.
RSS/native arenas and the per-request/ORT/HTTP allocations remain. p99 is descriptive at this sample size.

## Reload memory observation

- Generation 1: sampled post-request RSS 154.18 MiB.
- Generation 2: sampled post-request RSS 207.90 MiB.
- Generation 3: sampled post-request RSS 250.89 MiB.
- Generation 4: sampled post-request RSS 293.88 MiB.
- Generation 5: sampled post-request RSS 336.88 MiB.
- Generation 6: sampled post-request RSS 367.77 MiB.
- Generation 7: sampled post-request RSS 428.65 MiB.
- Generation 8: sampled post-request RSS 428.59 MiB.
- Generation 9: sampled post-request RSS 489.46 MiB.
- Generation 10: sampled post-request RSS 488.09 MiB.
- Generation 11: sampled post-request RSS 569.89 MiB.
- Generation 12: sampled post-request RSS 651.70 MiB.
- Generation 13: sampled post-request RSS 745.60 MiB.
- Generation 14: sampled post-request RSS 839.98 MiB.
- Generation 15: sampled post-request RSS 934.36 MiB.
- Generation 16: sampled post-request RSS 997.36 MiB.
- Generation 17: sampled post-request RSS 1091.72 MiB.
- Generation 18: sampled post-request RSS 1100.72 MiB.
- Generation 19: sampled post-request RSS 997.34 MiB.
- Generation 20: sampled post-request RSS 1006.34 MiB.
- Generation 21: sampled post-request RSS 1006.34 MiB.
- Generation 22: sampled post-request RSS 880.34 MiB.
- Generation 23: sampled post-request RSS 776.95 MiB.
- Generation 24: sampled post-request RSS 785.95 MiB.
- Generation 25: sampled post-request RSS 722.95 MiB.
- Generation 26: sampled post-request RSS 745.32 MiB.
- Generation 27: sampled post-request RSS 745.32 MiB.
- Generation 28: sampled post-request RSS 808.32 MiB.
- Generation 29: sampled post-request RSS 871.32 MiB.
- Generation 30: sampled post-request RSS 965.70 MiB.
- Generation 31: sampled post-request RSS 965.70 MiB.
- Generation 32: sampled post-request RSS 1024.21 MiB.
- Generation 33: sampled post-request RSS 1082.71 MiB.

Peak sampled RSS during the 32-reload sequence: 1109.73 MiB.
This sequence shows retention/growth; it does not establish a steady-state bound or a native leak diagnosis.
See the extended reload study and verification notes before drawing conclusions.
