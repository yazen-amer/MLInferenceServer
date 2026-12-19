# Phase 3: batching several requests into one model call

Read `executor.cpp`, `http_server.cpp`, `model.cpp`, `test_batching.py` and
`benchmarks/batching.py`. Keep [the answers](phase-3-answers.md) closed until you have tried
the questions. Use one longer session or two shorter ones; explaining the trace matters more
than finishing the reading quickly.

## What changed

Every HTTP request still contains one image. The execution worker can now combine several queued
requests into a tensor shaped `[N,3,224,224]`, run the real CPU model once, and split `[N,1000]`
logits back to their matching callers. Maximum N and formation delay are configurable. Partial
batches execute when the oldest request's delay budget expires; close also flushes pending work.

```mermaid
flowchart LR
    A[Request A: owned image] --> Q[FIFO]
    B[Request B: owned image] --> Q
    Q --> P[Pack contiguous tensor N,C,H,W]
    P --> M[One CPU model Run]
    M --> S[Split output rows]
    S --> PA[Promise A: row 0]
    S --> PB[Promise B: row 1]
```

## Forming a batch without losing ownership

Each Task still owns its input, enqueue timestamp and promise. Under the mutex a worker waits for
queued work, then considers `oldest.enqueued + delay`. A full batch can start immediately. New
arrivals do not restart the oldest task's timer. With several workers, a peer may remove the
front rows; recheck the surviving front after waiting. Otherwise a stale deadline can flush younger
rows prematurely. The condition variable releases the mutex while waiting.

The worker moves up to Bmax tasks into a local vector and releases the lock before packing/model
execution. Queue capacity counts waiting requests, not batches. FIFO governs selection, not response
completion order. Two workers can run separate batches concurrently. Close rejects new submissions,
wakes formation waiters and drains accepted tasks without waiting out their formation budgets.

Inspect the `while` condition around `wait_until`, then the `queue_.pop_front` loop. Explain the
empty-queue case when two workers waited for the same front. Notifications signal possible state
change; the protected queue remains authoritative. No polling loop or lock-free queue is needed.

## Packing, running and splitting

Inputs have identical model, dtype, layout and per-example shape. That is their compatibility rule.
The HTTP runner reserves a contiguous float vector, appends each image in FIFO order, and calls
`Model::run_batch` once. NCHW means row 0's C/H/W floats precede row 1's. ORT borrows that packed
storage only through synchronous Run. The output must have exactly `[N,1000]` finite logits.

The wrapper copies ORT output while it is alive. The runner copies each row into an owned vector;
the worker moves row i into task i's promise. No handler points into the packed buffer. Input/output
buffers are released by normal C++ object destruction after their owners finish. Buffer reuse is
future lifecycle work, not part of this phase.

This exported ResNet is in evaluation mode: combining rows is expected to preserve independent
predictions within floating-point tolerance. A model with training-time batch statistics or other
cross-example interactions would require different reasoning. Shape compatibility alone does not
prove semantic equivalence for arbitrary models. We verify every logit for batches 2/4/8 against
the existing independent PyTorch fixtures, plus HTTP result association with mixed inputs.

Alternative: run each image separately in a loop. That is concurrency, not one real batched model
call. Alternative: require clients to submit batches. That changes the public contract and shifts
latency/packing responsibility to clients. We keep the one-image API and batch internally.

## Time and memory trade-offs

`--max-batch-size` bounds N, not a guarantee that N requests will arrive. `--batch-delay-ms` limits
intentional formation waiting relative to enqueue, not the whole request lifetime. If all workers
are busy, queue wait may already exceed that delay. Once a worker becomes available, an expired
budget is not restarted. OS scheduling can also overshoot a timer; this is not a real-time bound.

The response preserves `batch_size:1` for the request and adds `execution_batch_size` and
`batch_index`. `application_queue_wait` includes time waiting for capacity and formation.
`engine` is the shared batch runner duration, including packing and output splitting. Every row
experiences that whole call; dividing by N would misrepresent a client's latency. Shared execution
windows identify batch calls in the raw study; deduplicate them before counting actual model calls.

Four input images occupy about 2.3 MiB in one packed float buffer, in addition to individually owned
inputs, transport bodies and much larger runtime activations. A larger N can increase peak RSS and
cache/bandwidth pressure. A maximum queue length therefore does not guarantee bounded process RSS.
Docker's memory cap can terminate the process. Multiple workers multiply concurrent activation sets.

Batching can amortize call/setup costs and improve kernel efficiency, but CPU convolutions may not
benefit at every N. Sparse traffic pays formation delay with little batching benefit. More clients
can fill batches while worsening queueing. Never announce a speedup before inspecting all trials.

## Failure and verification

A runner exception fails each promise in that batch; the worker continues with later batches.
Output-count mismatch is checked before publishing any row. There is no per-request retry,
deadline or client-disconnect cancellation. A hung model call still blocks one execution worker
and can prevent executor close from completing. Process-level graceful drain belongs to later phases.

Unit tests use gated runners to accumulate full batches deterministically, inspect associated rows
and common windows, flush partial work, and verify failure fan-out/continued service. Real tests
compare all logits for dynamic N, then send sparse and concurrent mixed HTTP fixtures. Existing
batch-one concurrency tests explicitly select Bmax=1 so duplicate windows within a batch cannot
be mistaken for evidence of separate concurrent model calls. ASan/UBSan supplement correctness;
they do not establish race freedom, and the earlier local TSan runtime limitation remains.

The benchmark keeps W1/H8/Q8 fixed and compares batch-one with several maximum sizes/delays at
the same client concurrency. Three rotated trials retain all request timings, failures, actual
batch histograms, CPU and memory samples. Concurrent warmups exercise batching before timing.
The client shares the two-vCPU container quota. Small loopback p99 estimates are descriptive.
See [results](../../benchmarks/results/phase-3-summary.md) and [verification](../verification/phase-3.md).

## Trace and questions

Trace: A arrives, then B; one worker selects both. Their vectors move into local owned inputs,
the runner packs A then B, ORT returns rows 0/1, and the matching promises publish separate logits.
If C arrives while that batch runs, its enqueue-based budget continues ticking in the queue. If
the budget is already expired at the next dequeue, C runs in a partial batch immediately.

1. How does dynamic batching differ from running two requests on two threads?
2. Why can compatible shapes still be insufficient to batch an arbitrary model?
3. Who owns the packed input and output after Run returns?
4. Why is the delay anchored to oldest enqueue rather than the most recent arrival?
5. What happens if another worker consumes that oldest request while this worker waits?
6. Why can a request wait much longer than batch_delay_ms?
7. Why is full batch execution time reported to every request instead of time divided by N?
8. Why might Bmax=8 produce actual batches of seven or fewer?
9. What happens to every caller if a shared model call fails?
10. What evidence would convince you to use batching for a latency-sensitive CPU service?

Scenarios: (a) throughput rises but p95 doubles. Which traffic pattern and latency budget could make
that acceptable, and what else must be measured? (b) a single client has worse latency with Bmax=4.
Explain why, and which configuration preserves the comparison without changing the model.

Exercise: compare Bmax=1 with Bmax=4 under one client, then eight, using a new result filename.
Predict actual fill and queue wait before running. Read every trial, including regressions.
Debugging exercise: incorrectly use the first output row for every promise in a disposable branch.
Predict which mixed-fixture association test catches the error. Do not modify the baseline fixtures.

Checklist: draw queue and tensor layouts; trace row ownership; distinguish max/actual batch size;
explain the formation timer, memory cost and exception fan-out; read throughput alongside latency;
state the workload/hardware limits. Teach back: **why can a 2 ms batching delay produce a request
latency of hundreds of milliseconds without violating its intended formation rule?** Stop before Phase 4.
