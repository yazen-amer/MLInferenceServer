# Phase 1: Follow one request through real inference

Use this in one longer session or split it across two shorter ones. Reading time
is not the gate: being able to explain the ownership and measurement boundaries is.
Keep [the answers](phase-1-answers.md) closed for the first attempt. Read
[architecture.md](../architecture.md) and the actual verification report alongside
the code. No assumption of advanced C++ knowledge is required.

## First, draw the system

There are two separate activities. Offline Python prepares a pretrained model and
independent expected outputs. At runtime, one C++ process loads that model once,
then repeatedly accepts inputs and calls ONNX Runtime. Python is not in its serving
path. The learned numerical weights are real; the four input images are generated
patterns for engineering tests. Agreement on those patterns is not an accuracy study.

Draw: HTTP bytes -> owned floats -> borrowed ORT input -> runtime-owned logits ->
owned output copy -> top-five JSON. Label who owns each allocation and when it dies.

## 1. Model preparation: tools/prepare_model.py

**Problem:** a program that returns plausible-looking numbers is not necessarily
running the intended model correctly. **Mechanism:** load named torchvision weights,
put the model in evaluation mode, export ONNX, and save full PyTorch reference logits
for four normalized inputs. Record seeds, versions, shapes and file hashes.

**Role and choice:** Python handles model export; C++ handles serving. Using pretrained
ResNet-18 gives actual inference without turning this into a training project. A toy
linear model would simplify debugging but exercise much less CPU work. A huge language
model would introduce tokenization, generation and memory concerns before ownership
and measurement are understood.

**Failure and scale:** wrong normalization, channel order, export semantics or weights
can change predictions while the server still returns HTTP 200. Exporting a dynamic
batch dimension is preparation for future work, not proof that batching is implemented.
Model downloads and preparation consume memory; they do not happen per request.

**Inspect:** weights selection, eval(), dynamic_shapes, fixture normalization, manifest.
**Explain aloud:** why compare all 1000 logits instead of just the top class?

## 2. Model and RAII: include/mlserve/model.hpp, src/model.cpp

**Problem:** runtime handles and tensor buffers must outlive the operations that use
them. **RAII** means tying a resource's lifetime to an object's lifetime. Destructors
release resources when scope ends, including when an exception unwinds the stack.

**Mechanism:** Model owns an Ort::Env and Ort::Session. Members are destroyed in reverse
declaration order, so the session dies first. A session contains the loaded graph and
weights; Run executes it on a tensor. Inputs and outputs are not the same ownership
case: the input wrapper borrows a vector, while ORT owns the returned output tensor.
The code copies logits before the tensor is destroyed.

**Choice and alternatives:** loading once avoids repeated setup without artificial
baseline slowdown. Copying 1000 floats is easy to reason about. Returning a raw output
pointer would require retaining the owning Ort::Value; skipping that owner creates a
dangling pointer. A reusable output buffer may help later, but sharing it between
threads would require a new ownership design.

**Failure and scale:** incorrect member lifetime or an escaped tensor pointer can cause
use-after-free. More requests do not imply more Model objects. Phase 1 uses one handler;
its correctness says nothing about future concurrent reuse of mutable buffers.

**Inspect:** constructor contract checks, run(), warmup(), member declaration order.
**Explain aloud:** which objects are alive while Session::Run uses input.data()?

## 3. HTTP boundary: src/input.cpp, src/http_server.cpp

**Problem:** network input is bytes, not a trusted, aligned tensor. **Mechanism:** check
the content type, exact byte count and finite values; copy bytes into vector<float>;
call Run; sort indices to select five outputs; serialize JSON. memcpy copies the
representation safely without treating an arbitrarily aligned string pointer as floats.

**Choice and alternatives:** fixed binary tensors avoid expensive JSON float parsing
and extra image-decoding dependencies. The cost is a less friendly API; the example
client and preparation tool define the layout. Accepting JPEGs would measure a different
pipeline and require matching preprocessing. NCHW means batch, channels, height, width;
swapping channels changes values' meaning even if the byte count is correct.

**Failure and scale:** NaN/inf is rejected; unexpected nonfinite model output fails.
The library owns a bounded transport queue, not our future application queue. One idle
keep-alive connection can occupy the sole handler until its timeout. Readiness can also
wait. A finite transport queue does not mean all overload is a JSON 503 response.

**Inspect:** decode_input(), top_indices(), ThreadPool configuration and Post handler.
**Explain aloud:** why is application_queue_wait null rather than zero?

## 4. Runtime threads and baseline: src/main.cpp, benchmarks/baseline.py

**Problem:** a timing number means little without a defined interval. **Mechanism:** use
a monotonic clock around Model::run, and separately time an HTTP request through receipt
of its response. Warmup avoids mixing first-use setup into the steady-call samples.

**Choice and alternatives:** one intra-op thread makes the initial baseline explicit.
Intra-op means parallelism inside an operator; it differs from serving multiple requests
at once. Keeping graph optimizations enabled means the runtime is still doing useful
optimization. Later tune batch-one as well as batching, rather than only beating a weak
configuration. Cold-start latency remains important but is a separate experiment.

**Failure and scale:** client/server work share the container's CPU quota. The engine
timer includes wrapper/allocation/copy costs, not just kernels. Successful-response
percentiles can hide failures unless failures are retained. Five trials of 500 samples
still provide only a handful of tail observations per trial; p99 is descriptive here.

**Inspect:** microbenchmark(), steady_clock timing fields, HTTP trial loop, summary().
**Explain aloud:** why isn't HTTP p95 minus engine p95 a valid p95 overhead calculation?

## 5. Verification and builds: CMakeLists.txt, tests/, tools/integration.py

**Problem:** a passing example request is not a complete correctness argument.
**Mechanism:** GoogleTest checks boundary/ordering/config behavior; integration tests
compare all logits with PyTorch, inspect HTTP predictions and errors, and reject bad
models at startup. Check fixture hashes before trusting expected outputs. ASan checks
instrumented memory accesses; UBSan checks selected undefined operations.

**Choice and alternatives:** real-model integration costs more than mocks but catches
export, shape, linking and ownership mistakes. Unit tests isolate inexpensive edge cases.
A prebuilt ORT library is not instrumented by our compiler flags, so passing sanitizers
does not prove every runtime implementation is memory-safe. Performance measurements
must use the Release image rather than the sanitizer build.

**Inspect:** test names, tolerance calculation, generated manifest, imported ORT CMake
target, dependencies.json and the Docker stages. Reproducibility includes external
artifacts and toolchains, not merely the source code.

## Trace a request yourself

1. Start server with the prepared model. Before listen: load, contract check, three warmups.
2. Send input-2.bin. It contains normalized seeded RGB pixels, exactly 602112 bytes.
3. The handler creates its own float vector and records validation time.
4. Model::run wraps that vector, synchronously calls ORT, checks/copies 1000 logits.
5. The runtime output object dies. The copied vector remains valid.
6. The handler selects five class IDs/logits, constructs JSON, and returns the response.
7. All request-local vectors die. The loaded model session stays alive for the next request.

Predict what changes if step 4 throws. Then find the error handler in the code.

## Interview questions: try before opening answers

1. What does the serving code implement, and what does ONNX Runtime implement?
2. What is RAII, and why does Model's member declaration order matter?
3. Why not reinterpret_cast the HTTP body to float*?
4. How can the top class match while the inference implementation is still wrong?
5. Why load/warm once, and what latency does that exclude?
6. How are runtime intra-op threads different from inference-worker threads?
7. What does a null queue-wait field tell us, and what doesn't it tell us?
8. Why can't we subtract independently computed p95 values to isolate overhead?
9. What does a successful sanitizer run establish and what does it miss?
10. Can we claim this C++ server is faster than Python from these results?

## Scenarios

- A valid request waits a second, but its engine time is only tens of milliseconds.
  Give three possible explanations, and identify which clocks/measurements would help.
- The model file loads and returns the right output shape, but reference parity fails
  for every input. What would you check before blaming C++ floating-point behavior?

## Small exercises

1. Predict the test failure if decode_input borrows request.body storage rather than
   owning floats. Explain alignment and lifetime separately; do not actually introduce
   an unsafe cast into the real serving path.
2. Change the example client's display to include labels from labels.json while leaving
   the API unchanged. Explain why class IDs and labels must use the same weight version.

Debugging prompt: someone returns result[0].GetTensorData<float>() from run() instead of
a vector. Describe the bug, when it may appear, and a minimal safe repair.

## Ready-to-explain checklist

- [ ] I can draw ownership through the entire request without looking at the code.
- [ ] I can explain NCHW, float32 byte count, normalization, and logits.
- [ ] I can distinguish load, warmup, engine, handler and client latency.
- [ ] I can state Phase 1's actual concurrency and shutdown limitations.
- [ ] I can reproduce a request and point to the numerical parity evidence.
- [ ] I can explain why no throughput improvement or Python comparison is claimed.

Teach-back: **Why does this server copy the input into one vector and the output into
another, even though avoiding copies sounds faster? What would have to change to
remove either copy safely?** Stop here; Phase 2 needs explicit approval.
