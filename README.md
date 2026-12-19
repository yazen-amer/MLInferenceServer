# ML Inference Server

A C++ CPU inference server built incrementally to study serving overhead,
concurrency, batching, memory ownership, and performance measurement.

**Phases 1–3 are implemented and verified.** It runs pretrained ResNet-18 through ONNX Runtime
CPU with eight HTTP handlers, two inference workers and a bounded FIFO of eight waiting tasks.
Every request still has batch size one. Serial mode remains available for controlled comparisons.
Performance measurements describe this local setup; they do not establish superiority over another server.

## Start locally

Requirements: Docker with Linux x86-64 containers, Docker Compose, and Python 3
for the example client. Initial builds download pinned libraries and pretrained
weights. No GPU, paid service, host compiler, or scheduler repository is needed.

```powershell
docker compose --profile tools run --build --rm prepare
docker compose --profile tools run --build --rm test
docker compose up --build -d server
python tools/example_client.py models/generated/input-2.bin
docker compose stop server
```

The preparation step creates a roughly 45 MB pretrained model, four generated
input tensors, independent PyTorch logits, and a manifest with SHA256 hashes and
the preparation environment. Binaries and generated models are ignored by Git;
the recorded verification manifest provides provenance. Generated patterns test
numerical parity, not real-world classification accuracy. No model is downloaded
by the serving process.

Server: `http://127.0.0.1:8081`. Compose project `mlinference` is independent of
MLTaskScheduler; do not stop that project's services or reuse its dependencies.

## API

| Endpoint | Behavior |
| --- | --- |
| `GET /healthz` | Process is serving HTTP |
| `GET /readyz` | Model loaded and three startup warmup calls completed |
| `GET /v1/model` | Tensor contract and fixed baseline settings |
| `POST /v1/models/resnet18/infer` | One binary float32 tensor; top-five class IDs/logits and timings |

Input is exactly **602112 bytes**, little-endian float32 `[1,3,224,224]`, contiguous
NCHW order. Use `Content-Type: application/octet-stream`. Expected preprocessing:
RGB values in [0,1], channel mean `[.485,.456,.406]`, std `[.229,.224,.225]`.
The server checks byte count and finiteness, not whether a tensor depicts an image.
See [the complete contract](docs/architecture.md) for errors and timing boundaries.

## Verify and measure

```powershell
docker compose --profile tools run --build --rm sanitize
docker compose --profile tools run --rm test python3 tools/integration.py --binary build/mlserve --models /models --evidence /evidence/phase-1-parity.json
$revision = git rev-parse HEAD
docker compose --profile tools run --rm -e "GIT_REVISION=$revision" -v "${PWD}/benchmarks/results:/results" test python3 benchmarks/baseline.py --output /results/repeated-baseline.json
```

Run benchmarks after builds and tests finish. The default baseline runs five
trials of 500 requests, with client concurrency one. Both direct C++ calls and
loopback HTTP are measured; their boundaries differ. They are not kernel-only
versus image-to-prediction timings. The benchmark container has a two-vCPU quota
and 1500 MiB memory limit shared with the Python client.

- [Architecture and ownership](docs/architecture.md)
- [Decisions and alternatives](docs/decisions.md)
- [Roadmap and phase gates](docs/roadmap.md)
- [Benchmark method](docs/benchmarking.md)
- [All five initial baseline trials](benchmarks/results/phase-1-summary.md) and [raw samples](benchmarks/results/phase-1.json)
- [Phase 1 lesson](docs/lessons/phase-1.md) and [separate answers](docs/lessons/phase-1-answers.md)
- [Phase 1 verification](docs/verification/phase-1.md)
- [Resume state for the next session](PROJECT_STATE.md)

## Current limits

Linux x86-64 is the verified deployment target. No native Windows build is claimed.
Health/readiness can wait when all HTTP handlers are occupied, including handlers waiting
for inference. Transport pending connections are
limited to 16 and overflow can close a connection. Pre-handler waiting is not timed
by the server's response fields. There is no durable queue, crash retry, running
request deadline, model reload, or graceful draining protocol yet. Stopping the
process can abort requests. The model runtime is a prebuilt, uninstrumented library.
This is a localhost development service, not an authenticated public deployment.

## Phase 2

The application queue rejects new tasks with HTTP 503 and `Retry-After: 1` when full.
Transport overflow is a separate limit and may close a connection. FIFO dequeue does not
promise FIFO completion. Each task owns its input and promise; the model session is shared.
`timings_us.application_queue_wait` measures enqueue to worker dequeue, excluding transport waiting.
`execution_window` uses one process's steady clock to inspect overlapping model calls.

CLI options: `--mode serial|queued`, `--http-handlers 1..32`, `--inference-workers 1..8`,
`--queue-capacity 1..64`. Defaults are queued/8/2/8. Serial mode forces one handler and skips
the application executor. ONNX Runtime intra-op threads remain one. Phase 2 comparisons explicitly
select maximum batch size one; the dynamic batching extension is described below.

```powershell
docker compose --profile tools run --rm test python3 benchmarks/concurrency.py --output /evidence/phase-2-repeat.json
```

Run performance work by itself after builds/tests. See [Phase 2 verification](docs/verification/phase-2.md),
[all measurements](benchmarks/results/phase-2-summary.md), [the study guide](docs/lessons/phase-2.md),
and [separate answers](docs/lessons/phase-2-answers.md).

## Dynamic batching (Phase 3)

The worker can combine compatible requests into one real `[N,3,224,224]` model call and return
each output row to its own caller. Configure `--max-batch-size 1..8` and `--batch-delay-ms 0..100`.
Partial batches execute after the oldest request's formation budget expires. This delay does not
bound transport waiting, busy-worker queueing or computation. Every HTTP request still contains
one image and returns `batch_size:1`; `execution_batch_size` and `batch_index` describe its grouping.

Default serving keeps Bmax=1/delay=0. The local CPU study did not establish a batching throughput
gain, so batching is opt-in. To try Bmax=4 with a 2 ms formation budget:

```powershell
docker compose stop server
docker compose run --rm --service-ports server --model /models/resnet18.onnx --host 0.0.0.0 --port 8081 --max-batch-size 4 --batch-delay-ms 2
```

Use concurrent clients to observe batching. One closed-loop client only produces size-one batches.
The queue bounds requests; batch packing and runtime activations consume additional memory.

[Study guide](docs/lessons/phase-3.md) · [Separate answers](docs/lessons/phase-3-answers.md) ·
[All measurements and chart](benchmarks/results/phase-3-summary.md) · [Verification](docs/verification/phase-3.md).
Phase 4 has not started.
