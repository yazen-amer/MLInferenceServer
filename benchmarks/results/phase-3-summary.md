# Phase 3 CPU batching measurements

Three warm trials per configuration; W1/H8/Q8 fixed. Each request is one image.
Two-vCPU/1500-MiB container shared with the closed-loop client. Sixteen concurrent warmups,
then 80 measured requests per case. All ranges, failures and actual model-call counts remain visible.
P99 from 80 observations is descriptive, not an SLO. See [method](../../docs/verification/phase-3.md).

| Bmax | Delay ms | Clients | Trial | RPS | p50/p95/p99 ms | Queue p95 ms | Actual N mean | Model calls | CPU % | RSS MiB | Failures |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 0 | 1 | 0 | 17.66 | 55.75/62.68/69.23 | 0.15 | 1.00 | 80 | 98.4 | 154.0 | 0 |
| 4 | 2 | 1 | 0 | 17.15 | 57.52/62.57/69.48 | 2.20 | 1.00 | 80 | 95.4 | 153.5 | 0 |
| 1 | 0 | 8 | 0 | 17.50 | 452.87/482.55/489.74 | 418.82 | 1.00 | 80 | 101.1 | 154.7 | 0 |
| 4 | 0 | 8 | 0 | 17.66 | 441.26/482.35/551.57 | 239.81 | 3.81 | 21 | 101.8 | 172.4 | 0 |
| 4 | 2 | 8 | 0 | 17.61 | 441.55/511.61/536.56 | 259.89 | 3.81 | 21 | 101.7 | 174.4 | 0 |
| 4 | 10 | 8 | 0 | 17.00 | 454.67/540.48/545.02 | 254.32 | 4.00 | 20 | 101.6 | 181.1 | 0 |
| 8 | 2 | 8 | 0 | 16.58 | 475.02/526.33/530.48 | 362.39 | 4.00 | 20 | 101.5 | 209.6 | 0 |
| 4 | 2 | 1 | 1 | 16.16 | 59.67/72.58/78.92 | 2.17 | 1.00 | 80 | 95.1 | 153.3 | 0 |
| 1 | 0 | 8 | 1 | 18.11 | 434.44/490.33/494.51 | 423.14 | 1.00 | 80 | 101.6 | 155.1 | 0 |
| 4 | 0 | 8 | 1 | 18.37 | 431.24/506.19/565.85 | 228.66 | 3.81 | 21 | 101.5 | 172.8 | 0 |
| 4 | 2 | 8 | 1 | 17.05 | 466.62/496.10/507.48 | 254.44 | 4.00 | 20 | 101.6 | 172.8 | 0 |
| 4 | 10 | 8 | 1 | 17.44 | 457.67/487.65/490.60 | 244.18 | 4.00 | 20 | 101.6 | 172.5 | 0 |
| 8 | 2 | 8 | 1 | 17.59 | 445.77/496.28/499.47 | 282.11 | 4.00 | 20 | 101.8 | 209.5 | 0 |
| 1 | 0 | 1 | 1 | 15.19 | 60.89/85.98/120.31 | 0.14 | 1.00 | 80 | 95.9 | 153.8 | 0 |
| 1 | 0 | 8 | 2 | 18.22 | 430.86/483.00/491.27 | 420.79 | 1.00 | 80 | 101.3 | 154.7 | 0 |
| 4 | 0 | 8 | 2 | 18.05 | 438.97/458.65/510.96 | 226.99 | 3.81 | 21 | 101.7 | 172.8 | 0 |
| 4 | 2 | 8 | 2 | 18.68 | 424.12/442.04/443.31 | 218.22 | 4.00 | 20 | 101.6 | 172.8 | 0 |
| 4 | 10 | 8 | 2 | 18.28 | 430.73/466.85/478.00 | 237.01 | 4.00 | 20 | 101.4 | 172.1 | 0 |
| 8 | 2 | 8 | 2 | 17.56 | 446.36/501.34/503.72 | 388.92 | 4.00 | 20 | 100.3 | 202.5 | 0 |
| 1 | 0 | 1 | 2 | 17.88 | 55.17/60.61/64.09 | 0.13 | 1.00 | 80 | 98.6 | 153.2 | 0 |
| 4 | 2 | 1 | 2 | 17.39 | 56.90/61.39/62.73 | 2.22 | 1.00 | 80 | 95.2 | 153.5 | 0 |

## Across-trial comparison

| Bmax/delay/clients | Median RPS | RPS min–max | Median trial p95 ms |
| --- | --- | --- | --- |
| B1/0ms/C1 | 17.66 | 15.19–17.88 | 62.68 |
| B1/0ms/C8 | 18.11 | 17.50–18.22 | 483.00 |
| B4/0ms/C8 | 18.05 | 17.66–18.37 | 482.35 |
| B4/2ms/C1 | 17.15 | 16.16–17.39 | 62.57 |
| B4/2ms/C8 | 17.61 | 17.05–18.68 | 496.10 |
| B4/10ms/C8 | 17.44 | 17.00–18.28 | 487.65 |
| B8/2ms/C8 | 17.56 | 16.58–17.59 | 501.34 |

![All throughput and tail observations](phase-3-tradeoffs.svg)

Batching did not establish a throughput improvement over the matched batch-one CPU control.
A single closed-loop client formed size-one batches and still paid configured formation waiting.
Larger maxima often produced partial batches. Configuration is an upper bound, not an achieved N.
Default serving remains Bmax=1/delay=0; batching is opt-in with explicit flags.
These results do not generalize to GPUs, different models or other arrival patterns.

CPU uses 100% per core. RSS is sampled process memory, including runtime allocations.
Actual model calls are deduplicated by shared execution windows; per-request engine durations
must not be summed as independent calls. All histograms and raw timings are in [JSON](phase-3.json).
