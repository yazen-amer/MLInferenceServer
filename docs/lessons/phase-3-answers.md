# Phase 3 answers

1. Batching runs a single graph call over an N-row tensor. Threads can instead run separate calls;
   the server can do both, but they have different overhead, memory and scheduling behavior.
2. A model could mix examples through training-mode batch statistics or explicit cross-row operations.
   This fixed eval model is checked against independent fixtures; arbitrary models are unsupported.
3. The runner owns the packed vector through Run. ORT's output is copied before its tensor dies;
   each promise receives a separate owned output row. No handler borrows released packed storage.
4. Resetting on arrivals could postpone an old task indefinitely. Its own enqueue time bounds the
   intentional wait policy even as younger tasks join.
5. Recheck the surviving queue front and its deadline under lock. The queue may be empty, full or
   contain younger rows; a stale deadline must not become a new task's policy anchor.
6. Workers can already be occupied, requests can wait in transport, and computation/serialization
   also take time. Formation delay is neither a queue-capacity wait bound nor a request deadline.
7. Every caller waits for the shared call to finish. Time/N is an amortized cost estimate, not the
   elapsed inference latency experienced by that request.
8. Arrivals are sparse or uneven, clients may still be uploading, a deadline expires, close flushes,
   or another worker takes rows. Maximum size is an upper bound, not padding or a minimum.
9. Each promise receives the batch exception. One error does not publish another row's output,
   and the worker can process subsequent batches. No automatic retry is introduced.
10. Representative arrivals, compatible semantics, correctness checks, throughput and tail latency,
    actual fill, CPU/RSS, failures, repeated matched controls and a stated latency budget. These
    small local measurements alone are insufficient for a general production recommendation.

Scenario A: a throughput-oriented offline caller may accept a larger p95 within its explicit budget.
An interactive deadline might reject that trade. Measure tails/errors under representative arrivals,
including sparse traffic and overload, and keep the batch-one comparison identical otherwise.

Scenario B: one closed-loop client cannot send another request until its first response arrives.
It pays formation delay yet executes partial size-one batches. Compare Bmax=1/delay=0 using the
same binary, runtime threads and transport/worker settings.

Exercise: predict full/partial batches from offered concurrency rather than simply reading Bmax.
Inspect the actual unique-model-call histogram. The debugging error is caught when distinct fixtures
expect distinct top-five/logit rows; the full-logit direct check also guards numerical batching behavior.

Teach-back: the worker may be busy for 200 ms while the task queues. Its formation budget expires
without reserving CPU. It is then selected without a fresh delay and still needs the entire model
call plus response handling. A deadline would need a separate terminal-state/cancellation policy.
