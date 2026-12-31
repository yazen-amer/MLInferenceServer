# Architectural decisions

## Phase 3 — Bound formation and preserve individual ownership

Group only this fixed model's identical per-image shape/dtype/layout. Use the original enqueue
time as the formation deadline, rechecking the front after peer dequeue. Never restart old budgets
on new arrivals, pad missing requests or hold the queue lock during packing/Run. Partial batches
and close flushing prevent sparse traffic from waiting for a permanently missing full batch.
Keep individual promises and split rows in dequeue order. A model-call failure affects its whole
batch; requests receive exceptions and later batches can run. Queue capacity remains a request count.

Use one contiguous packed tensor and copy output rows for straightforward lifetimes. Extra copies
and activation memory are explicit costs; reusable buffers belong to Phase 4. Keep batch-one/no-delay
as the default because the matched W1 CPU study did not establish a throughput gain. Explicit CLI
flags enable batching; GPU/other-model/other-traffic conclusions are unsupported by this experiment.

## Phase 2 — Own tasks and bound application concurrency

Use a fixed executor with an owning vector/promise per task, a mutex-protected bounded FIFO,
and predicate-based condition-variable waits. Move tasks out of the queue before Run; never hold
the queue mutex across inference. One shared CPU session avoids duplicating model weights;
each request has independent buffers, tensors, RunOptions and outputs. A session-per-worker
alternative increases memory/model initialization. This choice is specific to the CPU provider.

Keep a separate fixed HTTP pool because waiting on a future still occupies a handler. Queue
capacity bounds waiting tasks, not transport connections or total RSS. Reject application-full
with 503/Retry-After; transport overflow can instead close connections. Close rejects new work,
drains accepted work and joins threads, but does not add a process signal/drain protocol.
Preserve serial mode for same-binary comparisons. No batching or deadline policy is included.

Earlier decisions describe Phase 1 unless superseded here.

## 001: One C++ process with ONNX Runtime CPU

The server owns validation, eventual queueing/batching, response association and
instrumentation. ONNX Runtime performs numerical inference. Its C++ RAII wrapper
keeps lifetime rules visible. Model export and numerical parity are required, not
assumed. OpenVINO is a useful Intel-oriented alternative; no speed comparison has
been measured. LibTorch adds deployment machinery; new TorchScript deployment is
not selected because PyTorch deprecates that path. No GPU dependency is needed.

## 002: A real model, with a deliberately narrow tensor API

Use torchvision ResNet-18 IMAGENET1K_V1, exported in eval mode with a dynamic batch
dimension. Phase 1 serves only one preprocessed [1,3,224,224] float32 tensor per
request, in little-endian contiguous NCHW order. Binary input avoids JSON float
parsing dominating a model-serving exercise. Python prepares inputs; JPEG decoding
is outside the measured C++ path. JSON outputs expose top-five class IDs and logits,
not misleadingly labelled probabilities. Generated RGB fixtures check numerical
correctness, not image-classification accuracy on a real-world dataset.

## 003: A fair serial baseline

Load once, validate the model contract, warm up, and run one HTTP handler. Use one
ORT intra-op thread, sequential graph execution, and a fixed graph-optimization
level. Runtime optimization already exists; 'baseline' means no custom serving
optimization, not deliberately disabling all runtime improvements. Never load the
model per request. Direct-call and HTTP measurements have different boundaries.

## 004: Explicit transport boundaries

cpp-httplib provides ordinary blocking HTTP without an async networking framework.
Fix its handler count and pending-connection limit instead of using auto-scaling
defaults. The transport queue is not our future inference queue; it is not timed
by handler instrumentation. Saturated transport admission may close connections,
not return HTTP 503. Keep-alive timeout/count and read/write bounds are explicit.
HTTP readiness shares the serial handler and can wait behind inference. This is a
localhost lab service, not a public hardened deployment.

## 005: Independent, pinned builds and proportionate verification

Linux x86-64 Docker is the supported Phase 1 environment. The host has no C++ build
tools on PATH. CMake pins source downloads by SHA256; ORT uses a versioned official
CPU release with SHA256 verification. Python model tools use a complete version
snapshot in tools/prepare-requirements.lock. Base-image digests are pinned; apt
package repositories and wheel hashes are not fully frozen, so bit-for-bit builds
are not promised. Preparation and build environments are recorded in the evidence.
Use unit tests for input/ordering logic and integration tests against real inference.
Sanitizers check our code; prebuilt ORT itself is not sanitizer-instrumented.

## Primary references

- https://onnxruntime.ai/docs/get-started/with-cpp.html
- https://onnxruntime.ai/docs/performance/tune-performance/threading.html
- https://github.com/yhirose/cpp-httplib#default-thread-pool-support
- https://docs.pytorch.org/vision/0.29/models/generated/torchvision.models.resnet18.html
- https://docs.pytorch.org/docs/stable/notes/cpu_threading_torchscript_inference.html
- https://docs.openvino.ai/2025/openvino-workflow/running-inference/optimize-inference/high-level-performance-hints.html

## Phase 4: quiescent model replacement and per-thread workspaces

Close admission and wait for accepted HTTP leases before touching the current Model.
Construct, validate and warm a candidate before unique_ptr swap; failures keep the
previous model/generation. Preserve an existing explicit drain. Use a separate
try-locked control mutex and leave timed-out drains closed. The gate outlives all
handlers/executor work. Alternatives: shared generation ownership or process rollout;
both can improve availability but complicate retained memory and batch compatibility.

Retain packed/logit vector capacity per executor thread; keep per-request result rows
owned. Reuse flag provides a same-binary allocation baseline. Capacity-growth counters
are not malloc counts and RSS is not a logical ownership metric. Keep Phase 2/3 harnesses
on explicit reuse=0. Admin controls are environment-secret gated and localhost-only;
OpenSSL libcrypto handles comparison, without enabling HTTP TLS. See docs/lifecycle.md.
