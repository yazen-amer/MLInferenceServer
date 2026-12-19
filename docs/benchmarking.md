# Initial baseline protocol

Phase 3 uses `benchmarks/batching.py`, holding W1/H8/Q8 fixed across seven Bmax/delay/client
configurations, three rotated trials each. Sixteen concurrent warmups exercise batch shapes before
80 measured requests per case. Record actual unique model-call histograms rather than assuming
maximum batch size was achieved. The shared-client two-vCPU/1500-MiB quota and small p99 samples
limit interpretation. See [all observations](../benchmarks/results/phase-3-summary.md).

```powershell
$phaseRevision = git rev-parse HEAD
docker compose --profile tools run --rm -e "GIT_REVISION=$phaseRevision" -v "${PWD}/benchmarks/results:/results" test python3 benchmarks/batching.py --output /results/new-batching-study.json
```

Finish builds/tests first and run benchmarks separately from scheduler work. Existing filenames
are rejected. The report renderer `summarize_batching.py` uses optional Matplotlib; it is not a
runtime dependency. B1 keeps the same new packing/splitting path as larger batches, isolating
batch formation/grouping within one implementation. Historical baseline scripts remain separate.

Phase 2 adds `benchmarks/concurrency.py`: three rotated trials of five same-binary
serial/queued worker/client configurations, 16 warmups and 80 requests per case.
See [all Phase 2 trials](../benchmarks/results/phase-2-summary.md) and
[scope/verification](verification/phase-2.md). The protocol below remains the historical
serial baseline; `baseline.py` explicitly selects serial mode to keep it reproducible.

Phase 1 establishes a repeatable starting point, not a performance improvement.
No model reload per request, sleep simulation, Debug build, or deliberately disabled
runtime optimization is used to create a weak comparator.

Run `benchmarks/baseline.py` in the test container after builds/tests finish.
Defaults: five trials, 500 observations each, 20 additional warmups, four fixture
inputs rotated by trial. Each C++ process also does three startup warmups. Direct
and HTTP trial order alternates. One client, one HTTP handler, B=1, one ORT intra-op
thread. Process restarts separate trials. No concurrent workload is introduced.

Direct calls time `Model::run` on an already-decoded float vector: tensor wrapping,
runtime execution, output allocation and copying. Model construction, warmup,
file loading, stdout JSON generation, and process startup are outside the samples.
Calls/s from the sum of these intervals is not end-to-end service throughput.

HTTP uses persistent HTTP/1.1 over loopback within the same Linux container. Client
latency starts before request submission and ends after reading the complete body,
before client JSON decoding. Trial throughput includes client decoding and loop
overhead. It excludes model startup/warmup. The benchmark validates returned top-one
class IDs, retains failures, and does not retry a failed observation. A reconnect
for the following observation is allowed and visible in retained errors.

The client and server share the container quota; no separate-load-generator-machine
claim is made. Server CPU is measured from `/proc/PID/stat` over the HTTP interval;
100% means one core-equivalent CPU-second per wall second, not the entire laptop.
Client CPU is also recorded. Memory uses 50ms RSS samples and observed OS HWM; a
short-lived peak can escape sampling. Direct-process memory includes startup and
warmup, while its timing samples do not. Do not equate these boundaries.

Raw JSON contains per-request client and server times, all direct-call samples,
failures, model/fixture SHA256s, export environment, compiler/runtime information,
cgroup CPU/memory limits, and the git revision supplied by `GIT_REVISION`. Record
host hardware, Docker image identities, and commands beside the raw artifact.
Percentiles use linear interpolation. Each trial has only a few p99-tail samples;
these are descriptive initial numbers, not an SLO or statistically stable tail
estimate. Show every trial instead of selecting the fastest run.

Queue waiting, overload goodput, concurrency scaling, and batching efficiency are
not Phase 1 claims. No application queue exists; server fields cannot see time
spent before handler entry. Later open-loop tests must record scheduled and actual
send time so a saturated client cannot silently reduce offered load. Later tuning
must retain both this original baseline and a tuned batch-one comparator.
