# Phase 2 concurrency measurements

Same binary/model, batch one, ORT intra-op one; three rotated trials per configuration.
16 HTTP warmups then 80 mixed-fixture requests per case. Client/server share two vCPUs
and 1500 MiB. P99 describes these small samples; it is not an SLO. All trials follow.

| Mode | Workers | Clients | Trial | Success RPS | Latency p50/p95/p99 ms | Queue p95 ms | Engine p95 ms | CPU % | Peak RSS MiB | Failures |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| serial | 1 | 1 | 0 | 15.93 | 59.26/80.37/99.26 | N/A | 76.51 | 97.2 | 142.0 | 0 |
| serial | 1 | 1 | 1 | 17.46 | 56.38/64.26/69.01 | N/A | 60.49 | 98.2 | 142.5 | 0 |
| serial | 1 | 1 | 2 | 17.58 | 55.69/66.61/73.01 | N/A | 60.70 | 98.2 | 142.6 | 0 |
| queued | 1 | 1 | 0 | 16.11 | 60.00/82.01/85.24 | 0.14 | 80.16 | 98.5 | 152.3 | 0 |
| queued | 1 | 1 | 1 | 17.34 | 56.68/64.39/67.23 | 0.12 | 62.58 | 98.8 | 152.8 | 0 |
| queued | 1 | 1 | 2 | 17.69 | 55.47/62.13/65.73 | 0.13 | 60.09 | 98.2 | 152.3 | 0 |
| queued | 1 | 4 | 0 | 16.65 | 232.56/282.31/300.37 | 212.87 | 72.10 | 101.6 | 153.6 | 0 |
| queued | 1 | 4 | 1 | 17.94 | 221.18/234.15/241.99 | 175.09 | 61.30 | 101.4 | 152.8 | 0 |
| queued | 1 | 4 | 2 | 18.10 | 219.40/235.19/252.19 | 178.64 | 61.20 | 101.6 | 152.9 | 0 |
| queued | 2 | 4 | 0 | 24.61 | 159.42/190.77/202.82 | 94.34 | 102.40 | 190.1 | 153.2 | 0 |
| queued | 2 | 4 | 1 | 33.01 | 118.17/133.10/135.21 | 68.04 | 69.85 | 195.2 | 153.2 | 0 |
| queued | 2 | 4 | 2 | 33.32 | 118.39/128.29/139.71 | 64.23 | 66.92 | 195.8 | 153.1 | 0 |
| queued | 2 | 8 | 0 | 30.24 | 258.94/296.26/308.96 | 223.76 | 80.51 | 190.5 | 154.2 | 0 |
| queued | 2 | 8 | 1 | 31.31 | 251.63/288.35/300.72 | 222.08 | 80.00 | 194.5 | 154.4 | 0 |
| queued | 2 | 8 | 2 | 26.01 | 291.35/390.27/411.69 | 293.84 | 105.09 | 190.8 | 154.9 | 0 |

![Every throughput observation](phase-2-throughput.svg)

CPU is server process time/wall time, with 100% meaning one core. The client also uses
the shared quota. RSS is sampled process memory; raw HWM and samples are also retained.
Serial mode bypasses the application queue and forces one handler. Its worker column
denotes one logical execution lane, not a running executor worker (metadata reports zero).

| Configuration | Median RPS | Min–max RPS |
| --- | --- | --- |
| Serial C1 | 17.46 | 15.93–17.58 |
| W1 C1 | 17.34 | 16.11–17.69 |
| W1 C4 | 17.94 | 16.65–18.10 |
| W2 C4 | 33.01 | 24.61–33.32 |
| W2 C8 | 30.24 | 26.01–31.31 |

Throughput and latency must be read together. Additional clients can hide
transport/handler idle time while increasing queueing. Additional inference workers
can contend for the same two CPU cores; overlap does not guarantee throughput improvement.
These configurations vary both execution and offered concurrency; only matching comparisons
isolate one factor. Three local trials do not establish a universal best configuration.

Application wait excludes transport/handler waiting and validation. Engine time measures
the model runner, including its tensor/output handling. All timings, model-call windows,
correctness/failure records, CPU and memory samples remain in [raw JSON](phase-2.json).
Overload 503 behavior is verified separately by the functional tests; this closed-loop
performance matrix is not an open-loop overload/SLO test.

See [verification and limits](../../docs/verification/phase-2.md). Rendered with Matplotlib 3.11.2.
