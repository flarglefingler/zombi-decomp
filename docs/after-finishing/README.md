# Ports, enhancements and design notes

What is ours rather than the original's: the ports, the enhancements, their designs, and the tools that keep the code consistent. The specifications of the original game are in the [docs index](../README.md).

- A change of behaviour is a deliberate difference: it is logged in [deviations.md](../deviations.md) and sits behind an option.
- A claim about the original still needs evidence: [V] with an address or a data file, [I] otherwise.
- Modified game files are never shipped.

## Built

| Doc | What |
|---|---|
| [vulkan-backend.md](vulkan-backend.md) | The Vulkan renderer: its design, the choices behind it and how it is checked against Metal |
| [windows-linux-port.md](windows-linux-port.md) | The Windows and Linux platform layer, the cross builds and the tester's checklist |
| [shader-rewrite.md](shader-rewrite.md) | The shaders in HLSL and the toolchain that builds them for Metal and Vulkan |
| [render-thread.md](render-thread.md) | The original's render thread, traced, and ours built on it |
| [widescreen.md](widescreen.md) | The Aspect setting: the original's 16:9 letterbox, or a picture that fills the window |
| [dev-console.md](dev-console.md) | The developer console (`ZD_CONSOLE`) |
| [data-optimiser.md](data-optimiser.md) | `zd_pack`: a smaller copy of the game's data, proved byte for byte |
| [wave8-logging-parity.md](wave8-logging-parity.md) | Fatal errors, asserts, log lines and launch options, as the original has them |
| [coop.md](coop.md) | The co-op campaign: the design and how it was built. The [player guide](coop/README.md) covers installing, hosting and joining |
| [performance.md](performance.md) | The performance work; the measurements are in [performance_report.md](../performance_report.md) |

## Planned

| Doc | What |
|---|---|
| [enhancements.md](enhancements.md) | The backlog of optional improvements |
| [modding-suite.md](modding-suite.md) | Mod support: mounting new content over the game's data, and an editor |

## Reference and tools

| Doc | What |
|---|---|
| [marker-sweep.md](marker-sweep.md) | What is still inferred, untraced or missing that a player could notice |
| [lyn-log-codes.md](lyn-log-codes.md) | The original's coded log lines, and the register of ours |
| [ps4-names.md](ps4-names.md) | The names found in the PS4 build, with [ps4-names.csv](ps4-names.csv) |
| [facelift-tools.md](facelift-tools.md) | The rename, move, merge and fingerprint tools (`tools/cleanup_*.py`) |
| [output-contract.md](output-contract.md) | Generated: which printed lines the check scripts read |

Older docs and comments mention numbered waves and a cleanup or structure plan. Those were the working notes of the November 2026 reorganisation; they are finished and live only in the git history.
