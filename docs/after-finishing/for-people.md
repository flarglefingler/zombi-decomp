# Making the project usable by people

[README.md](README.md) has this folder's rules. The user raised this on 2026-10-17: the reimplementation works, but someone who isn't an AI agent can't really use the source yet. That includes the user, who is new to reverse engineering. This plan goes with [cleanup.md](cleanup.md): the cleanup makes the code readable, and this plan makes the project understandable.

## 1. Why it's hard for a person today (measured 2026-10-17)

- **The docs are written as evidence, not explanation.** There are about 560,000 words across `docs/`, nearly all spec: addresses, offsets, [V]/[I] marks. That's what makes them trustworthy, but nobody can read them front to back.
- **There's no starting point.** There's no start page, no glossary and no tour of how the pieces fit together.
- **Comments cite more than they explain.** About 20,000 of the code's 32,000 comment lines cite an address. Many say where something comes from, such as "`0x1003FE70`" or "`+0x84` bit 6", without saying in plain words what it does.
- **The game's own names are opaque.** They're kept on purpose, so the code lines up with the binaries:
  - zombies are `Bunny*` (96 gamecode files), a leftover of the Rabbids games the engine served;
  - most systems have abbreviated names: `DRC`, `GPE`, `FIRe`, `SCR`, `WOG`, `k3d`, `SLib`, `MOTION`.

  Nothing in one place explains them.
- **The tools speak in flags,** for example `--play-input 440~.;90~W;5~.;40~LMB`. Their help is scattered across [../engine.md](../engine.md).
- **The workflow docs are written for agents:** `CLAUDE.md`, `AGENTS.md`, the Ghidra MCP server, worktrees and scratch-directory rules.
- **The checks need setup a person doesn't have.** The regression suite compares against baselines in `out/`, which isn't in the repo. A fresh clone has to make its own from a known-good commit first.

## 2. What stays

The evidence stays: the addresses, the [V]/[I] marks, the game's own names. They are why the code can be trusted and checked against the exe and the DLL. Explanations are layered on top. Nothing is stripped out.

## 3. The plan

1. **A start page,** for people. It covers:
   - what the project is and what it isn't;
   - what you need: a Mac and ZOMBI's data from your own copy;
   - how to build, run and play;
   - where to go next.
2. **A glossary** of every LyN and game term the code and docs use. Each entry has one plain sentence and a link to its spec: `Bunny`, `rabbids::`, `WOG`, a level state and its slots, kits, objects and AI modifiers, the AI function table, FIRe, DRC, GPE, SCR, MOTION, `k3d`, SLib, `.bfz` and keys, and so on.
3. **A tour of the engine.** One page, with a diagram, following one frame:
   - the data load and the level state;
   - the world and its objects;
   - the gamecode through the AI function table;
   - physics and animation;
   - rendering and sound.

   Each step links to its folder and spec.
4. **A plain introduction at the top of every spec:** a paragraph on what the system does and how, before the addresses start.
5. **A plain line on every mirrored function,** saying what it does, above the address comment. The address stays.
6. **How-to guides:**
   - start in any level, give yourself an item, use the free camera and the dev console;
   - add a regression case and make baselines on a fresh clone;
   - trace a function in Ghidra by hand, without the MCP server;
   - read the [V]/[I] marks, and log a deviation or a known bug.
7. **Every tool answers `--help`,** with a cookbook of the common commands.

## 4. When

- **The start page and the glossary** are cheap, and they help right away. They can be written any time, even before the milestone, with no conflict with other work.
- **The rest comes after the milestone,** together with the cleanup's readability pass, which already touches every function (5 rides along with it).
