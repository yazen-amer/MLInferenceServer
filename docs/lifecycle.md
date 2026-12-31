# Model lifecycle and workspace ownership

Phase 4, December 30, 2026. The server still hosts one configured ResNet-18 graph.
Reload replaces that graph at the same path; there is no upload endpoint, model
registry, live multi-version routing or arbitrary path accepted from HTTP.

## State and admission

| State | New inference | `/readyz` | Meaning |
| --- | --- | --- | --- |
| ready | Accept, subject to the bounded queue | 200 | Loaded and warmed |
| draining | Reject 503, Retry-After 1 | 503 | Existing leases are finishing |
| drained | Reject 503 | 503 | No accepted handlers remain |
| loading | Reject 503 | 503 | Constructing/validating/warming replacement |

`/healthz` stays 200 while HTTP can respond. Readiness/control handlers share the
finite HTTP pool with inference, so handler saturation can delay them. Readiness
is not an independent management plane or a promise of immediate response.

After validation, an inference handler acquires a move-only RAII lease. It owns
that lease while queuing, waiting for its future, processing and constructing the
response body. Exception unwinding releases it too. A lease records a process-local
model generation (initially 1), returned in successful responses. Release happens
before socket transmission completes; a slow client does not pin the model.

The gate mutex protects state, count and generation. A second mutex serializes
drain/resume/reload via try-lock; competing controls return 409 rather than queueing
unbounded control work. Drain closes admission, then waits for zero active leases.
It does not hold the gate mutex while waiting: the condition variable allows
handlers to finish. The model is only replaced while no lease exists. Queued tasks
are covered because their handlers wait on futures before releasing their leases.

`--drain-timeout-ms` defaults to 5000, range 0..30000. A drain/reload wait timeout
returns 503 and keeps admission closed. Outstanding work keeps running; the final
release changes draining to drained. Resume can deliberately reopen the unchanged
model even before all old work finishes. The timeout bounds the wait for quiescence,
not a native model load or inference call. No running cancellation is added here.

## Strong replacement behavior

Reload closes admission and drains. A local `unique_ptr<Model>` candidate loads the
configured file, checks input/output names, dynamic shapes and float types, then
runs three batch-one warmups and, for queued B>1, three configured-maximum warmups.
Only after success does it swap with the current pointer. The old session is
destroyed before admission reopens. Success increments generation; failures keep
the old pointer and generation. If reload started ready it returns to ready; if
already drained it stays drained. A drain timeout never starts candidate loading.

Native load/warmup is synchronous and has no hard timeout. During replacement both
old and candidate sessions coexist, so peak memory can rise considerably. Failure
preserves availability of the old resource only if the host still has enough memory;
an OOM kill cannot be rolled back. Contract checking does not authenticate weights
or establish classification quality. Admin input must come from a trusted operator.

Publish model files using a sibling temporary file and atomic rename on the same
filesystem. **Do not truncate/overwrite the live file in place.** Native runtimes
may retain mappings. Validate provenance/permissions separately. The ordinary
Compose mount is read-only inside the server; the host operator controls publication.
Restore a known-good on-disk artifact after a failed reload before restarting.

## Controls and local operation

Admin endpoints are disabled (404) unless `MLSERVE_ADMIN_TOKEN` is a 32..128-byte
environment secret. No CLI flag carries it into process arguments. POST with an
empty body and `Authorization: Bearer <secret>` selects `/admin/drain`,
`/admin/resume` or `/admin/reload`. Wrong/missing token returns 401; nonempty body
returns 400. Tokens are excluded from metadata and errors. OpenSSL `CRYPTO_memcmp`
handles equal-length comparison; no custom cryptographic comparison is implemented.
The new libcrypto dependency does not turn on cpp-httplib TLS.

```powershell
# Supply an actual secret through your local environment/secret manager first.
docker compose up --build -d server
$headers = @{Authorization = "Bearer $env:MLSERVE_ADMIN_TOKEN"}
Invoke-RestMethod http://127.0.0.1:8081/admin/drain -Method Post -Headers $headers
Invoke-RestMethod http://127.0.0.1:8081/v1/model
Invoke-RestMethod http://127.0.0.1:8081/admin/reload -Method Post -Headers $headers
# Reload while drained deliberately stays drained.
Invoke-RestMethod http://127.0.0.1:8081/admin/resume -Method Post -Headers $headers
```

Inference remains unauthenticated localhost development HTTP. Do not expose these
ports as a public service. A public deployment needs TLS, stronger identity/scopes,
secret rotation, model provenance controls and a separate management boundary.

## Reusable workspace

Each executor thread keeps its own packed-input/logit vectors when
`--reuse-buffers 1` (default). The vectors are cleared/refilled without freeing
capacity. ORT borrows packed input only through synchronous Run. Output is copied
out of ORT-owned tensor storage into the worker's reusable logits, then copied
into per-request owned rows. Futures do not point into a vector that another
batch can overwrite. Thread exit releases these workspaces after executor join.

`--reuse-buffers 0` constructs fresh vectors on every batch for a same-binary
comparison. Serial mode retains the original allocation path. Prior Phase 2/3
harnesses explicitly select reuse=0 to preserve their allocation baseline.

Metadata `workspace_stats` reports batch calls, capacity-growth events and maximum
single-worker input/output capacities in bytes. An event means vector capacity
increased; it is not a count of malloc calls. Peaks are per-worker maxima, not a
sum across threads. ORT arenas, HTTP strings, decoded request inputs, row copies,
promises and serialization still allocate. Reuse is a narrow allocation-lifetime
change, not a zero-copy or zero-allocation server. RSS need not drop when a vector
or session is destroyed because allocators and the OS may retain pages.

The extended study completed 32 reloads, but sampled RSS peaked at 1109.73 MiB
and varied substantially between generations. This is not a low steady-state
memory guarantee. For repeated deployments under strict budgets, prefer process
replacement with readiness routing until native allocator behavior is profiled.
See [the complete observations](verification/phase-4.md).

## What was deliberately deferred

Queued deadlines, running timeout semantics, signal-driven graceful shutdown,
independent admin pool and load cancellation are not part of Phase 4. SIGTERM can
abort work. Live generation sharing would reduce the admission outage but retain
old sessions longer and require each queue item/batch to carry compatible model
identity. Quiescent reload is simpler to reason about for this single-model server.
