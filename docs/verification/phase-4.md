# Phase 4 verification

Approved December 30, 2026. Serving source milestone `9625acf`; measurement workflow
`e7eab24`; extended-retention harness `b1f6144`. The user's README revision `e6043c8`
was integrated before changes and its simpler explanation was preserved.

## Correctness

Local Linux Release verification passed **35 individual cases in seven CTest
groups in 28.72 seconds**: 8 core, 10 executor, 5 HTTP integration, 2 concurrency,
2 batching, 5 lifecycle unit and 3 lifecycle integration methods.
[Verbose output](phase-4-release.txt).

The new deterministic gate tests cover move-only release, timeout staying closed,
waiting for accepted work, serialized controls, failure rollback and preserving
an explicit drain across reload. Real CPU/HTTP checks cover disabled controls,
bad credentials, health/readiness separation, rejection while drained, resume,
corrupt replacement followed by valid inference on the old session, successful
reload and generation tags under concurrent requests. A run may reject every
racing request, which is valid; the gate tests independently exercise accepted
work that must finish before replacement.

The fixed-shape experiment served 12 sequential mixed fixtures through one worker:
fresh vectors grew capacity 24 times; retained vectors grew twice, both on the
first batch. Input/output capacity maxima were 602112 and 4000 bytes. These are
two vectors' growth events, not process allocator counts or total memory.

[CI at 9625acf](https://github.com/yazen-amer/MLInferenceServer/actions/runs/52888349521)
passed Release (6.10 seconds), ASan/UBSan (9.03 seconds) and the minimal non-root
runtime via its published port. [Exact stages/revision](phase-4-ci.json),
[full CI output](phase-4-ci-log.txt). The follow-up workflow revision also
[passed CI](https://github.com/yazen-amer/MLInferenceServer/actions/runs/52888758385),
recorded in [phase-4-final-ci.json](phase-4-final-ci.json).
Prebuilt ONNX Runtime is uninstrumented; the earlier TSan mapping limitation is
unresolved. These checks are not a race-freedom or native leak proof.

Local Docker initially interrupted build/export and produced an unusable image
with a zero-length runtime library. That image was discarded as verification.
A clean rebuild produced the passing local suite above. A later extended local
reload attempt was interrupted by Docker engine EOF; it supplies no valid final
memory result. [Interrupted local check](phase-4-local-interrupted.txt) and
[extended-attempt log](phase-4-local-extended-interrupted.txt). The reproducible
GitHub study uses a separate runner and records that environment explicitly.

## Controlled workspace study

[Manual study run](https://github.com/yazen-amer/MLInferenceServer/actions/runs/52888758237)
completed after builds stopped on an Ubuntu GitHub runner. It used one inference
worker, H8/Q8, two-vCPU/1500-MiB container quota shared with the client, 16 warmups,
three rotated trials for each reuse/B1 or B4 configuration and 80 timed requests
per case. All **960/960** timed requests passed top-five fixture association checks.
[Raw requests/RSS/counters](../../benchmarks/results/phase-4.json),
[every trial and CPU/latency/memory table](../../benchmarks/results/phase-4-summary.md),
[exact workflow](phase-4-study-ci.json).

After warmup, fresh vectors grew 160 times for 80 B1 calls, or 40 times for 20
full B4 calls. Reused vectors had zero additional capacity growth. Median RPS:
B1 fresh 51.32 versus reused 50.80; B4 fresh 53.74 versus reused 54.15. The small
mixed differences do not establish a throughput win. RSS maxima were similar
between paired configurations. This supports a narrower storage-reuse mechanism,
not zero allocations, lower total RSS, better model kernels or a production SLO.
Do not compare these runner timings directly with Phase 1-3 local-host numbers.
The initial harness records kernel/platform and cgroup quotas, but not the runner's
physical CPU model; that is an additional reproducibility limitation. Timing
comparisons are scoped to paired settings within this run, not a hardware ranking.

The initial reload observation rose from 154.05 MiB post-request RSS at generation
1 to 293.83 MiB at generation 4, with a sampled peak of 374.71 MiB. Destruction of
the old session does not imply immediate OS memory return. This short sequence
is insufficient to establish a stable bound; an extended repeated-reload study
is recorded separately. Similar RSS-retention behavior has been
[reported upstream](https://github.com/microsoft/onnxruntime/issues/26831);
that report is context, not a diagnosis of this exact runtime/build.

## Extended reload observation

[The extended study](https://github.com/yazen-amer/MLInferenceServer/actions/runs/52890481916)
at `b1f6144` completed another 12-case matrix (960/960 correct timed requests), then
**32 successful same-file reloads**, reaching generation 33. Each generation served
eight successful requests with the expected generation tag (264 additional calls;
this probe checks status/generation, not an independent full-logit comparison).
[Raw samples](../../benchmarks/results/phase-4-52890481916.json),
[every trial and generation](../../benchmarks/results/phase-4-extended-summary.md),
[per-generation checkpoints](../../benchmarks/results/phase-4-52890481916.reload-progress.json),
[workflow stages](phase-4-extended-study-ci.json).

Post-request RSS was 154.18 MiB initially, 1100.72 MiB at generation 18, fell to
722.95 MiB at generation 25, and ended at 1082.71 MiB. Peak sampled RSS was
**1109.73 MiB**. This is substantial, non-monotonic retention/working-set behavior;
it does not demonstrate a small stable bound, indefinite reload safety or a leak
diagnosis. It fit the 1500-MiB study container for these 32 reloads. Future native
allocator profiling and process-rollout comparisons belong before any production
claim. Operationally prefer process replacement with readiness routing for repeated
deployments under a strict memory budget; the current in-process control is a
learning/development feature, not a promise of predictable long-lived RSS.

One preceding study run was cancelled during slow package downloads before any
timed requests began. [Cancelled stages](phase-4-cancelled-study-ci.json). It is
not counted as a performance or reload trial. The extended harness itself
[passed full CI](https://github.com/yazen-amer/MLInferenceServer/actions/runs/52889642682),
recorded in [phase-4-extended-harness-ci.json](phase-4-extended-harness-ci.json).

## Behavior boundaries

See [lifecycle.md](../lifecycle.md) for the admission-state table, exception-safety
commit point, file publication procedure, credential boundary and ownership proof.
Candidate and current sessions coexist temporarily. Load/warmup is synchronous
and has no hard timeout. Drain timeout closes admission but doesn't cancel work.
SIGTERM still aborts requests; queue deadlines/running timeout semantics/graceful
signal shutdown are Phase 5. There is no GPU, model upload, public TLS endpoint,
multi-generation queue or production availability claim.

[Phase 4 lesson](../lessons/phase-4.md) and
[separate answers](../lessons/phase-4-answers.md) explain those tradeoffs.
