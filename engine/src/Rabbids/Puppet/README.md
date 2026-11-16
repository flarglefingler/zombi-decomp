# Puppet: Puppets and what steers them

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); puppets and what steers them.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: `puppet`, the hit action map of `bunny`
Holds: 11 files (`HumanPuppet`, `Puppet`, `PuppetActions`, `SoftCol`, `Steering`, `generic_action_map`, `hit_action_map`, `puppet_effects`, `puppet_ragdoll`, `puppet_signals`, ...). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Docs: [docs/formats/animation.md](../../../../docs/formats/animation.md), [docs/gameplay/water.md](../../../../docs/gameplay/water.md), [docs/player.md](../../../../docs/player.md)
Not here: `SoftCol` is the push-apart zone of characters (registered as `sharedLib::SoftCol`).
