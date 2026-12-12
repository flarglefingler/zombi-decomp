# FIRe: The Flash player (SWF, ActionScript, display list, tessellation)

Original: `FIRe::FIRe_Interface` (PC exe, Wii U vtable `FIRe::FIRe_Interface`).
LyN tag: FIRe      Namespace: `LyN::FIRe`      Folder before: lyn/fire
What it is: kept: the exe's own name of its Flash player.
Holds: the folders `ActionScript/` (with `Builtins/`), `DisplayList/`, `Swf/`, `Tessellation/`; 10 files in the folder itself (`Draw`, `EdgeAnchors`, `EdgeShift`, `FIRePlayer`, `Interface`, `Manager`, `Matrix`, `Movie`, `TextLayout`, `TextLines`; `EdgeAnchors` and `EdgeShift` are the widescreen setting's, ours: the HUD elements' screen edges and the devices that tag and move their draws, docs/after-finishing/widescreen.md 4.5). All of it is merged and rewritten (waves 5.4a, 5.4b, 5.4c): `DisplayList/` is `DisplayObject` (the display objects and `TextField`) and `MovieClip`; `Swf/` is `Records` (the basic records, `EditText`, `PlaceObject`) and `Shape` (shapes and morph shapes); `Tessellation/` is `Edge`, `Mesh`, `Fix16Math`, `ShapePaths`, `Strip`, `Stroke` and `Sweep`; `ActionScript/Builtins/MovieClipBuiltins` holds the MovieClip, TextField and TextFormat classes of the script runtime ([target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Docs: [docs/formats/fire.md](../../../../docs/formats/fire.md)
