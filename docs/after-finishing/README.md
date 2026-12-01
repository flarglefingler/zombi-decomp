# After the faithful game is finished

Plans for work after the [faithful-game milestone](../roadmap.md). These are project designs, not specifications of the original game.

## The rules for this folder

- **Build none of it before the milestone.** Until the `pc` branch and its tag exist, main stays the faithful reimplementation ([../fidelity.md](../fidelity.md)). A plan written here is not permission to start it.
- **Anything here that changes behaviour is a deliberate difference from the original.** The cleanup and the performance work must keep the output identical instead. When a behaviour-changing piece is built:
  - it is logged in [../deviations.md](../deviations.md) as permanent;
  - it sits behind an option, either the `enhanced` profile or its own mode;
  - the faithful behaviour stays the default and regression-tested.
- **Claims about the original still follow the evidence rules:** [V] with an address or a data file, [I] otherwise. Everything else in these files is a plan, and says so.
- **Never ship modified game files.** New content goes through the mount layer ([modding-suite.md](modding-suite.md)).
- **Keep the plans current.** When a decision changes, update the plan and date the change.

## The plans

| Plan | What | Where it would live |
|---|---|---|
| [coop.md](coop.md) | A co-op campaign for friends over a LAN or Tailscale | its own branch off main |
| [modding-suite.md](modding-suite.md) | Mounting mod content, a browser for the archives, editors, new content in standard formats | main |
| [cleanup.md](cleanup.md) | An uplift for the code and the docs with parity untouched: class folders, catch-all files split, test hooks out of the game, readable code that speaks for itself, big docs split by topic | main |
| [cleanup-plan.md](cleanup-plan.md) | The facelift's audit and plan: measurements, ranked problems, name sources, naming conventions, the rename tooling and the waves; the status of each wave is in four files under [cleanup-plan/](cleanup-plan/waves-0-3.md) (split from its section 12 on 2026-11-30) | main, before the `pc-base` freeze |
| [facelift-tools.md](facelift-tools.md) | The facelift's tooling (wave 0): the rename map and its validator, the clangd rename applier, the file mover, the object-code fingerprint, the doc path checker, the output contract; how to use them, what they cannot see, the dry-run results | main |
| [merge-worklist.md](merge-worklist.md), [rewrite-brief.md](rewrite-brief.md), [wave3-notes-ledger.md](wave3-notes-ledger.md), [wave6-platform-layout.md](wave6-platform-layout.md), [untraced-audit.md](untraced-audit.md) | The facelift's working records: the merge waves' work list (generated), the brief of the readability-rewrite agents, the ledger of the port-era notes wave 3c removed from the program's output, the per-OS layout plan of the host (wave 6), and the audit of every "not traced" note after waves 2c and 2d | main |
| [ps4-names.md](ps4-names.md) | What the PS4 build's `eboot.bin` and `.prx` hold (names and structure only): the verdict, the file format, the source tree, the name inventory and the proposal; with [ps4-names.csv](ps4-names.csv) (curated names) and [lyn-log-codes.md](lyn-log-codes.md) (LyN's coded log lines and their scheme) | main |
| [target-structure.md](target-structure.md) | The design step before wave 2: the target tree (`Abi Gear LyN Rabbids Host`), every module's folder, namespace and LyN tag, the gamecode regrouping, the merge rules, the behaviours analysis, the debug-print inventory, the logging layer's tags and codes, the wave plan v2; with [target-structure.csv](target-structure.csv) (every source file: where it goes) | main |
| [output-contract.md](output-contract.md) | Generated: which check scripts read which printed lines of the app (the lines a facelift may not change) | main |
| [enhancements.md](enhancements.md) | The backlog of things left out of the faithful line: lens dirt, vignette and normal maps, scanner closing, `Test_LockPickUnlockLevel`; the pc-base / enhancements branch plan | the `enhancements` branch |
| [data-optimiser.md](data-optimiser.md) | A derived copy of the retail data with each file once, textures cut into mip tiers, FLAC and zstd (21 GiB to 4.4), proved byte for byte; ASTC for a mobile target; the original's own top-mip streaming traced. The tool `zd_pack` is built (phase 2), with the `.bfz` target (retail-format archives the engine reads as they are, 2026-11-18); the pack format's own reader is a later phase | main (tool); the reader on `enhancements` |
| [wave8-logging-parity.md](wave8-logging-parity.md) | The design of wave 8, the last cleanup wave: what the exe really does on a fatal error, an assert and a log line (no `FAT` line, no log file, six start-up message boxes, a Gear assert that traps), what its options and AIFunctionsMapping.txt are, and the steps 8a to 8d (asserts and the fatal box, the log layer, option parity, the shader cache) with risks, baseline costs, agent split and the nine decisions. Steps 8a to 8d are built (2026-11-23 to 2026-11-30) | main |
| [shader-rewrite.md](shader-rewrite.md) | Rewriting the 39 Metal shaders (40 libraries now) in HLSL so that a Windows or Linux port needs no shader rewrite: the inventory and its hard parts, the toolchain routes compared with a spike (six libraries built from HLSL through glslang and SPIRV-Cross, the 260 renders against Metal), the recommended design, the steps and their baseline cost, the questions | main: steps 1 to 6 done 2026-11-25 (every shader is HLSL, built at build time; the overlay's text shader included); step 7, the second backend, is the next plan |
| [marker-sweep.md](marker-sweep.md) | The one list of every "not mirrored / not traced / not implemented / left open" statement that could change what a player sees or hears, 2026-11-24: bucket A (traceable now, ordered by player-visible impact), B (not reachable with the shipped data), C (retail checks, each rated HIGH, MEDIUM or LOW for how sure we are that ours already matches) and D (done or duplicate); a refresh of [../marker-sweep.md](../marker-sweep.md) | docs only |
| [docs-cleanup.md](docs-cleanup.md) | The docs cleanup before the `pc-base` freeze (2026-11-30): the audit with its numbers (sizes, stale status text, contradictions, orphans, cross links), what was closed with what evidence, the splits, and what was left and why | docs only |
| [render-thread.md](render-thread.md) | The exe's render thread traced (the hand-over, the mutex and events, the double-buffered state, the deferral rule, what the thread does besides drawing, the synchronous path, the races) and the host's seam built on it (2026-11-30: `FrameSubmission`, `RenderThread`, the frame split, `ZD_RENDER_THREAD`; the design below it, with an as-built section): the frame split, `FrameSubmission`, the three modes (sync, inline, threaded) and how each is compared, the queued renderer work's order, what a second backend takes from it, steps, risks, retail checks | main (built 2026-11-30, before the `pc-base` freeze; roadmap row "The render thread") |
| [performance.md](performance.md) | Performance and memory work: its status line (2026-11-13) lifted the rule that held it back, phase 1 and P2-A are done ([../performance_report.md](../performance_report.md), the roadmap's performance row) | main |

Other future work includes `pc`, `wiiu` and `enhanced` profiles, their settings, achievements, more platforms, and a phone or companion app for the GamePad screens. These remain plans after the faithful-game milestone.
