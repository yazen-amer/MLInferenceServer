# Architecture and API contract

## Phase 3 extension

The public tensor contract remains one image. The executor selects up to Bmax queued tasks using
the oldest enqueue timestamp plus the configured formation delay. Workers recheck the front after
peers dequeue; all selection occurs under the queue mutex and all packing/Run/splitting outside it.
The HTTP batch runner packs compatible rows, calls Model::run_batch once, validates `[N,1000]`
and splits output into independent owned rows. A shared failure completes each affected promise
with that exception. Close wakes formation waits and flushes partial work.

`batch_size` stays 1 per request; `execution_batch_size` and `batch_index` identify actual grouping.
`engine` and execution windows are shared batch-runner measurements, including pack/split overhead.
Queue time includes capacity and formation waiting. Maximum delay is not a request deadline.
Defaults remain Bmax=1/delay=0 following the CPU measurements; batching is explicitly configurable.
See [the Phase 3 trace](lessons/phase-3.md). The Phase 2 sections below still describe batch-one mode.

## Phase 2 current behavior

```mermaid
flowchart LR
    C[Clients] --> T[Transport pending connections: 16]
    T --> H[HTTP handlers: 8]
    H --> V[Validate and own input]
    V --> Q[Application FIFO: 8 waiting tasks]
    Q --> W[Inference workers: 2]
    W --> M[Shared CPU model session]
    M --> P[Task promise: logits or exception]
    P --> F[Matching handler future]
    F --> R[HTTP response]
    Q -->|full| E[503 and Retry-After]
```

Queued mode is now the default: eight fixed transport handlers, two fixed inference workers,
eight waiting tasks. The handler validates input, moves an owned float vector into a Task,
and waits on its future. A worker pops under the queue mutex, releases that mutex, calls the
shared CPU model session with request-local input/output objects, then fulfills the promise.
Exceptions propagate through the future. Explicit queue-full/closing rejection becomes 503.
The error handler preserves explicit error bodies. Keep transport overflow separate from application rejection.

The executor closes admission atomically, drains accepted tasks and joins threads. Its lifetime
outlasts the HTTP server's handlers. This does not implement a production signal/drain protocol;
external process termination can still abort work. No deadlines or batching are implemented.
The queue bounds waiting task count, not all request buffers or process RSS.

`application_queue_wait` is enqueue-to-dequeue time; serial mode returns null. `timings_us.engine`
measures the runner call. Execution window start/end values use a shared in-process steady
clock and provide evidence of concurrent calls, not proof of simultaneous CPU instructions.
Read [the lesson](lessons/phase-2.md) for the ownership and lifecycle trace.

## Phase 1 baseline contract (historical serial behavior)

The tensor shape, binary validation and model ownership below still apply. References to one
handler and no application pool describe `--mode serial`; queued-mode changes above supersede them.

```mermaid
sequenceDiagram
    participant P as Python preparation tool (offline)
    participant M as Model files and fixture manifest
    participant S as C++ process
    participant O as ONNX Runtime CPU
    participant C as HTTP client
    P->>M: Export pretrained eval model; save PyTorch reference logits
    S->>M: Load ONNX once at startup
    S->>O: Validate tensor contract; warm up 3 calls
    S->>S: Start listener with one handler
    C->>S: POST one preprocessed binary image tensor
    S->>S: Check content type, size, finiteness; own float vector
    S->>O: Borrow input storage for synchronous Run
    O-->>S: Runtime-owned output tensor
    S->>S: Copy 1000 logits; select top 5
    S-->>C: JSON class IDs, logits, local elapsed timings
```

## Scope and configuration

`mlserve --model /models/resnet18.onnx --host 0.0.0.0 --port 8081`

The host default is loopback; Compose explicitly listens on all container interfaces
and publishes only host loopback. Invalid options, missing/corrupt/incompatible
models, or bind failure produce a nonzero exit. Readiness exists only after model
loading and warmup, not while startup is in progress.

Only one dynamic-batch float32 input named `images:[N,3,224,224]` and one output named
`logits:[N,1000]` are accepted as a model contract. The server always executes N=1.
Shape validation does not cryptographically establish that an arbitrary local model
is ResNet-18; use the prepared model and manifest. Tests/benchmarks check every
generated file against the manifest before running. The HTTP process itself does
not verify a model hash or accept user model uploads.

The baseline fixes one HTTP handler, 16 pending transport connections, one intra-op
thread, sequential ORT graph execution, and all ORT graph optimizations. Inter-op
thread count is set to one; sequential mode does not use parallel graph scheduling.
Read/write timeouts are five seconds, keep-alive idle timeout one second, maximum
requests per connection 1000. These are transport bounds, not an inference deadline.
Dependencies and exact CPU runtime release are in `dependencies.json`.

## Input, response, and errors

`POST /v1/models/resnet18/infer` accepts exactly 150528 finite float32 values
(602112 bytes), little-endian, contiguous NCHW, shape `[1,3,224,224]`.
Content type must be exactly `application/octet-stream`. Caller prepares RGB
normalization; no resize, crop, JPEG decoding, tensor-shape JSON, or client batch is
supported. Oversized payloads receive 413; wrong type 415; short/nonfinite input
400; unknown routes 404; unexpected inference failures 500. Network and malformed
HTTP failures may close connections without JSON, particularly transport overflow.

Successful JSON contains five `{class_id, logit}` entries, `batch_size:1`, and
`timings_us`. Logits are raw model outputs, not probabilities. Ties are broken by
ascending class ID. Labels from the same torchvision weights are available in the
prepared `labels.json`. Classification quality is inherited from the pretrained
model; this phase does not independently establish its accuracy.

Timing fields use `steady_clock`:

- `validation`: handler entry through input validation/copy.
- `engine`: `Model::run`, including tensor wrapper construction, ORT Run, output
  shape checking, allocation and copy of all logits. Not CPU kernel-only time.
- `postprocess`: top-five selection and prediction JSON object construction.
- `handler_before_serialization`: the preceding stages, excluding JSON dumping,
  network transfer, transport waiting, and client processing.
- `application_queue_wait:null`: no application queue exists. This does not mean
  the client waited zero time in the transport layer.

Absolute client and server timestamps are not subtracted across processes.
`GET /v1/model` exposes shapes and baseline settings. Health/readiness requests
share the handler and can be delayed; they do not have a dedicated priority lane.

## Ownership and failure boundaries

An HTTP request owns its binary string. `decode_input` copies into a properly
aligned `vector<float>`, avoiding a cast from potentially unaligned character
storage. The handler owns this vector until `Run` returns. ORT's tensor wrapper
borrows it; it must not outlive the vector. ORT owns its output tensor, so `run`
copies logits before the tensor is destroyed. Top-five selection sorts indices,
leaving logits intact. Model members destroy the session before the environment.

No inference pool is implemented in Phase 1; only the transport library owns a
thread. The baseline's absence of concurrent Run calls must not be generalized
into a claim about thread safety of future reusable buffers.

Current stop behavior is process termination. It can interrupt a request and loses
in-memory work. There is no crash recovery, retry, exactly-once claim, cancellation
endpoint, or hard compute deadline. Advanced lifecycle/draining belongs to later
approved phases. Model loading can allocate well beyond weight-file size; no claim
that file size equals RAM use is made.

## Current Phase 4 ownership

The original phase descriptions above are historical. Current lifecycle/admission,
model generation replacement and per-worker reusable workspace rules are specified in
[lifecycle.md](lifecycle.md). Accepted handlers own leases through future completion
and body construction. Replacement requires zero leases; metadata does not read the
mutable model pointer. Execution threads retain float storage, not old sessions.
