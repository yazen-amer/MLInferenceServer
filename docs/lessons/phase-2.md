# Phase 2: Who owns a request while it waits?

Read this at your own pace, in one longer session or two shorter ones. Keep
[the answers](phase-2-answers.md) closed initially. The gate is understanding, not
time spent reading. Start with executor.hpp, executor.cpp and http_server.cpp.

## What changed

The default server now has eight HTTP handlers, two inference workers and room for
eight waiting inference tasks. All requests still contain one image; batching is
not implemented. `--mode serial` retains a single handler running the model directly.
The phase adds queue-wait measurements and process-local model-call intervals.

## 1. A fixed executor: executor.hpp / executor.cpp

**Problem:** a blocking model call used to occupy the only HTTP handler. We need
several callers without creating a new execution thread for every request.
**Mechanism:** Executor starts a fixed vector of threads. Each takes a task from a
FIFO deque, releases the mutex, executes the runner, and completes that task's promise.
One CPU session is shared, but each Run has separate input, RunOptions and outputs.
Concurrency means calls can be in progress together; parallelism means the machine actually
executes work at the same instant. More threads do not create more CPU capacity.
ORT's CPU concurrency contract permits concurrent Run calls; this is not a guarantee
for every execution provider or for future shared mutable buffers.

**Why:** a small explicit pool exposes the serving concepts without writing an async
network stack. Alternatives are executing directly on transport threads, one session
per worker, or an asynchronous event loop. Direct execution couples HTTP capacity to
compute; duplicated sessions can duplicate memory; an async stack adds lifetime and
callback complexity. Threads here share a loaded model and explicit ownership rules.

**Failure and scale:** more workers can oversubscribe CPU/runtime threads, contend on
memory bandwidth and increase latency. There is no claim that two workers always
beat one. If a runner hangs, one worker is lost and close() can wait indefinitely;
compute deadlines belong to a later phase. Inspect work(), particularly where the
mutex scope ends. Explain why a lock around Run would accidentally serialize the pool.

## 2. Bounded FIFO and a condition variable

**Problem:** accepting work faster than it completes otherwise grows memory forever.
submit() checks capacity while holding the same mutex that protects enqueue/dequeue.
It either transfers a task into the queue or rejects it; the check and insertion are
one atomic critical section. A condition variable parks idle workers without polling.
A mutex permits only one thread at a time into its protected section. `lock_guard` and
`unique_lock` release the lock when their scope ends, including exception exits; this is
RAII, where an object's lifetime manages a resource. `unique_lock` can temporarily release
the mutex while waiting and reacquire it before checking the queue again.
Its predicate is `closing_ || !queue_.empty()` because notifications are not stored
tasks and waits can wake spuriously.

**Trade-offs:** the queue bounds waiting tasks, not total HTTP connections or all RAM.
At most W tasks execute and Q wait, while HTTP handlers can still own request bodies.
FIFO describes dequeue order, not request arrival over the network or response order.
A mutex/deque is straightforward; a lock-free queue would introduce memory-ordering
and reclamation questions without an evidenced bottleneck. One worker's long task can
delay later tasks; priorities and batching are deliberately absent.

Inspect submit(), available_.wait and pop_front. Explain what happens if a notification
arrives before a worker starts waiting, and why the predicate still finds the task.

## 3. A task owns input and a promise

Task contains a vector<float>, enqueue time, and promise<Execution>. Its unique_ptr
moves from submit() into the deque and then to one worker.
`unique_ptr` expresses one owner and destroys the task when that owner leaves scope.
`std::move` permits transfer of the vector/pointer's storage instead of copying all floats;
the moved-from object remains valid but its old contents must not be relied upon.
The HTTP handler retains
the future, not a pointer into the task. A **promise** publishes one result or exception;
the corresponding **future** waits for that publication. get() rethrows a worker's
exception in the waiting handler.

This solves request/result association even when requests finish out of order. A raw
pointer to a handler-local vector could dangle if its lifetime ended before execution.
Copying request objects into global slots would risk accidentally giving one caller
another caller's logits. Ownership transfer is easier to inspect than a shared buffer.

After Run, the worker moves the owned output vector into the promise and destroys the
task. HTTP postprocessing owns the result independently. A disconnected client does
not cancel computation; it may continue and its response may be discarded. Never
assume that a future's destructor terminates a thread or frees work still in use.

## 4. HTTP admission and timing

The transport pool is separate from the inference pool. A handler validates input,
submits it, waits on its future and builds JSON. A full application queue returns 503
with Retry-After. A saturated transport queue can instead close a connection before
our handler runs. Health/readiness use transport threads too, so they can be delayed.

The application queue timer begins at enqueue and ends at dequeue. Engine time covers
the model wrapper and Run, not time spent awaiting its future. Handler time includes
waiting and handoff overhead; serialization and network time remain outside it.
Execution windows use the same server process's steady clock, so overlapping windows
demonstrate concurrent model calls. They are not Unix timestamps or cross-host clocks.

Alternatives include callback responses and dedicated health threads. We keep blocking
handlers for readability and cap their count. Making more transport threads does not
automatically make the model faster. There are no request deadlines in this phase.

## 5. Closing and tests

close() rejects future submissions, wakes idle workers, drains accepted tasks and
joins threads. A once_flag makes repeated close calls safe. Constructor failure also
closes already-created threads, preventing std::thread destruction from terminating
the process. This is an executor lifetime rule, not a graceful HTTP shutdown feature.
SIGTERM can still interrupt the process; full server draining belongs to Phase 5.

Tests use gates and barriers instead of pretending long sleeps prove races are safe.
One blocked worker makes queue-full behavior deterministic. A two-worker barrier would
deadlock if Run held the queue mutex, so it checks actual overlap. Exceptions reach
only the affected future. Concurrent submit/close resolves all accepted futures.
Real-model tests send 24 mixed fixtures concurrently and compare top-five outputs.
Existing tests still compare full logits independently with PyTorch.

ThreadSanitizer was attempted locally but failed before running tests with an
unexpected-memory-mapping error. No TSan pass or race-freedom proof is claimed.
Address/undefined-behavior checks are different tools and do not establish absence
of data races; consult the phase verification report for actual completed checks.

## Trace it

1. Handler A copies valid bytes into owned floats, moves them to task A, gets future A.
2. Worker 0 dequeues A and releases the mutex. Worker 1 can simultaneously dequeue B.
3. A and B call the same CPU session with separate vectors/tensors/run options.
4. B finishes first and publishes only to promise B. Handler B can respond immediately.
5. A eventually publishes its own logits. No global response slot was shared.
6. If A throws, future A rethrows; worker 0 returns to waiting for another task.

## Questions (answers separate)

1. Why are HTTP handlers and inference workers separate pools?
2. What makes the capacity check race-free with enqueue/dequeue?
3. Why does the condition-variable wait need a predicate?
4. Who owns the input at each point? What if the client disconnects?
5. Does FIFO imply responses arrive in order?
6. Why can a worker exception be handled in the HTTP thread?
7. Why must the queue mutex be released before inference?
8. Does a queue of capacity eight mean eight total requests or bounded RSS?
9. Why can more workers reduce throughput or worsen tail latency?
10. What exactly does close() guarantee, and what does it not guarantee?

Scenarios: (a) Both workers are stuck in model calls and the queue is full. Which
requests receive 503, and can health checks still stall? (b) A caller invokes close
while two threads submit. What are the valid outcomes for each submission?

Exercise: change --queue-capacity from eight to one, predict admitted/running/waiting
counts, then run the functional admission test. Do not describe this as an SLO test.
Debugging exercise: move the runner invocation inside the mutex scope. Predict which
barrier test detects the regression before making the change in a disposable branch.

Checklist: explain ownership without code; draw both queues; distinguish FIFO from
completion order; explain exception propagation, predicate waits and close/submit
linearization; interpret throughput and latency together; state the TSan limitation.

Teach-back: **The HTTP handler has moved its vector and is blocked in future.get().
Why is the input still alive, and which object eventually destroys it?** Stop before Phase 3.
