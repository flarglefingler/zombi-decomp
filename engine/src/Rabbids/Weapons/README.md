# Weapons: Weapons, projectiles and the aiming helpers

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); weapons, projectiles and the aiming helpers.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: weapons, projectiles, the aiming helpers of managers
Holds: the folders `Projectiles/`, `Weapon_Entity/`; 4 files (`AimingHelper`, `DamageInfo`, `WeaponUpgrades`, `Weapon_Puppet`). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the folder `AimingHelp/` folds into this folder (`AimingHelper`); `WeaponData`, the attack and hit records and the damage message are one `DamageInfo`; the upgrade tables are `WeaponUpgrades`.
Docs: [docs/formats/census.md](../../../../docs/formats/census.md), [docs/gameplay/firearms.md](../../../../docs/gameplay/firearms.md), [docs/gameplay/gore.md](../../../../docs/gameplay/gore.md), [docs/gameplay/inventory.md](../../../../docs/gameplay/inventory.md)
Not here: the damage message (was `paf`) is `DamageInfo`.
