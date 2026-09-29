# Known bugs in the original game

Bugs we've noticed while reimplementing. They are **not fixed** during phase 1. See [fidelity.md](fidelity.md).

Once we get to fixing them, each fix moves to [deviations.md](deviations.md).

| # | What happens | Where (file / function / address) | Severity | Notes |
|---|---|---|---|---|
| 1 | Normal maps have no effect on deferred (opaque and alpha-tested) materials: `GM_ps_Main` multiplies the normal-mapped normal by `0.00001` before adding the vertex normal, so the G-buffer effectively gets the vertex normal. The forward path does use them. The Wii U version uses normal maps, so this is the PC port's change (also in the PC shader cache). | `Shaders/rabbids/basic.fx`, `GM_ps_Main` | Visual | Fixed by default: deviations.md #2. |
| 2 | The colour remap table is read at `(c + 0.5/16) · 15/16` instead of `c · 15/16 + 0.5/16`, so the lookup is shifted by up to ~0.03 of a step. The shader's own comment admits it ("maybe we can do better"). | `Shaders/postprocess/postprocess_main.fx`, `ENABLE_COLOREMAP` | Visual, negligible | The engine does the same. |
| 3 | The film grain's vertical UV scale mixes the screen width into the height term: `(w·1.2 − h·1.1)·rand + h·1.1` (the horizontal one uses the width twice). | `0x51FFE0` | Visual, negligible | The engine does the same. |
| 4 | A lens flare's visibility settles below its intensity. Each frame the renderer eases the stored visibility toward the occlusion result, then multiplies the stored value by the flare's intensity (`v = ((target − v) · smoothing + v) · intensity`), so the intensity compounds. A flare at intensity 0.8 with smoothing 0.25 shows at 0.8 on its first frame, then settles at 0.5. The easing is also per frame, so it runs faster at higher frame rates. | `0xC13C60` (`+0x84`, `+0x3C`, `+0x4C`) | Visual, minor | The engine does the same. |
