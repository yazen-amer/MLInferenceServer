# Phase 1 serial baseline

Measured December 14, 2026 (America/New_York). This is an initial baseline, not an
optimization result or a production SLO. All five trials are shown.

Pretrained ResNet-18 float32, B=1, one handler, one ORT intra-op thread, graph
optimizations enabled, GCC 13.3 Release, ORT 1.32.0 CPU. Per mode/trial: 500 timed
calls, 20 additional warmups plus 3 startup warmups. Client concurrency one,
persistent HTTP/1.1, loopback within the same Linux container. Two-vCPU quota,
1500 MiB container limit, shared with the client. Laptop Ryzen 5 8640HS; Windows
Balanced power scheme. Temperature/turbo and unrelated host work were not controlled.

| Trial | Input | Direct p50 ms | HTTP requests/s | HTTP p50 ms | HTTP p95 ms | HTTP p99 ms | Server CPU (one core=100%) | Sampled server RSS MiB | Failures |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | input-0.bin | 55.55 | 17.61 | 55.85 | 63.14 | 73.84 | 98.9% | 144.0 | 0 |
| 1 | input-1.bin | 55.77 | 18.03 | 54.44 | 61.66 | 71.08 | 99.1% | 144.4 | 0 |
| 2 | input-2.bin | 53.69 | 13.22 | 67.97 | 121.39 | 179.19 | 74.0% | 145.1 | 0 |
| 3 | input-3.bin | 53.15 | 17.15 | 55.10 | 79.57 | 99.45 | 94.3% | 144.3 | 0 |
| 4 | input-0.bin | 53.56 | 17.96 | 54.98 | 60.25 | 64.05 | 98.9% | 145.0 | 0 |

HTTP timing includes request transfer and complete response read, before client
JSON parsing. HTTP throughput includes client parsing. Direct timing covers the
C++ model wrapper and runtime call, including output allocation/copy. Percentiles
use linear interpolation. Do not subtract the direct and HTTP quantiles to infer
an overhead percentile: these are different request observations.

There were 2500 successful measured HTTP requests, zero recorded HTTP failures,
and 2500 measured direct model calls. The third HTTP trial has substantially
higher tails and lower server CPU use. We retain it; the evidence does not identify
a single cause. These laptop/VM measurements are visibly variable. There are few
p99 tail observations in each 500-sample trial; no stable tail guarantee is claimed.

CPU is server process CPU time divided by interval wall time; 100% is one core.
RSS is sampled every 50ms. OS high-water observations, client CPU, model/fixture
hashes, quota settings and every individual sample are retained in
[the raw JSON](phase-1.json). Model/reference provenance is in
[the verification manifest](../../docs/verification/phase-1-model-manifest.json).

The benchmark records serving-code revision `35cb5b7`. Later `d3f0c67` changes only
packaging/CI and adds a host-port smoke helper; serving C++ and benchmark code are
unchanged. The exact benchmark image is recorded in
[image evidence](../../docs/verification/phase-1-images.json).

Queue waiting, concurrency scaling, batching efficiency and improvement over any
other server are unmeasured. This project has no application queue yet.
