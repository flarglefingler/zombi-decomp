# Fidelity rules

The goal is a game that looks, sounds and plays exactly like ZOMBI. The code underneath gets rewritten, but a player shouldn't be able to tell, except that bugs are gone.

## 1. Original behavior is the default
When we're unsure how something works, we read the original code and match it. We don't guess, and we don't improve on it.

## 2. Original assets, original shaders
Rendering uses the game's own shader source (`Shaders/` in the install), translated for modern graphics APIs, together with the original data files. No new art and no remaster effects.

These files are read from the player's own install. They are never committed to this repo.

## 3. Deviations must be provable bugs
A change counts as a fix only when at least one of these is true:
- It crashes, hangs, corrupts saves, or touches invalid memory.
- The Wii U original behaves differently, which means the PC port introduced the problem.
- The code contradicts its own intent: a wrong variable, a check that can never pass, logic that breaks at a different frame rate, and so on.

"It would be better if..." doesn't count as a bug.

## 4. Every deviation is written down
Each one goes in [deviations.md](deviations.md) with what changed, the evidence, and where in the code. Any fix that changes how the game plays or feels also gets a toggle that restores the original behavior.

## 5. Platform support isn't a deviation
Native resolutions, aspect ratios, input devices and windowing are fine, as long as the game logic behaves the same.

## How we check
- **Code:** compare our version against the decompiled original.
- **Visuals:** compare screenshots side by side with the original, using the PC version where it renders correctly and the Wii U version in Cemu.
- **Behavior:** when the two originals disagree, the Wii U version wins unless there's evidence the PC change was deliberate.
