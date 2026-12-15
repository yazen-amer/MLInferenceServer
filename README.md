# ML Inference Server

A C++ CPU inference server built incrementally to study serving overhead,
concurrency, batching, memory ownership, and performance measurement.

**Phase 1 is implemented and verified.** It runs pretrained ResNet-18 through ONNX Runtime,
with one HTTP handler and batch size one. No custom execution pool or dynamic
batching is implemented yet. 'High performance' is the project's objective, not
an already demonstrated comparison with another server.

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
One handler means health/readiness can wait behind an inference request or an idle
keep-alive connection (bounded by its timeout). Transport pending connections are
limited to 16 and overflow can close a connection. Pre-handler waiting is not timed
by the server's response fields. There is no durable queue, crash retry, running
request deadline, model reload, or graceful draining protocol yet. Stopping the
process can abort requests. The model runtime is a prebuilt, uninstrumented library.
This is a localhost development service, not an authenticated public deployment.
