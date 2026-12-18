# Phase 2 verification

Approved December 15, 2026. Source milestone: `9ca436adc43cb95644dfc0955013d8f0ff7b0872`.
Performance evidence and study material were finalized December 17 after session interruptions.
The source milestone was built and tested before the performance experiment. Documentation
and raw results are committed separately. No Phase 3 work is included.

## Correctness

Local Release CTest: all four groups passed in 26.31 seconds: core (7 cases), executor (6),
real-model integration (5), and concurrency (2). The integration group checks all 4,000
reference logits as well as the input/error contract. Concurrent mixed fixtures retain their
own top-five results; 24 requests produced 23 overlapping model-call pairs in the functional run.
Queue capacity one under a real burst yielded both successful responses and explicit 503s;
readiness remained available after the burst. Serial mode preserves null application queue timing.

Executor tests use synchronization gates, not performance deadlines, to exercise FIFO dequeue,
full admission, compute outside the mutex, association of results, exceptions, close/submit races,
draining, destructor behavior and invalid configuration.

[GitHub CI run](https://github.com/yazen-amer/MLInferenceServer/actions/runs/49596665750)
passed Release correctness, AddressSanitizer/UndefinedBehaviorSanitizer and a minimal runtime
smoke test through the published port. Sanitizers do not prove race freedom, and the prebuilt
ONNX Runtime library is not instrumented by our flags.

[Reporting-harness CI](https://github.com/yazen-amer/MLInferenceServer/actions/runs/49695204518)
also passed at `1f0d68c`; that commit adds hardware capture and the report renderer, with no
C++ behavior changes. Machine-readable run records are retained beside this report.

[Final renderer CI](https://github.com/yazen-amer/MLInferenceServer/actions/runs/49696110313)
passed at `0964591`; the renderer adds engine latency to the table. C++ source remains unchanged.

A separate local ThreadSanitizer executor attempt could not start tests:
`FATAL: ThreadSanitizer: unexpected memory mapping`. This host/runtime limitation is unresolved;
there is no TSan pass claim and no host security/ASLR setting was changed.

## Performance scope

[Summary and all trials](../../benchmarks/results/phase-2-summary.md),
[raw requests](../../benchmarks/results/phase-2.json).
Same binary and model, batch one, ORT intra-op one, three trials per configuration, rotating order,
16 HTTP warmups and 80 measured requests per case. The client shares the two-vCPU/1500-MiB
container quota with the server. Compare serial/one client, queued one worker/one client,
one worker/four clients, two workers/four clients and two workers/eight clients.
Client latency includes transport waiting; application wait does not. P99 is descriptive with
only 80 samples. These are warm loopback measurements, not internet service SLOs or sustainable
arrival-rate tests. Keep all failures and latency/throughput results together.

All **1,200 measured requests** succeeded with the expected fixture predictions. At four clients,
one versus two workers yielded median throughput 17.94 versus 33.01 requests/second. With two
workers, raising clients from four to eight reduced median throughput to 30.24 and raised the
median of trial p95 latencies from 133.1 to 296.3 ms. These local observations demonstrate the
queueing trade-off; all ranges and per-trial values remain in the table.

The local Release binary came from test image
`sha256:304bafdcf7f29eb9216d6b5cca69307dd72a4b88ca4a69b183135323a30d13dd`.
Hardware/cgroup/model details are recorded in raw results. The benchmark script hash refers to
the mounted working-tree bytes; source checkout line endings can differ across platforms.
See [the software snapshot](phase-2-environment.json) and the Dockerfile/dependency manifest.

## Design references

[ONNX Runtime high-level design](https://onnxruntime.ai/docs/reference/high-level-design.html)
documents concurrent Run calls for a shared session. This implementation targets the CPU
provider with request-local tensors; it makes no general GPU-provider claim.
[ORT threading](https://onnxruntime.ai/docs/performance/tune-performance/threading.html)
explains internal parallelism; adding application workers can oversubscribe available CPUs.
