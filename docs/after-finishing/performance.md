# Performance and memory

[README.md](README.md) has this folder's rules.

Performance and memory optimisation waits until the faithful-game milestone. Correctness fixes that also improve performance are fine.

When that work starts:

- Measure a real play session before changing code. `ZD_CPU_PROFILE=1` reports CPU phases; `ZD_PROFILE=1` reports GPU passes ([../engine.md](../engine.md#profiling-and-loading)). Record device, load and thermal conditions so a slow run can be reproduced.
- Preserve faithful output. An optimisation must leave regression output identical ([../conventions.md](../conventions.md)); a deliberate visual or behavioural difference belongs behind the `enhanced` profile.
- The current `ZOMBI.app` already declares `public.app-category.games`, allowing macOS Game Mode. Further platform work belongs to the roadmap.
