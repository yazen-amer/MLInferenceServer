# Phase 1 verification

Completed December 14, 2026 (America/New_York). Linux/CI timestamps use UTC.
Phase 1 only. Phase 2 requires explicit approval.

## Implemented scope

C++20 serial HTTP inference of pretrained torchvision ResNet-18 via ONNX Runtime.
One loaded/warmed session, one handler, B=1, explicit runtime threads. Binary input
validation, top-five logits, local timings, model metadata, and startup rejection.
No custom execution pool, application queue, batching, reload or graceful draining.
The transport queue is bounded separately and does not guarantee HTTP 503 on overflow.

## Correctness evidence

Local Release CTest passed both groups: **7 GoogleTest cases + 5 real-model Python
integration methods**. No failures; 23.66 seconds in a run overlapping a compiler
build. That test duration is not inference performance evidence.

Coverage includes owned/aligned input, wrong byte counts, NaN/inf, deterministic
top-k ties, invalid options, missing/corrupt/incompatible models, readiness/metadata,
repeated HTTP predictions, wrong content type, oversized bodies and unknown routes.

All 1000 logits were compared with independent PyTorch eval outputs for each of
four generated RGB fixtures. Predetermined criterion:
`abs(actual - expected) <= 1e-4 + 1e-4 * abs(expected)`.
Worst absolute error: **0.000007271766662597656**. No tolerance was relaxed.
HTTP top-five outputs agreed too. See [raw parity evidence](phase-1-parity.json).
These checks establish numerical-path agreement, not classification accuracy on a
real-world dataset or universal correctness for every possible tensor.

## Clean-runner CI and sanitizers

[CI run 49444168813](https://github.com/yazen-amer/MLInferenceServer/actions/runs/49444168813)
passed at code/packaging revision `d3f0c67`: preparation, Release CTest, ASan/UBSan
CTest, and a minimal-runtime request through the published port. The same two test
groups passed in the sanitizer build. Project code uses ASan/UBSan with O1 and frame
pointers; prebuilt ONNX Runtime is not instrumented. No sanitizer timing is used as
performance evidence. See [CI metadata](phase-1-ci.json) and
[retained result excerpts](phase-1-ci-excerpt.txt).

A duplicate local sanitizer compilation was cancelled after clean-runner CI passed.
No local sanitizer pass is claimed. Local compilers/builds were stopped before the
baseline started. A redundant runtime rebuild was also cancelled; the already built
runtime image was smoke-tested locally, and final runtime packaging was built and
smoke-tested independently in the successful CI run.

## Model, environment, and reproducibility

- ONNX Runtime 1.32.0 official Linux x64 CPU release: SHA256 verified.
- Preparation: Python 3.12.16, torch 2.14.0+cpu, torchvision 0.29.0+cpu,
  ONNX 1.23.2, NumPy 2.5.4; full environment matches the package-version lock.
- GCC 13.3.0, CMake Release build, fixed intra-op count one and sequential graph
  execution, graph optimizations ALL. Sanitizer builds use their separate flags.
- Host Ryzen 5 8640HS, six physical/twelve logical processors, 7833767936 bytes
  usable RAM. Docker Linux VM: 5156061184 bytes RAM, twelve reported CPUs.
- Benchmark container: two-vCPU quota, 1500 MiB memory limit shared with the client.
  Windows Balanced power scheme; host/thermal variation was not controlled.
- Base images are digest-pinned, source/runtime archives SHA256-pinned, Python
  package versions pinned. Apt repository packages and wheel hashes are not frozen;
  bit-for-bit builds are not promised.

[Model provenance/fixture hashes](phase-1-model-manifest.json),
[host environment](phase-1-environment.json), [image identities](phase-1-images.json).
Two local exports produced the same ONNX hash, including after replacing a yanked
NumPy version discovered during setup. Final fixtures were regenerated in the
corrected pinned environment. No model binaries or weights are committed to Git.

## Repeated initial baseline

Five paired trials completed: **2500 measured direct model calls and 2500 successful
HTTP requests; zero recorded HTTP failures**. Each mode/trial uses 500 observations,
20 additional warmups and three startup warmups. Direct/HTTP order alternates and
fixture inputs rotate. All local builds had stopped; only the scheduler's existing
idle API/database services and ordinary host applications remained. No benchmark
was run against the scheduler or its data.

See [all five trials](../../benchmarks/results/phase-1-summary.md) and
[all raw observations](../../benchmarks/results/phase-1.json).

Across trials: HTTP throughput 13.22-18.03 requests/s; p50 54.44-67.97ms;
p95 60.25-121.39ms; p99 64.05-179.19ms. These are ranges of per-trial statistics,
not confidence intervals. The third trial's higher tails and lower process CPU
utilization are retained without assigning an unverified cause. Direct p50 was
53.15-55.77ms. No speedup, production SLO, or Python comparison is claimed.

HTTP is loopback within the same container, not a separate load-generator machine.
Client latency includes transfer/read but excludes client JSON parsing; throughput
includes client parsing. Engine timing includes tensor wrapping and output allocation/
copy, not just CPU kernels. Pre-handler waiting is uninstrumented. Per-trial p99 has
few tail samples. See [full methodology](../benchmarking.md).

The artifact records serving-code revision `35cb5b7`; `d3f0c67` changes packaging/CI
and adds a smoke helper, leaving C++ and benchmark source unchanged. The exact
benchmark image ID is retained. Later documentation commits do not change the code.

## Local runtime and independence

The non-root runtime image served the expected top-five results through
`127.0.0.1:8081`, with uid 10001, read-only model mount, two-vCPU quota and 1500 MiB
limit. See [functional response](phase-1-runtime-smoke.json) and
[container configuration](phase-1-runtime-config.json). This single request is a
functional smoke check, not a host-port benchmark. The runtime was then stopped.

MLTaskScheduler remains clean at `cd5a87fbecebe563ef75bee4e6bd6316492c37ca`.
Its API/PostgreSQL services were not stopped, modified or reset. Inference uses a
separate repository, dependency environment, Compose project and port. No inference
containers remain running; prepared model/fixtures and images remain available.

clang-format dry run, Python compileall, UTF-8/document links and git whitespace
checks passed. CI intentionally skips documentation/raw-result-only commits.

## Reproduce

From the repository root:

```powershell
docker compose --profile tools run --build --rm prepare
docker compose --profile tools run --build --rm test
docker compose --profile tools run --build --rm sanitize
docker compose up --build -d server
python tools/runtime_smoke.py
docker compose stop server
# Run after builds and tests finish.
$revision = git rev-parse HEAD
docker compose --profile tools run --rm -e "GIT_REVISION=$revision" -v "${PWD}/benchmarks/results:/results" test python3 benchmarks/baseline.py --output /results/repeated-baseline.json
```

Study [Phase 1](../lessons/phase-1.md), attempt its teach-back, and stop before Phase 2.
