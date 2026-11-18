# CRuntime: The VS2012 C runtime's maths as the exe uses it

Original: the exe's import of `msvcr110.dll` (`Abi/Msvcr110.h`).
LyN tag: CRT (MSVCR110)      Namespace: `LyN::CRuntime`      Folder before: lyn/crt
What it is: libm and qsort as the VS2012 CRT does them.
Holds: 1 file (`Msvcr110`: libm, qsort and the CRT's `rand` as the gamecode gets it).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Msvcr110` holds the three CRT parts (libm, qsort, rand); the rand state comes in from `AiNative`.
