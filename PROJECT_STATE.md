# Project state

Phase 1 completed December 14, 2026. Phase 2 approved December 15, 2026 (America/New_York)
by the request to continue both projects. Phase 2 is implemented; see its verification report
and raw concurrency measurements. Stop before Phase 3 until separately approved.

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
No batching, reload, or advanced deadline/shutdown protocol until their respective phases.

Repository: https://github.com/yazen-amer/MLInferenceServer (private), main tracks origin/main.

## Implemented and verified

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

Known limits: no batching, model reload, compute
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
Default queued mode: H8/W2/Q8; serial mode retained. Batch size stays one.
Next phase only after approval: Phase 3 dynamic batching per the roadmap. Stop here.
