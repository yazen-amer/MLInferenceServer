# Phase 4: answers

Attempt [the lesson](phase-4.md) first.

1. A queued task may retain no protected ownership after a short pointer lock.
   Swapping/deleting later can race with Run. The lease must span queueing through
   use, or the task must own the specific model generation.
2. Validation precedes admission; the lease covers accepted queueing, inference,
   postprocessing and response-body construction. The body then owns all transmitted
   data, so sending it needs no Model pointer. Exceptions release admission too.
3. `wait_for` atomically releases the gate mutex while sleeping and reacquires it
   before checking active==0. A loop/predicate handles spurious wakes. The separate
   control mutex prevents overlapping state-changing operations.
4. The pointer swap after validation and warmup commits replacement. Candidate
   load/shape/warmup can throw before it and leave the old resource intact. After
   swap, a lost HTTP reply does not undo installation; metadata/generation resolves
   ambiguity. OOM termination is outside the C++ exception guarantee.
5. A prior explicit drain expresses operator intent to remain closed. Reload
   preserves that. A wait timeout leaves admission closed, old work running and
   generation unchanged; final release reaches drained. Resume deliberately reopens.
6. Size is constructed element count; capacity is reserved storage. Clearing does
   not release capacity. Each worker thread's TLS vector is private and its runner
   is synchronous. There is no cross-worker alias to the packing buffers.
7. The next batch rewrites the reusable logits. Per-request copies survive that
   rewrite. Decoded input, ORT output/native arenas, row copies, promises, HTTP body
   and JSON still allocate. Capacity events count vector growth, not malloc calls.
8. Candidate and old sessions coexist while validating/warming. Native allocators
   may retain freed pages for reuse; RSS is physical-residency observation, not
   logical ownership. Repeated observations plus sanitizer coverage help but do
   not prove leak freedom, especially in uninstrumented ORT.
9. Generation tags the process-local installed session used by a result. Readiness
   means current admission is ready; liveness means HTTP can respond. None proves
   weight authenticity, classification quality, spare capacity or failover readiness.
10. Own a shared immutable session per task; include model/generation in batch
    compatibility. Bound retained generations and loading memory. A batch must
    never mix tasks intended for different sessions/compatible tensor contracts.

Scenario A: a disconnected client does not cancel an accepted future automatically.
The handler/worker still completes and releases the lease. Future cancellation needs
one terminal outcome per task and safe running/batch semantics; dropping the HTTP
response alone must not destroy input still borrowed by ORT.

Scenario B: timeout keeps draining; releases can later reach drained. Resume sets
ready and allows the same old model to accept more work. Reload serializes controls,
closes again and waits for all old/new admitted leases. Timeout prevents candidate
construction; success waits for zero before touching the model.

Debugging: 503+health200 can be a deliberate drained state. An unchanged generation
with active>0 suggests waiting/timeout; active0+drained may need operator resume.
A bad candidate restores prior admission state and generation. Inspect response/error
and state instead of inferring from RSS. Restore the model file atomically: a restart
would otherwise load the bad file and lose the working in-memory session. High RSS
alone does not establish either a leak or a successful reload.
