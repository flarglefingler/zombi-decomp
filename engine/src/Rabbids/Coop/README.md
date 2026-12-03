# Coop: the gamecode's side of a co-op session, ours

Original: none. The DLL's network hooks are stubs behind a null `gamenet::Interface` ([docs/after-finishing/coop/original-hooks.md](../../../../docs/after-finishing/coop/original-hooks.md) 2); this folder is the co-op line's own (`coop` branch, [docs/after-finishing/coop.md](../../../../docs/after-finishing/coop.md)).
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: none
Holds: `CoopLink` (the session the host registered as `coop::Session`, kept by the library's start; once a frame, from `PlayerManager::update`: a guest sends its player's pose, the host makes a body for it (`PlayerManager::remotePlayerMake`) and places it, the host sends the zombies' states and a guest shows them 100 ms in the past, between two states; `replicaPlace`, called by `Entity::afterPhysics`, places another machine's entity; on a guest `BunnyActor::mayThink` is false; group 5: the pauses' world freeze, the host-owned pickups (claims, grants, copies made by the host), a guest's return to the menu when its session ends).
Everything is off without a session: `CoopLink::active()` is false and each seam returns at once, so a single-player run is the one of `enhancements`.
Docs: [docs/after-finishing/coop.md](../../../../docs/after-finishing/coop.md) 2, 4, 5, 12
