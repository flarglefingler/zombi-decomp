# Triggers: Triggers and their executors

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); triggers and their executors.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: scripts (37 files)
Holds: 10 files (`ActivatorEvent`, `Sequencer_LD`, `Trigger`, `TriggerExec`, `TriggerExecDisplay`, `TriggerExecObjects`, `TriggerExecPlayer`, `TriggerTest`, `TriggerTestGamePad`, `TriggerTestObjects`). Merged in wave 4.6 (`Trigger` is the trigger and the script methods' helpers; `TriggerExec*` the generic execs by family: `TriggerExec` (inventory, missions, rebirth, score), `TriggerExecDisplay`, `TriggerExecPlayer`, `TriggerExecObjects`; `TriggerTest*` the generic tests: `TriggerTest`, `TriggerTestObjects`, `TriggerTestGamePad`); none is built with `-ffp-contract=off`.
Docs: [docs/gameplay/inventory.md](../../../../docs/gameplay/inventory.md), [docs/gameplay/score.md](../../../../docs/gameplay/score.md), [docs/gameplay/weather.md](../../../../docs/gameplay/weather.md)
Not here: scripts proper are `LyN/Script`; this folder holds triggers, not scripts.
