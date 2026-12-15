# Project state

Phase 1 approved December 14, 2026 (America/New_York). Implementation in progress.
Do not begin Phase 2 without explicit user approval.

This project is independent of MLTaskScheduler. Do not change that repository, its
services, or its roadmap. New Compose project: mlinference; host port 127.0.0.1:8081.

The user is reviewing and learning, not manually implementing the whole system.
Daily study time is flexible: roughly one to two hours per project when convenient.
Use understanding and teach-back checks, not elapsed reading time, to decide readiness.

Carry forward the scheduler's methodology: meaningful incremental phases; actual
verification and raw evidence; honest limitations; readable code; logical commits;
architecture decisions; per-phase lessons and separate answers; stop at each gate.
Do not invent performance gains, commit dates, or implementation claims.

Approved architecture: C++20, ONNX Runtime CPU, cpp-httplib, nlohmann/json,
CMake/Ninja, GoogleTest, Python preparation and benchmarks, Linux Docker builds.
Phase 1 is serial batch-one inference with one model loaded and warmed once.
No inference execution pool, application queue, batching, reload, or advanced
deadline/shutdown protocol until their respective phases.

See docs/roadmap.md and docs/decisions.md. No measurements recorded yet.
