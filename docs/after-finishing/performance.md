# Performance and memory

[README.md](README.md) has this folder's rules.

**Status (2026-11-13).** The game is beatable start to finish, so the "no performance work" rule is lifted: the user's live game "maximizes all of my PC so eventually it gets hot and also lags" on a fanless MacBook Air (M4). Optimisation work follows [../performance_report.md](../performance_report.md): phase 1 (the benchmark harness, the measurements, the ranked findings and the phase-2 plan) is done and written there. Phase 2 is the agent tasks listed at the end of that report.

**2026-11-30.** The rest of P2-D (the viewport folded into the ramp's pass, a framebuffer-only drawable), P2-G (`ZD_LTO`, `ZD_O3`) and the measurement with the render thread are done in [../performance_report.md](../performance_report.md) section 16; F8 (tile-memory lighting) is blocked on the passes' order and P2-F (retained FIRe vertices) measured no gain.

The rules do not change:

- Measure before changing code. `tools/perf_bench.py` runs fixed scenes through the live loop offscreen and reports CPU phases, GPU passes, draws, memory and allocations with the machine's conditions; `ZD_CPU_PROFILE=1` and `ZD_PROFILE=1` are the same counters in the live window ([../engine.md](../engine.md#profiling-and-loading)). On a loaded or throttled machine, compare instructions and cycles per frame, not milliseconds.
- Preserve faithful output. An optimisation must leave regression output identical ([../conventions.md](../conventions.md)): `tools/perf_identical.py` compares two builds on the floating-point-heavy cases, byte for byte. No `-ffast-math`.
- A deliberate visual or behavioural difference (render scale, lower shadow or texture quality, frame limiter policies, MetalFX) is an enhancement: an opt-in option, listed in [enhancements.md](enhancements.md), never the default.
- The current `ZOMBI.app` already declares `public.app-category.games`, allowing macOS Game Mode. Further platform work belongs to the roadmap.
