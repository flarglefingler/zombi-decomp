# Puppet: Puppets and what steers them

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); puppets and what steers them.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: puppet, the hit action map of bunny
Holds: the folders `Outfits/`; 8 files (`ActionMaps`, `HumanPuppet`, `Puppet`, `PuppetActions`, `PuppetEffects`, `PuppetRagdoll`, `SoftCol`, `Steering`). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the sub-folder `Outfits/` is new: `CharactersCyclingManager`, `Shape_Manager` and the `Enum*` managers (the outfit lists they register with) come in from `Managers`.
Docs: [docs/formats/animation.md](../../../../docs/formats/animation.md), [docs/gameplay/water.md](../../../../docs/gameplay/water.md), [docs/player.md](../../../../docs/player.md)
Not here: `SoftCol` is the push-apart zone of characters (registered as `sharedLib::SoftCol`).
