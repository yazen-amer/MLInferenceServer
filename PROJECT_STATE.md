# Project state

Phases 1–4 are implemented. Phase 4 was approved December 30, 2026 alongside scheduler Phase 7.
Stop before Phase 5 until separately approved. Read the current Phase 4 section at the end;
Phase 1/2 measurements below are retained as historical context, not current configuration claims.

This project is independent of MLTaskScheduler. Do not change that repository, its
services, or its roadmap. New Compose project: mlinference; host port 127.0.0.1:8081.

The user is reviewing and learning, not manually implementing the whole system.
Daily study time is flexible: roughly one to two hours per project when convenient.
Use understanding and teach-back checks, not elapsed reading time, to decide readiness.

Carry forward the scheduler's methodology: meaningful incremental phases; actual
verification and raw evidence; honest limitations; readable code; logical commits;
architecture decisions; per-phase lessons and separate answers; stop at each gate.
Do not invent performance gains, commit dates, or implementation claims.

Approved architecture: C++20, ONNX Runtime CPU, cpp-httplib, nlohmann/json,
CMake/Ninja, GoogleTest, Python preparation and benchmarks, Linux Docker builds.
Phase 1 is serial batch-one inference with one model loaded and warmed once.
Phase 2 adds a bounded owning-task FIFO, fixed execution pool and concurrent HTTP handlers.
Phase 3 adds real dynamic batching with individual request promises and partial batches.
Phase 4 adds quiescent reload/reusable workspaces; advanced deadlines and signal shutdown remain future work.

Repository: https://github.com/yazen-amer/MLInferenceServer (public when checked December 30), main tracks origin/main.
It was initially private; this session did not change repository visibility.

## Phase 1 historical evidence

- Pretrained torchvision ResNet-18 IMAGENET1K_V1 exported with current torch.export-based
  ONNX exporter. Dynamic batch graph, but Phase 1 API/engine run only B=1. CPU only.
- C++20, ONNX Runtime 1.32.0, cpp-httplib 0.70.0, nlohmann/json 3.12.0, GoogleTest 1.18.0.
  Source archives/ORT release SHA256-pinned; base images digest-pinned; Python preparation
  package versions recorded in tools/prepare-requirements.lock. Apt/wheel hashes not frozen.
- Model loaded/contract-checked once, three startup warmups. One HTTP handler, one ORT
  intra-op thread, sequential graph execution, graph optimization ALL. Transport limit 16.
- Binary float32 little-endian NCHW [1,3,224,224], exact 602112 bytes; reject wrong size,
  nonfinite values, wrong type and oversized bodies. Copy into owned aligned float vector;
  ORT borrows that input until synchronous Run returns. Copy output before ORT tensors die.
- API: /healthz, /readyz, /v1/model, /v1/models/resnet18/infer. Top-five class IDs/logits,
  not probabilities. Shape/name/dtype startup checks do not authenticate arbitrary weights.
- Local Release verification: 7 C++ unit tests and 5 Python real-model integration methods
  passed (two CTest groups). Four inputs x 1000 logits compared to independent PyTorch
  outputs; worst absolute error 7.271766662597656e-6 within predetermined 1e-4 + 1e-4*abs(ref).
- CI code revision d3f0c67: Release, ASan/UBSan and minimal non-root runtime host-port smoke
  all passed. CI run 49444168813. Prebuilt ORT itself is uninstrumented. Local duplicate
  sanitizer compilation was cancelled after CI passed; no local sanitizer result claimed.
- Five 500-call direct/HTTP trial pairs completed after local builds stopped: 2500 measured
  direct calls, 2500 successful HTTP requests, zero HTTP failures. Serving-code revision
  35cb5b7; later packaging/CI changes leave C++ and benchmark source unchanged.
- HTTP throughput 13.22-18.03 req/s across trials; HTTP p50 54.44-67.97ms, p95 60.25-121.39ms,
  p99 64.05-179.19ms. These are ranges of per-trial statistics, not confidence intervals.
  One visible slower-tail trial is retained. Two-vCPU/1500MiB test-container limits;
  client and server share the quota. No optimization or Python speedup claim.
- Local minimal runtime image, uid 10001, read-only model mount, served a correct request
  through 127.0.0.1:8081. It was then stopped. No inference/test containers remain running.
  Scheduler API/PostgreSQL remain running and untouched; its git HEAD is still cd5a87f.

## Resume here

Read README.md, docs/architecture.md, docs/decisions.md, docs/benchmarking.md,
docs/verification/phase-1.md, docs/lessons/phase-1.md and the separate answer file.
Raw samples: benchmarks/results/phase-1.json; all-trial table beside it. Verification
contains model/fixture hashes, environment, image identities, numerical parity and CI evidence.
Generated ONNX/weights/tensors are not committed; regenerate with the prepare service.

Main code: src/model.cpp (ORT/lifetimes), input.cpp (validation/top-k), http_server.cpp
(serial HTTP/timings), main.cpp (startup/direct microbenchmark), config.cpp (CLI).
Tools: prepare_model.py, integration.py, example_client.py, runtime_smoke.py.
Benchmark script is standard-library-only Python inside the Linux test image.

Known limits: no model reload, compute
deadline, durable retry, cancellation, or process-level graceful draining. Executor cleanup
drains accepted tasks, but process termination can abort work. Transport timeouts are
not inference deadlines. Health endpoints share the handlers. Pre-handler waiting is
unobserved. Generated RGB patterns check numerical consistency, not dataset accuracy.
Native Windows C++ builds and production readiness are not claimed. Timing is laptop/VM
baseline evidence with uncontrolled host/thermal variation and few p99 tail samples.

Phase 2 source milestone 9ca436a passed local Release and GitHub CI Release/ASan/UBSan/runtime.
TSan could not start on this local runtime (unexpected memory mapping), so no TSan pass is claimed.
Read docs/verification/phase-2.md and docs/lessons/phase-2.md plus separate answers.
Raw samples and all-trial table: benchmarks/results/phase-2.json and phase-2-summary.md.
Finalized December 17: all 15 performance cases/1,200 requests succeeded. At C4, W1/W2 median
RPS was 17.94/33.01; W2 C8 median was 30.24 with a higher p95 latency than C4. These warm local
two-vCPU shared-client measurements are not service SLOs or general speedup guarantees.
Main new code: executor.hpp/executor.cpp, executor_tests.cpp and tools/test_concurrency.py.
Default queued mode: H8/W2/Q8; serial mode retained. Each HTTP request is still one image.

## Phase 3 current implementation and evidence

Sources: ff3e9fc implementation; fe635e3 deadline recheck/gated tests; 3462899 default selection,
configuration bounds and renderer. Local fe635e3 CTest: five groups / 26 cases passed in 25.76s.
Dynamic N=2/4/8 checked 14,000 logits; max absolute error 7.271766662597656e-6, unchanged tolerance.
Final default/parser revision adds one core case. Read docs/verification/phase-3.md for final CI.

Model::run_batch packs [N,3,224,224], checks [N,1000] finite output and returns copied logits.
The worker groups up to Bmax FIFO tasks under the mutex, releases it, packs/runs/splits output,
then publishes row i only to promise i. A failed call fails the entire batch; later batches continue.
The oldest enqueue anchors formation delay; recheck after peer dequeue without restarting budgets.
Partial batches execute on expiry or close. Capacity remains a count of waiting requests.

HTTP batch_size remains 1; execution_batch_size/batch_index describe actual grouping. Engine and
execution-window timings are shared batch-runner elapsed time, including packing/splitting. Do not
sum duplicate per-request windows as separate calls. Queue wait includes formation and capacity.
Formation delay is not an end-to-end deadline; a busy worker can delay tasks much longer.

Batch study: 21 cases / three rotated repetitions per configuration; all 1,680 requests succeeded.
W1/H8/Q8 fixed, ORT intra-op=1, closed-loop C1/C8, concurrent warmups, shared 2vCPU/1500MiB quota.
At C8 median RPS: B1/0ms 18.11, B4/0ms 18.05, B4/2ms 17.61, B4/10ms 17.44, B8/2ms 17.56.
No batching throughput gain was established. All latency/fill/CPU/RSS/regressions remain in
benchmarks/results/phase-3.json and phase-3-summary.md. Bmax=1/delay=0 remains the default;
explicit --max-batch-size 1..8 / --batch-delay-ms 0..100 enables batching. Serial forces B1/0ms.

The measured fe635e3 binary explicitly sets all batch options. Later default selection leaves the
measured path unchanged. Do not present historical phases as controlled cross-date comparisons.
Small local p99 values are descriptive. Extra input/output copies and activation memory remain;
queue length does not bound RSS. Native Windows C++/GPU/arbitrary-model batching are not verified.

Read docs/lessons/phase-3.md and phase-3-answers.md. Main files: executor.hpp/executor.cpp,
http_server.cpp, model.cpp, config.cpp, executor_tests.cpp, tools/test_batching.py and
benchmarks/batching.py. Generated models/tensors remain ignored; prepare service regenerates them.
The deployment remains a local stateless CPU service with no public auth, durable retries,
request cancellation, hard compute deadlines or model reload. Prior TSan limitation remains.

Next gate, only after approval: Phase 4 model readiness/lifecycle, reusable-buffer ownership,
controlled reload/drain and allocation/peak-memory verification. Do not start later deadline or
profiling phases. Teach back why formation delay is not a whole-request deadline.

## Phase 4 current contract

As of December 30, 2026, source 9625acf adds Lifecycle RAII admission leases,
ready/draining/drained/loading states, environment-gated empty-body admin controls,
quiescent candidate load/validation/warmup/swap, failure rollback and generation tags.
Startup/reload warm B=1 and configured maximum when greater than one. Reuse buffers
is default true; old phase harnesses explicitly select false. Capacity counters are
per-worker vector growth, not process allocations. Model rows remain copied/owned.

CI run 52888349521 passed Release, ASan/UBSan and minimal runtime: 35 cases in seven
CTest groups. OpenSSL Crypto is a new build/runtime dependency; HTTP remains plaintext
localhost development. TSan's earlier unexpected-mapping limitation remains unresolved.
No running deadlines, load cancellation or signal-driven graceful shutdown were added.
See docs/lifecycle.md and docs/verification/phase-4.md. Phase 5 is not authorized yet.

Combined study PDF is local in the scheduler's ignored output/pdf directory.
Both repositories were public when checked December 30; keep the combined edition
local and preserve source access boundaries if either repository changes visibility.

Phase 4 repeated-workspace trials: 960/960 correct timed requests on the initial
GitHub runner, and another 960/960 in the extended study. Reuse removes additional
vector capacity growth after warmup; mixed small throughput differences are not a
speedup claim. Extended study run 52890481916 completed 32 reloads and 264 post-reload
status/generation checks, but sampled RSS peaked at 1109.73 MiB and did not establish
a low steady-state bound. Document this operational limit; process rollout under a
strict memory budget is preferable until native allocator behavior is profiled.
Raw results and all-trial tables are under benchmarks/results/phase-4*.
