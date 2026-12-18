# Development roadmap

Approved December 14, 2026. Time is flexible; progress depends on understanding.
Agent implementation time is separate from the user's study/review/exercise time.
Phases 1 and 2 are complete. Phase 2 was approved December 15, 2026. Phase 3 is the next gate.
Rough user-learning budget: 20-30 focused hours, revisited when concepts need practice.
This is an estimate, not a deadline or a requirement to complete every phase over break.

| Phase | Independently verifiable milestone | Main learning |
| --- | --- | --- |
| 1 | Real pretrained CPU inference; serial HTTP and direct-call baselines; parity checks; reproducible build | C++ lifetimes, tensor layout, linking, warmup and measurement |
| 2 | Concurrent handlers, explicit inference pool, bounded FIFO, result association | Mutexes, condition variables, ownership, thread oversubscription |
| 3 | Configurable batch size/delay; partial batches; split outputs; batch-one comparison | Amortization, throughput/latency, batch compatibility |
| 4 | Readiness lifecycle, reusable buffers, controlled drain/reload and failure behavior | RAII, exception safety, allocator retention, peak memory |
| 5 | Admission rejection, queued deadlines, running-timeout semantics, graceful shutdown | Backpressure, terminal races, resource release, response vs compute |
| 6 | Profiles and individually justified optimizations, including regressions | Bottlenecks, cache/allocation costs, controlled experiments |
| 7 | Complete reproducible study, clean-build review, interview and resume evidence | Defending claims, limitations, extension and debugging |

Every phase ends with behavior tests, correctness/simplicity review, documentation,
real commits, verification reports, and a lesson. Ask for explicit approval before
the next phase. Each lesson includes first-principles explanations tied to code,
a request trace, alternatives, failure/scaling analysis, 5-10 interview questions
with separate answers, two scenarios, a debugging exercise, and a teach-back check.

Initial scope: one stateless ResNet-18 model, fixed per-example image tensor shape,
one example per request, float32 CPU execution. No GPU, LLM streaming, distributed
workers, training endpoints, durable jobs, arbitrary model uploads, or UI dashboard.

Bound transport queues and payloads immediately. Bound application queues when
introduced in Phase 2. Add timing in Phase 1 rather than waiting for optimization.
Treat batching delay as distinct from an end-to-end deadline. A timed-out response
does not prove an inference call stopped, particularly within a shared batch.

Keep the original Release/batch-one/single-thread baseline and a later tuned
batch-one comparator. Never add artificial work to make the baseline look slower.
Retain all reported trials and errors. Do not benchmark both portfolio projects
simultaneously or claim shared CI runner timings are stable performance evidence.
