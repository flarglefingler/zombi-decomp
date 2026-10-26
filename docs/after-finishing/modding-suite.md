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

## The direction after the milestone (2026-10-26)

The user wants a real game editor once the decomp is done, rather than an archive manager. A trial .NET/Avalonia archive browser (ZOMBI Manager 2) was built and then deleted at the user's request: archive-level editing isn't how they want mods made.

What it proved, for whoever builds the editor:
- every one of the 531 PC archives reads back with identical contents after a rewrite;
- the chunk checksum is a CRC-32 over byte-reversed 4-byte words (exe `0xC1ACB0`, not yet traced by us);
- replacing a `.son` of a different size must also update `Data/SoundHeaders.bin`.
