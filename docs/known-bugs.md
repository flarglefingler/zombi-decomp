# Known bugs in the original game

Bugs we've noticed while reimplementing. They are **not fixed** during phase 1. See [fidelity.md](fidelity.md).

Once we get to fixing them, each fix moves to [deviations.md](deviations.md).

| # | What happens | Where (file / function / address) | Severity | Notes |
|---|---|---|---|---|
| 1 | Normal maps have no effect on deferred (opaque and alpha-tested) materials: `GM_ps_Main` multiplies the normal-mapped normal by `0.00001` before adding the vertex normal, so the G-buffer effectively gets the vertex normal. The forward path does use them. May be a deliberate switch-off (e.g. for performance) rather than a bug. | `Shaders/rabbids/basic.fx`, `GM_ps_Main` | Visual, minor | The engine does the same (uses the vertex normal). |
