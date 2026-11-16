# CRuntime: The VS2012 C runtime's maths as the exe uses it

Original: the exe's import of `msvcr110.dll` (`abi/msvcr110.h`).
LyN tag: CRT (MSVCR110)      Namespace: `LyN::CRuntime`      Folder before: `lyn/crt`
What it is: libm and qsort as the VS2012 CRT does them.
Holds: 2 files (`Libm`, `Qsort`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
