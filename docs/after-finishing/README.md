# After the faithful game is finished

These are plans for work that begins only after the roadmap's milestone, "the faithful game is complete", and then its Phase 3 ([../roadmap.md](../roadmap.md)). Nothing here specifies the original game. They are our own designs, written down so that any agent, Claude or Codex, can pick them up without the conversation they came from.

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
| [modding-suite.md](modding-suite.md) | Mounting mod content, a browser for the archives, editors, new content in standard formats | main (Phase 3's patch layer and mod support) |
| [cleanup.md](cleanup.md) | One pass over the code's readability and organisation: formatting, crowded folders split, dense code made readable | main |
| [for-people.md](for-people.md) | Making the project usable by people, not only agents: a start page, a glossary, a tour of the engine, plain explanations over the evidence, how-to guides | main |
| [performance.md](performance.md) | Performance and memory work, held back until the port is in a good state | main |

The rest of Phase 3 is listed in [../roadmap.md](../roadmap.md): the `pc`, `wiiu` and `enhanced` profiles, the settings page, achievements, more platforms, and a phone or companion app for the GamePad screens. Each gets its own file here once someone plans it.
