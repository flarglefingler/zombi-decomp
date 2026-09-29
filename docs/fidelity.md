# Fidelity rules

The goal is a game that looks, sounds and plays exactly like ZOMBI. The code underneath gets rewritten, but a player shouldn't be able to tell the difference.

## Phase 1: reimplement, don't fix
Until the reimplementation is in a good spot, we match the original behavior, bugs included. If you notice a bug, add it to [known-bugs.md](known-bugs.md) with what you saw and where, then move on. We don't fix anything during this phase unless it blocks the reimplementation itself.

Bugs that come from the original PC port's platform layer (renderer, input, windowing) aren't carried over. That layer is being replaced, not copied.

## Original behavior is the default
When we're unsure how something works, we read the original code and match it. No guessing, no improving.

## Original look
- Rendering reproduces the original pipeline and its shader math. The shaders are rewritten by hand as clean, editable source, using the originals only as reference.
- We use the original data files, with no new art and no remaster effects.
- Original game files (data, shaders, binaries) are read from the player's own install and never committed to this repo.

## Phase 2: fixing bugs
Once we're in a good spot, fixes are prioritized by severity, worst first. A change counts as a fix only when at least one of these is true:
- It crashes, hangs, corrupts saves, or touches invalid memory.
- The code contradicts its own intent: a wrong variable, a check that can never pass, logic that breaks at a different frame rate, and so on.

"It would be better if..." doesn't count as a bug.

Every fix is logged in [deviations.md](deviations.md) with the evidence. Any fix that changes how the game plays or feels gets a toggle that restores the original behavior.

## Platform support isn't a deviation
Native resolutions, aspect ratios, input devices and windowing are fine, as long as the game logic behaves the same.

## How we check
- **Code:** compare our implementation against the decompiled original.
- **Visuals:** compare side by side with the original game, wherever it renders correctly.
