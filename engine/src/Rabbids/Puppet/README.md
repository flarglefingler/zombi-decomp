# Puppet: Puppets and what steers them

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); puppets and what steers them.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: puppet, the hit action map of bunny
Holds: the folders `Outfits/`; 8 files (`ActionMaps`, `HumanPuppet`, `Puppet`, `PuppetActions`, `PuppetEffects`, `PuppetRagdoll`, `SoftCol`, `Steering`). Merged in wave 4.1d: `ActionMaps` (the generic and the hit action maps), `PuppetEffects` (effects and water), `PuppetRagdoll` (ragdoll and signals); `Outfits/` holds `CharactersCyclingManager`, `EnumManagers` (the six `Enum*Manager`) and `Shape_Manager` (with its channels). Rewritten in wave 4.10 (the files no merge table covered): `HumanPuppet`, `PuppetActions`, `SoftCol` and `Steering`.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the sub-folder `Outfits/` is new: `CharactersCyclingManager`, `Shape_Manager` and the `Enum*` managers (the outfit lists they register with) come in from `Managers`.
Docs: [docs/formats/animation.md](../../../../docs/formats/animation.md), [docs/gameplay/water.md](../../../../docs/gameplay/water.md), [docs/player.md](../../../../docs/player.md)
Not here: `SoftCol` is the push-apart zone of characters (registered as `sharedLib::SoftCol`).
