# The modding suite

[README.md](README.md) has this folder's rules. This is the plan for the roadmap's Phase 3 item "the patch layer and mod support" ([../roadmap.md](../roadmap.md)).

## The idea (the user, 2026-10-17)

The idea is a tool in the spirit of OpenIV:
- browse and edit what's inside the game's archives;
- mount mod content over the game's data without changing the game's files.

Claude or Codex builds it once the decomp is up to par with retail. It is also how new content gets in, such as new animations for co-op's other players ([coop.md](coop.md)).

## What we already have

- **The game's data.** It sits in `.bfz` archives (`Data/Gen_Common_*.lin.bfz` and the level archives), read by our bfz library. `zd_dump <Data> <key>` dumps one entry by its key.
- **Readers for every format the game uses:**
  - the worlds and objects;
  - meshes, materials and textures;
  - MOTION's animations, skeletons and physics;
  - sound;
  - FIRe movies;
  - texts (`.txd`).

  They're listed in [../engine.md](../engine.md), with the formats in [../formats/](../formats/).
- **No writers yet,** except the save files.

## The order

1. **Mounting.**
   - A mod is a folder of loose files named by the loader's keys. The loader looks in the mounted folders, in their load order, before the archives.
   - The bytes are the same as an archive entry's, so every reader keeps working unchanged.
   - Mounting is small, and it unblocks everything else.
   - Its first user is co-op's new menu texts, a `.txd` of our own.
2. **The browser.** A window over the archives, built on the readers:
   - a tree by archive and type, with search by key and name;
   - previews of meshes, textures, animations, FIRe movies and texts;
   - sounds played from the user's own data.

   Nothing it shows is saved into the repo.
3. **Writers and editors,** one format at a time. Each writer must round-trip first: reading a file and writing it back gives identical bytes, for every file of that type in the data. Only then is editing allowed. This is the expensive part.
4. **New content in standard formats.**
   - New meshes and animations come in as glTF, which the enhanced engine loads directly. We don't encode them into the game's own formats.
   - That's far less work for us, and it's what modders already use.
   - Mods can still replace a game file with a written one, once that format's writer exists (3).

## Rules

- **Game files stay out of the repo.** Exports and test mods live in `out/` or a scratch folder, never in the repo.
- **We never ship modified game files.** A mod changes nothing on disk in the game's `Data`; it is mounted over it.
- **Mods follow the faithful default.** With no mods mounted, the game is byte-for-byte the faithful one, and the regression cases are run without mods.

## Open questions

- **The mod folder's layout:** keys only, or keys with readable names? And a manifest: its name, version, load order and the game version it needs.
- **Conflicts:** what happens when two mods replace the same key, and how the settings page shows it.
- **Where mods are switched on:** the game's settings page (Phase 3's settings item) or a launcher.

## Standalone foundation — 2026-10-21

The user explicitly requested starting a separate app now, outside the faithful engine, at `~/Desktop/zombiManager` (ZOMBI Manager). It snapshots the necessary traced format readers and uses C++20, SDL3, Dear ImGui and OpenGL 3.2; it has no dependency on the engine checkout or Metal. The decompilation's loader, renderer and gameplay behavior are unchanged.

The first foundation opens an installation or Data folder, persists that choice in per-user TOML, inventories BFZ entries by archive/type/name/key, inspects resource references and raw bytes, exports unchanged entries, and previews diffuse textures, meshes/LODs, visual instances, objects, authored worlds/world groups, collision geometry and navigation layers. Model skins use their bind pose; world previews do not run scripts, streaming, lighting or gameplay. All resources remain browsable even without dedicated previews.

macOS desktop/headless checks and 82 extension samples passed. Eight exported entries, including chained-table/cross-chunk cases, matched the independent Python reader byte for byte. Standalone `README.md`, `docs/READER_PROVENANCE.md` and `docs/VERIFICATION.md` contain the build, support matrix and limits. Windows/Linux build jobs are configured but have not run here.

The user will review this foundation before sound playback (`.son`), insertion/repacking, binary editing and mod mounting. This does not claim completion of the Phase 3 suite or change the round-trip requirement for writers.
