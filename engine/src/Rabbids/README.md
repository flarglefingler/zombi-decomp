# Rabbids: `Rabbids.win32.f.dll`, the gamecode (built as `librabbids.dylib`)

Original: the DLL's `rabbids::` classes.
Namespace: `Rabbids` (flat)      Folder before: rabbids
Holds: the folders `Audio/`, `Behaviours/`, `Camera/`, `Coop/` (not the DLL's: the co-op line's session link), `Effects/`, `Entity/`, `Flow/`, `Gameplay/`, `Inspection/` (not the DLL's: what the tools read), `Library/`, `Managers/`, `Math/`, `Player/`, `Puppet/`, `Reflection/`, `Save/`, `TestSupport/` (not the DLL's: the check scripts' fixtures), `Triggers/`, `UserInterface/`, `Weapons/`, `Bunnies/`.
See [conventions.md](../../../docs/conventions.md) section 4 for the naming rules and [target-structure.md](../../../docs/after-finishing/target-structure.md) for the map.
Where a class goes: the family of what it is, not of what it uses or of how the DLL registers it (a manager lives with what it manages, `Sondra` is a gameplay element, not audio); the rule and the 2026-11-16 review are in [target-structure.md](../../../docs/after-finishing/target-structure.md) section 16, the list of what goes into which file in [merge-worklist.md](../../../docs/after-finishing/merge-worklist.md).
