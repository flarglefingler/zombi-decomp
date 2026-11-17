# Weapons: Weapons, projectiles and the aiming helpers

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); weapons, projectiles and the aiming helpers.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: weapons, projectiles, the aiming helpers of managers
Holds: the folders `Projectiles/`, `Weapon_Entity/`; 5 files (`AimingHelper`, `DamageInfo`, `WeaponUpgrades`, `Weapon_Puppet`, `WeaponPuppetCartridges`: the shotgun's shells, built with `-ffp-contract=off` while the rest of the puppet is not). Merged in wave 4.4a: the files of the folder, of `Projectiles/` (`Effect_Base`, `Effect_Explosion`, `ProjectileKinds`) and of `Weapon_Entity/` (`WeaponEntityHolder`, `Weapon_Entity_HandToHand`, `WeaponEntityShots`); `Weapon_Entity.cpp` and `Weapon_Entity_Disposable.cpp` are case-only renames; `weapon_entity_reload.cpp` and `weapon_entity_special_reload.cpp` keep their old names until wave 4.4b.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the folder `AimingHelp/` folds into this folder (`AimingHelper`); `WeaponData`, the attack and hit records and the damage message are one `DamageInfo`; the upgrade tables are `WeaponUpgrades`.
Docs: [docs/formats/census.md](../../../../docs/formats/census.md), [docs/gameplay/firearms.md](../../../../docs/gameplay/firearms.md), [docs/gameplay/gore.md](../../../../docs/gameplay/gore.md), [docs/gameplay/inventory.md](../../../../docs/gameplay/inventory.md)
Not here: the damage message (was `paf`) is `DamageInfo`.
