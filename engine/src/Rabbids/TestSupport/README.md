# TestSupport: the fixtures the check scripts set (not in the original DLL)

Original: none. Members of `Inspection::Tools` (`../Inspection/Tools.h`) that set state instead of reading it: put the player somewhere, give it a weapon, hurt it, act on a spawner, press the developer menu's keys, start the save service, mark a sequence done, switch the chicken or survival tests ([docs/deviations.md](../../../../docs/deviations.md) #7, T205).
Namespace: `Rabbids::Inspection` (the members' class)      Folder before: Library (Tools.cpp)
Holds: `PlayerTestSupport`, `ZombieTestSupport`, `FlowTestSupport`, `InterfaceTestSupport`. All four files were rewritten in wave 4.10.
Docs: [docs/engine.md](../../../../docs/engine.md) (The gamecode library), [docs/conventions.md](../../../../docs/conventions.md) section 8.
Not here: the getters (`../Inspection/`); the game's own classes expose their state, never a fixture.
