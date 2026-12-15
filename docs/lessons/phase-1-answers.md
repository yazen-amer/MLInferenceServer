# Phase 1 answers

Attempt [the questions](phase-1.md) first. These are reasoning outlines, not scripts
to memorize. Tie each answer to the actual implementation and verification limits.

1. C++ owns the transport boundary, validation, memory lifetimes, output association,
   formatting and timing. ORT executes the exported graph with native CPU kernels.
   Serving overhead and scheduling are our learning targets; handwritten kernels are not.
2. RAII associates resource release with object destruction. Members die in reverse
   declaration order. Declaring environment before session ensures the session is
   released first; a dependent resource must not outlive what it depends on.
3. A character buffer need not be aligned for float, and a pointer cast does not create
   correctly owned float objects or validate byte layout. memcpy into vector<float>
   provides aligned, owned storage and a clear lifetime. Little-endian is an explicit
   build requirement here, not an assumption about all computers.
4. Top-one comparison ignores 999 values and can miss normalization, layout or export
   errors that preserve the largest class. Compare all logits with documented absolute
   and relative tolerance, and check HTTP top-five mapping separately.
5. Loading and first-use work are not per-request work in this design. Reusing a session
   avoids artificial baseline cost. Startup/download/export/warmup are outside warmed
   samples. They still matter operationally and must not be called measured steady latency.
6. Intra-op threads cooperate within an operator. Serving workers run different requests.
   Combining large counts can oversubscribe CPUs, increasing contention and tail latency.
   Phase 1 fixes both handler and intra-op count rather than trusting defaults.
7. There is no measured application queue. A client can still wait in a socket backlog,
   transport task queue, connection scheduling, or for an occupied handler. Zero would
   falsely imply that the entire request had no waiting.
8. Quantiles do not distribute over subtraction; the p95 requests may be different ones.
   Use paired intervals from each request, and avoid combining timestamps from unrelated
   clocks. Server timings also exclude transfer and pre-handler waiting.
9. Instrumented accesses/operations encountered by the tests did not trigger a report.
   Untested paths and uninstrumented runtime internals remain outside that evidence.
   It also does not establish concurrency safety for future phases.
10. No. There is no controlled Python server comparator, and Python inference often
    delegates to the same native kernels. We have a baseline, not a language speedup.

## Scenarios

For a long request with short engine time: an idle keep-alive connection may occupy
the one handler; work may wait in the transport queue; client scheduling or transfer
may contribute. Client latency covers more than handler timings. Inspect connection
behavior, client CPU and per-request server intervals; do not label the residual
automatically as 'inference queue wait'.

For parity failure: verify model/fixture hashes, exact weights, eval mode, RGB versus
BGR, NCHW versus NHWC, normalization, shape, endian/dtype, and the exporter/runtime
versions. Inspect full error patterns and the same fixture through PyTorch. A valid
graph and matching shape are necessary but insufficient numerical correctness checks.

## Exercises and debugging

Borrowing raw HTTP storage risks misalignment even while the string is alive. Retaining
a pointer after the handler/request dies adds a separate lifetime failure. Our current
copy solves both with a straightforward contract. An optimized design must provide
alignment and keep an owning buffer alive through Run, including future queued work.

Client label display: load the prepared labels.json, look up each class_id, and retain
the raw logit label. Do not call logits probabilities or fetch an unrelated label order.

A pointer into result[0] dangles after the local Ort::Value container dies. An apparent
success can be accidental allocator behavior. Return the owned vector, or redesign the
return object to own the Ort::Value for as long as the caller needs its memory. The
second option moves complexity across the API and must be justified before adopting it.
