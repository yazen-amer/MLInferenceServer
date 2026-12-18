# Phase 2 answers

1. Transport threads own connections/parsing/responses; inference workers limit model
   execution. Separate limits make CPU admission explicit. Blocking HTTP threads remain
   a deliberate scale limit, not an async networking implementation.
2. Both capacity check and insertion hold the queue mutex; dequeue holds it too. No
   competing submit can pass a stale check and overfill the deque.
3. The predicate examines durable protected state. A notification alone is not a task;
   it may precede waiting or a wait may wake without new work. Always recheck under lock.
4. The handler initially owns the vector; a task owns it after submission, then one worker
   owns the task. The task survives independently of the caller's future. Client loss
   does not cancel Run. Destruction occurs when the worker finishes and destroys the task.
5. No. Workers dequeue FIFO but calls have different durations and threads can be
   descheduled. TCP acceptance/handler ordering is a separate transport ordering too.
6. The worker stores current_exception in the promise. get() synchronizes with completion
   and rethrows it in the caller. The worker catches the failure and continues its loop.
7. Holding it through Run blocks dequeue, submit and close while compute runs. That
   serializes work and prevents a peer reaching the two-worker test barrier.
8. It bounds waiting tasks only. Executing tasks, transport bodies, active connections,
   model weights/runtime allocations and outputs consume other memory. Docker's memory
   limit is a separate OS-level boundary and can terminate the process if exceeded.
9. CPUs, caches, bandwidth, runtime threads and the load generator are shared resources.
   More model calls can slow each other; queueing can dominate tails. Compare matched
   serial and one-worker controls rather than assuming a worker-count multiplier.
10. From a caller outside pool workers, close rejects new tasks, drains those already
    accepted and joins workers; repeated close is safe. A hung runner can block it.
    It is not a deadline or a production HTTP drain/cancellation protocol.

Full-queue scenario: a handler that reaches submit sees a full queue and returns 503.
A connection waiting before a handler has not reached that rule; it may wait or be
closed at transport admission. Busy handlers can delay health requests. A timeout on
the client does not stop a worker.

Close race: the mutex orders enqueue against setting closing_. An accepted task must
produce a value or exception before joined shutdown completes; a later submission is
rejected. Completing all accepted futures is the invariant, not a fixed number of wins.

Capacity-one exercise: with W execution workers, at most W run and one waits in the
application queue; additional handlers may validate inputs or encounter rejection.
Counts observed over HTTP depend on arrival/transport timing. The deterministic unit
test gates the running task before testing the queue boundary.

Mutex regression: ExecutesOutsideMutexAndKeepsResultsAssociated cannot complete its
barrier if only one runner can hold the queue lock. The test has an outer timeout, so
failure is observable without inventing a performance threshold.
