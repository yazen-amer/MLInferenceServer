# ML Inference Server

A C++ inference server for studying what happens between sending an inference request and getting a prediction back. The main focus so far has been concurrency, queueing and batching rather than implementing a model runtime from scratch.

It serves pretrained ResNet-18 on the CPU using ONNX Runtime. The model is loaded and warmed at startup, with an optional controlled reload. The server takes preprocessed tensors, not image files.

## Running it

Requires Docker with Linux x86-64 containers, Compose, and Python 3 for the example client. No GPU or host C++ compiler is required.

```powershell
docker compose --profile tools run --build --rm prepare
docker compose --profile tools run --build --rm test
docker compose up --build -d server
python tools/example_client.py models/generated/input-2.bin
docker compose stop server
```

Preparation exports the pretrained model (about 45 MB) and generates four input tensors and reference PyTorch outputs. The generated files aren't checked into Git. These inputs are used to check numerical correctness, not image classification accuracy.

The server runs at `http://127.0.0.1:8081`. This repository runs independently of MLTaskScheduler.

## Request path

```text
HTTP request -> validate/copy tensor -> task queue -> inference worker
                                                     |
HTTP response <- future/promise <---------------- model output
```

By default there are eight HTTP handlers, two inference workers and room for eight waiting tasks in the application queue. A handler submits a task and waits for its future. The task owns the input, so it doesn't depend on the lifetime of the HTTP request buffer.

Workers share one model session. Each worker can pull multiple requests from the queue, combine their tensors into a batch, and split the outputs back into individual results. The queue mutex isn't held while the model runs.

A full application queue returns HTTP 503 with `Retry-After: 1`. The separate transport backlog can also fill up. Serial mode uses one handler and no inference executor, so there is a simpler baseline for comparison.

### API

| Endpoint | Description |
| --- | --- |
| GET /healthz | HTTP health check |
| GET /readyz | 200 while admission is ready; 503 while draining or loading |
| GET /v1/model | Contract, settings, lifecycle, generation and workspace counters |
| POST /v1/models/resnet18/infer | Top five class IDs, logits and timings |

Input: little-endian float32, NCHW shape `[1,3,224,224]` (602112 bytes), with content type `application/octet-stream`. RGB values are scaled to [0,1], then normalized with mean [0.485, 0.456, 0.406] and standard deviation [0.229, 0.224, 0.225]. See [example_client.py](tools/example_client.py) and the [full input contract](docs/architecture.md).

## Batching experiment

Batching is implemented but disabled by default. To try a maximum batch of four with a 2 ms formation delay:

```powershell
docker compose stop server
docker compose run --rm --service-ports server --model /models/resnet18.onnx --host 0.0.0.0 --port 8081 --max-batch-size 4 --batch-delay-ms 2
```

Use concurrent clients to try partial and full batches. Each HTTP request still contains one tensor. The batch delay is measured from the oldest queued request; it is not a deadline for the entire request.

I wanted to compare whether grouping requests would improve throughput on the CPU. The recorded experiment used one inference worker, eight HTTP handlers, a queue of eight and a two-vCPU container shared with the client. Results below are medians of three trials with eight concurrent clients:

| Max batch size | Batch delay | Requests/sec |
| --- | --- | ---: |
| 1 | 0 ms | 18.11 |
| 4 | 0 ms | 18.05 |
| 4 | 2 ms | 17.61 |
| 8 | 2 ms | 17.56 |

Batching did not show a convincing throughput gain in this setup. It also added memory overhead, and a single closed-loop client never formed batches larger than one. For that reason the default is still batch size one with no delay. These results don't tell us how batching would perform on a GPU or with a different model.

[All batching trials, latency and memory measurements](benchmarks/results/phase-3-summary.md)

## Tests and benchmarks

```powershell
docker compose --profile tools run --build --rm test
docker compose --profile tools run --build --rm sanitize
docker compose --profile tools run --rm test python3 benchmarks/concurrency.py --output /evidence/phase-2-repeat.json
```

Run performance experiments separately from builds and tests. Phase 4 CI passed Release, ASan/UBSan and minimal-runtime checks with 35 individual cases across seven CTest groups. Model output is compared against independently generated PyTorch reference logits.

- [Serial baseline](benchmarks/results/phase-1-summary.md)
- [Concurrency measurements](benchmarks/results/phase-2-summary.md)
- [Benchmark method](docs/benchmarking.md)
- [Latest verification](docs/verification/phase-4.md)

## Main source files

- [http_server.cpp](src/http_server.cpp): request handling and responses
- [executor.cpp](src/executor.cpp): queue, worker threads, batching and futures
- [model.cpp](src/model.cpp): ONNX Runtime calls and tensor handling
- [input.cpp](src/input.cpp): input validation

The major configuration flags are `--mode serial|queued`, `--http-handlers`, `--inference-workers`, `--queue-capacity`, `--max-batch-size` and `--batch-delay-ms`.

## What's missing

Only one CPU model is supported. Requests waiting before an HTTP handler starts aren't included in server timing fields. There are no running-request deadlines or graceful signal-driven shutdown yet. This is meant for local use rather than a public authenticated service. Native loading is synchronous and can raise peak memory while the old session is retained.

## Model lifecycle

Phase 4 adds per-worker reusable packing/logit buffers and optional admin controls.
Reload closes admission, finishes accepted work, then validates and warms the replacement
before swapping it in. A failed candidate leaves the old model usable. An explicit
drain stays drained until resumed. Buffer reuse can be disabled with `--reuse-buffers 0`.

Admin endpoints are disabled unless `MLSERVE_ADMIN_TOKEN` is supplied in the environment.
Use an empty authenticated POST to `/admin/drain`, `/admin/reload` or `/admin/resume`.
The [lifecycle notes](docs/lifecycle.md) explain file publication, timeout behavior,
memory ownership and examples. Start with the [Phase 4 lesson](docs/lessons/phase-4.md)
and try its questions before opening the [answers](docs/lessons/phase-4-answers.md).

Buffer reuse reduced repeated vector growth in the [recorded study](benchmarks/results/phase-4-summary.md),
without a convincing throughput gain. Repeated reloads still retained substantial native
memory; use the [extended observations](docs/verification/phase-4.md) when discussing that limit.

This is an AI-assisted learning project. The [design notes](docs/decisions.md), [roadmap](docs/roadmap.md), [working notes](PROJECT_STATE.md) and [study exercises](docs/lessons/) document the implementation stages and concepts to review. Raw measurements are retained alongside summaries.
