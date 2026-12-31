# Phase 4: who owns the model while it changes?

Read [the lifecycle contract](../lifecycle.md), `lifecycle.hpp/.cpp`, the handler in
`http_server.cpp` and `model.cpp`. Try the questions before
[the answers](phase-4-answers.md). Use a session for ownership and another for
the measurements/debugging exercise, at a pace that lets you explain the code.

## First principles

A pointer can be valid when a request begins and invalid when a queued task later
uses it. Adding a mutex around pointer assignment alone does not protect the
longer operation. You need either an ownership reference spanning that operation
or a rule that replacement waits until no operation can use the old pointer.
This phase chooses the second rule: close admission, drain accepted handlers,
construct and warm a candidate, then swap.

RAII ties cleanup to C++ scope exit. A move-only lease increments active admission
once; moving transfers responsibility; destruction decrements once even if a
future throws. The gate object outlives handlers and executor threads. A lock
protects the counters, but a condition-variable wait releases it so completions
can decrement the count. The predicate is rechecked after wakeup.

## Follow one request through a reload

1. Decode owns a float vector; acquire checks ready and captures generation 1.
2. The executor owns the queued input and promise. The handler waits with its lease.
3. Admin reload changes ready to draining. Later inference is rejected with 503.
4. Worker packs input into its private workspace. ORT reads it synchronously;
   copied output rows resolve the promises. The handler builds a generation-1 body.
5. The last lease exits. Reload can now use the model exclusively, without a
   concurrent batch. Candidate construction and warmup happen before the swap.
6. Success destroys the old session, advances generation and reopens admission.
   A bad model throws before swap; the old model and generation remain usable.

Transmission can finish after the lease exits because the body owns its data.
Generation says which session produced a result, not that all network responses
arrive in generation order. It is process-local, not a durable deployment version.

## Exceptions and memory

`unique_ptr` destroys a partially completed candidate on failure. The pointer
swap is the commit point. An implementation that first deletes the old model and
then loads the new one cannot offer the same rollback. Keeping both models costs
peak memory; if the OS kills the process, exception safety cannot save it.

Reusable vectors keep capacity across batches. `clear()` changes size, not usually
capacity. `reserve()` grows only when the next batch exceeds capacity. Each thread
has independent storage, so no packing mutex is needed. Output rows remain owned
per request: exposing a span into a retained vector would let the next batch
overwrite a result still being serialized. ORT output itself is still allocated
by the runtime and copied; we have not introduced I/O binding or zero-copy output.

At batch one, packed input is 602112 bytes and logits are 4000 bytes. At batch
four those logical sizes are 2408448 and 16000 bytes. Actual capacity may exceed
size. Multiply by workers only when calculating a bound for all workspaces;
metadata's maxima are not a process RSS total. Allocator/native-arena retention
means a stable/released C++ object need not immediately reduce RSS.

## Alternatives and boundaries

Shared ownership of immutable model generations could keep accepting work while
loading. It adds generation-aware queue/batch compatibility and can retain old
sessions indefinitely under slow requests. Quiescent reload trades availability
for a small ownership proof. A process replacement with readiness routing is also
reasonable, at the cost of running another process and coordinating traffic.

Admin control needs a trusted boundary because changing model weights changes
behavior. The local bearer secret enables controls, not public-service identity.
Native load is not cancellable here. Drain timeout closes admission but does not
stop an ORT call or impose an end-to-end request deadline.

## What the measurements actually showed

The initial controlled GitHub-runner study used W1/H8/Q8, a two-vCPU container,
three rotated 80-request trials per case and the same binary with reuse off/on.
All 960 timed requests returned correct fixture associations. After warmup,
fresh vectors grew 160 times for 80 B1 calls or 40 times for 20 B4 calls; retained
vectors did not grow again. Median RPS was 51.32 fresh versus 50.80 reused at B1,
and 53.74 versus 54.15 at B4. Those small mixed differences are not a convincing
throughput gain. This is evidence for eliminating repeated vector growth, not
for eliminating all allocations. Earlier local-host timings are a different setup.

The initial three-reload probe rose from 154.05 to 293.83 MiB post-request RSS,
with a 374.71 MiB sampled peak. That result prompted a longer retention experiment.
Read the final [verification record](../verification/phase-4.md) before claiming a
stable reload-memory bound. RAII guarantees the old session object is destroyed;
it cannot guarantee that a native runtime/allocator immediately returns pages to
the OS. Repeated model replacement needs memory observations and an operational
replacement strategy, not just a pointer-lifetime argument.

The extended study completed 32 reloads and reached generation 33. A few points
show why three reloads were not enough to characterize memory:

| Generation | Post-request RSS MiB |
| --- | ---: |
| 1 | 154.18 |
| 18 | 1100.72 |
| 25 | 722.95 |
| 33 | 1082.71 |

Peak sampled RSS was 1109.73 MiB. All 32 reloads succeeded, but memory was large
and non-monotonic. Do not call this a low or indefinite memory bound. Under a
strict deployment budget, compare process replacement with readiness routing;
it gives the OS a process-lifetime boundary for reclamation. This server's
in-process reload remains a controlled development feature. Native allocator
profiling, not guessing from a destructor or one RSS point, is the next useful
investigation.

## Interview questions

1. Why does locking only `model.swap` fail to protect queued work?
2. What exactly does a lease span? Why is response transmission outside it safe?
3. Explain how a condition-variable wait avoids blocking the completions it needs.
4. Where is the replacement commit point? What can fail before and after it?
5. Why does reload from drained stay drained? What happens on a drain timeout?
6. Explain size versus capacity and why reusable per-worker storage is race-free.
7. Why must output rows own their data? Which allocations remain?
8. Why can peak RSS rise on reload and remain high afterward without proving a leak?
9. What do generation, readiness and liveness each establish? What don't they establish?
10. How would you support simultaneous old/new generations safely? Name a batching constraint.

## Scenarios

A. Request A is queued, reload begins, and A's client disconnects. Does that imply
its lease/inference immediately ends? Explain why completion still determines
safe replacement, and what a future cancellation design would need to handle.

B. Drain times out while inference is slow. An operator immediately calls resume,
then reload. Walk through possible state/count changes. Explain why no pointer
swap occurs until a successful quiescence check.

## Debugging exercise and teach-back

A deployment's ready check is 503 after a failed control request, but health is
200 and RSS is high. Start with `/v1/model` state, active leases and generation;
distinguish drain timeout from failed candidate construction and ordinary pool
saturation. Check logs without printing secrets, restore a known-good on-disk
artifact and choose resume/retry deliberately. Why is restarting blindly risky?

Then explain the complete pointer lifetime on paper and reproduce the fixed-shape
workspace counter experiment. Use [verification](../verification/phase-4.md) for
actual results. A lower growth count is the expected mechanism; a throughput gain
must be measured rather than inferred. Teach back the difference in your own words.
