# Phase 3 verification

Approved December 19, 2026. Batching source milestone `ff3e9fc`; deadline recheck and deterministic
gated-test fix `fe635e3`; measured-default selection/renderer/configuration bounds `3462899`.
No Phase 4 buffer lifecycle/reload work has started.

## Correctness

[Final CI at 3462899](https://github.com/yazen-amer/MLInferenceServer/actions/runs/50521694228)
passed Release, ASan/UBSan and minimal runtime checks, with **27 methods/cases** across five
CTest groups (8 core, 10 executor, 5 integration, 2 concurrency, 2 batching).
[Machine-readable final record](phase-3-final-ci.json) preserves its exact revision and stages.

At fe635e3, local Release CTest passed all five groups in **25.76 seconds**, with 26 individual
methods/cases (7 core, 10 executor, 5 integration, 2 concurrency,
2 batching). [Verbose output](phase-3-release.txt) is retained. New direct real-model checks compared
14,000 logits for N=2/4/8 against independent PyTorch fixtures, preserving `1e-4 + 1e-4*abs(ref)`.
Maximum absolute error was 7.271766662597656e-6 for each tested N. HTTP mixed fixtures produced
actual four- and three-row model calls with correct caller associations; sparse traffic returned N=1.

Existing batch-one parallel-call tests explicitly select Bmax=1 to distinguish independent concurrent
calls from duplicate windows inside one batch. Gated executor tests cover full/partial selection,
FIFO association, shared windows, exception fan-out, mismatch rejection and continued service.
Close drains accepted work and bypasses formation waiting; it is not a process drain protocol.

[CI at fe635e3](https://github.com/yazen-amer/MLInferenceServer/actions/runs/50520135742)
passed Release, ASan/UBSan and minimal runtime host-port checks. The prebuilt ORT library is not
instrumented. The earlier local TSan unexpected-memory-mapping limitation remains unresolved;
there is no TSan pass or race-freedom proof. Initial local build failure from two GoogleTest macros
on one source line was corrected before the passing runs. The later default/parser case adds one
core test; consult the final CI record for that revision's full count.

## Measurements and decision

[All trials/chart](../../benchmarks/results/phase-3-summary.md) and
[raw requests](../../benchmarks/results/phase-3.json): 21 cases, three repetitions of seven
configurations, **1,680 successful requests**, zero failures. W1/H8/Q8 fixed, one ORT intra-op thread,
single-image requests, 16 concurrent warmups and 80 timed requests per case. Client/server share
two vCPUs/1500 MiB in Linux Docker on the same Ryzen 5 8640HS laptop. CPU/cgroup/model provenance,
binary SHA256, per-request timings, actual call histograms, RSS samples and failures are recorded.
RSS sampling covers the HTTP warmups and measured requests after initial readiness; CPU timing
covers the measured interval. Input tensors are already preprocessed, excluding image decoding.

Median RPS at C8: B1/0ms 18.11, B4/0ms 18.05, B4/2ms 17.61, B4/10ms 17.44, B8/2ms 17.56.
These small samples do not establish a batching throughput gain. Partial batches were common,
and C1 always produced N=1. Bmax=8 did not imply actual N=8. All trial ranges and latency/CPU/RSS
observations remain visible, including regressions. Default serving therefore retains Bmax=1/delay=0;
batching is opt-in and not advertised as a CPU speedup.

The measured binary uses fe635e3, image
`sha256:d7b1665d5b233ec734e20e5b0bde34a3112bf851c40af54d10ec1c9cfac6e5b6`.
The later revision changes defaults, parser coverage and rendering; every measured configuration
explicitly supplied size/delay flags, so the measured execution path is preserved. Model/fixture
hashes were checked before measurement. No local builds/tests or scheduler workload overlapped
the performance run; the development API/database remained idle background services.

This is warm closed-loop loopback evidence with three observations per configuration. P99 of 80
requests is descriptive. It does not test open-loop overload, network deployment, GPUs or arbitrary
model compatibility. Batching delay is not an end-to-end deadline. Model-call windows include
packing/splitting, and per-request copies of the shared call duration must not be summed as separate
model calls. Existing Phase 1/2 measurements are historical, not controlled cross-date comparisons.
