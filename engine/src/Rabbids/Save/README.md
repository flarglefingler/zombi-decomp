# Save: The save manager and the save records

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the save manager and the save records.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: save, the save manager of flow
Holds: the folders `Records/` (`Records`: the record constructors and the stream reader; `RecordsWorld`: the options and world records' registration; `RecordsProfile`) and `SaveManager/` (`SaveManager`: the manager and its operations, with the difficulty profiles; `SaveManagerCoop` (ours, co-op C4: a guest's own player block and survivor over the host's save); `SaveManagerOptions`: the options and the world; `SaveManagerPlayer`, `SaveManagerRecords`, `SaveRecordNodes`). Merged in wave 4.7b; none is built with `-ffp-contract=off`.
Not here: the engine's save slots are in `LyN/SaveGame`.
