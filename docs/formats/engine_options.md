# The exe's engine options

`ZOMBI.exe` has one option parser, `0x5FEA10`: a string of `/name`, `/name:value` and bare words, matched
one after another with `strncmp` / `_strnicmp` against prefixes (so `/msaa` and `/msaa:4` both match
`msaa`, and a word that merely starts with an option's name sets it). A bare word (no `/`) is copied to
`DAT_00D9D2D8`, the folder the BigFile is opened from. The parser ends with `0x600A70` → `0x608580`, which
makes the file interfaces (`big::Interface`, `loa::Interface`).

## 1. Where the shipped game gets its options [V]

**Nowhere but a constant string.** The parser has one caller, the boot `0x45B830` (called from `0x45BF70`), and the boot builds the string itself: `"/linfsz Data /nocpp"` (the 19 characters are built in
the code by immediate stores), copies it to a 260-byte buffer and parses it (the call at `0x45B8D3`). `0x45BF70` reads the process's
command line (`GetCommandLineA`, the import's only user), splits it with `_mbstok` and counts the tokens,
but hands the count and the buffer to the boot as arguments the boot never reads (`param_1` / `param_2` of
`0x45B830` are unused). No other code reads the command line, a file or the registry for an option, and
the environment is read only for `SCE_PS3_ROOT` (the PS3 pad library), `_NT_SYMBOL_PATH`,
`_NT_ALTERNATE_SYMBOL_PATH` and `SYSTEMROOT` (the crash handler's symbol search). So **a Steam or Uplay
launch option, a shortcut's argument or a command line has no effect on the shipped exe**, and the
options the game runs with are exactly those of `"/linfsz Data /nocpp"`:

| Word | Effect |
|---|---|
| `/linfsz` | matches no option; skipped |
| `Data` | the BigFile folder, `DAT_00D9D2D8` (`Could not open BigFile %s` in the boot) |
| `/nocpp` | `DAT_00D9D3E4` = 0: the boot skips loading the SCR2CPP library (`0x61CEC0`); the variable's static value is 0 as well |

Every other variable keeps its static initial value (the column "Default" below, read from the exe's
data). In particular **`RagdollMaxCount` is 5** (`DAT_00D32700`, static 5, written only by the parser at
`0x6002FD` / `0x600304`; read only by `0x645530`, physics `vt+0x10C`) and **no anti-aliasing is
requested** (`DAT_00D9D3F8` = 0, written only by `/msaa`; `0x45B710` hands it to the display as 0).

**What does come from elsewhere.** The window mode, resolution and vertical sync are not options: the
game's global profile (`ZombiU_global`, a `DMC_` record read by `0x6D81B0`) writes `DAT_00D9D3DC`
(fullscreen), `DAT_00D326F0` / `DAT_00D326F4` (width, height) and `DAT_00D9D3EC` (vsync), and the config
file (`default.cfg`, "Processing config file" in the boot, `0x6005A0`) sets the engine's own keys
(docs/formats/sound.md lists the sound ones). If a retail install showed anti-aliasing at start, it did
not come from `/msaa`.

## 2. Every option the parser knows

Matching is `strncmp` (case-sensitive) unless the column says `i` (`_strnicmp`). "Default" is the
variable's static value in the exe. Port: whether the port reads the option (none does: the port's own
command line, `--data`, `--size`, the window's settings and the status overlay's `ZD_OVERLAY` replace the ones that
make sense on macOS).

| Option | Value | Variable | Default | Read by | Effect | Set by the shipped string | Port |
|---|---|---|---|---|---|---|---|
| `checkfpsmem`, `fpsmem` | | `DAT_00D9B4CC` = 2, 1 | 0 | nothing found | frame-time / memory counters | no | no |
| `mempools` | | `DAT_00D9B4D4` = 1 | 0 | nothing found | | no | no |
| `skipmips[:N]` | N, default 2 | `DAT_00D93DB0` | 0 | `0x479A60` | the highest texture mip levels dropped at load | no | no |
| `fullversion` | | `DAT_00D9D2CC` = 1 | 0 | nothing found | | no | no |
| `shareableSaveGame` (i) | | `DAT_00D9D2D0` = 1 | 0 | `0xB98120` | the save files' sharing | no | no |
| `forceaitarget[:debug\|release\|optimized\|final]` (i) | build name | `DAT_00DA7548` = 1, `DAT_00D3276C` = 0..3 | 0, 3 | `0x61F240` | which AI library build `Rabbids.win32.<d\|r\|o\|f>.dll` the loader asks for (3 = `f`, the shipped DLL's) | no | the port builds its own gamecode library |
| `Region:EU\|US\|JP\|GER` (i) | | `DAT_00D326E4` = 0x70, 1, 2, 0x40 | −1 | `0x607F40` | the region code | no | no |
| `shaderlog[:N]` | N, default 1 | `DAT_00D310F8` | 1 | `0x5B44D0` | the shader compiler's log level | no | no |
| `cfg-define`, `cfg-undef`, `cfg-target` | a name | three strings at `0xD9CCB8`, `0xD9CEB8`, `0xD9D0B8` | empty | the config file's reader | `default.cfg` defines, undefines and target | no | no |
| `nodirectXhardware` | | `DAT_00D9D3E0` = 1 | 0 | `0x45B710` | the display's software flag | no | no |
| `fullscreen` | | `DAT_00D9D3DC` = 1 | 0 | `0x45B590`, `0x45B710`, `0x45B830` | fullscreen (the profile overwrites it) | no | the window's own |
| `res<W>x<H>` (or `<W>*<H>`) | digits | `DAT_00D326F0` / `F4` | −1 | `0x45B590`, `0x45B710`, `0x45EE70`, `0xBC1F10` | the resolution | no | `--size` |
| `CPUProfiler`, `GPUProfiler` | | `DAT_00D9D3F0`, `F4` = 1 | 0 | nothing found | profilers | no | no |
| `vsync[:N]`, `vsynch` | N; none: 1 | `DAT_00D9D3EC` | 0 | `0x45B710` | the swap interval (the profile overwrites it) | no | the window's own |
| `maxdtframes:N` | frames | `DAT_00D30204` = N / 60 | 10 / 60 s | `0x469930` | the largest frame time (TIME, `0x469930`) | no | the port clamps as `0x469930` does (viewer.cpp `gameDt`) |
| `forcedtframes:N` | frames | `DAT_00D93A68` = N / 60 | 0 | `0x469930`, `0x770B90`, `0x791060` | a fixed frame time | no | no |
| `msaa[:N]` | 1, 2, 4 (other: 0) | `DAT_00D9D3F8` | 0 | `0x45B710` | the display's multisampling | **no** | no |
| `projectid:<id>` | a name | the project name, `0x6066B0` (the boot calls it with `Rabbids` when none was given, `0x462910`) | | `0x6066B0` | the project name (`Rabbids` unless given) | no | n/a |
| `TextureCapture` | | `DAT_00D9D3FC` = 1 | 0 | `0x45B710` | a display flag (bit 3) | no | no |
| `render:forward\|deferred\|lightprepass` (i) | | `DAT_00D326F8` = 1, 0, 2 | −1 | `0x6067E0` | the render path (−1: the engine picks) | no | the port has one path (docs/formats/render_order.md) |
| `wog<hex>`, `wol<hex>` | a key | `DAT_00D9D408` | 0 | `0x45B830` | a world group / list to load at the boot ("Loading wog/wol %#x...") | no | `--wog` |
| `nouniverse` (i) | | `DAT_00D326DD` = 0 | 1 | `0x45B830` | clears bit 0 of the universe's flags (`PTR_DAT_00D32724 + 8`) | no | no |
| `nosectorender`, `nosectoapply` | | `DAT_00D9D2B8`, `BC` = 1 | 0 | `0x607920` | the sectors stop rendering / applying | no | no |
| `whiteambiant` | | `0x480D20(1)` | | | a white ambient | no | no |
| `nocpp` | | `DAT_00D9D3E4` = 0 | 0 | `0x45B830` | the SCR2CPP library is not loaded | **yes** | n/a |
| `nocrashreporter` | | `DAT_00D9D3E8` = 1 | 0 | nothing found | | no | no |
| `soundnoengine`, `soundstub`, `soundnodata`, `nosound`, `soundxaudio2dbglog`, `soundxaudio2dbgbreak`, `soundcafedsp` | | `0x5C1C50(1, 0x10, …, 4, 8, 0x20)` | | SLib's flags `DAT_00D9B7C0` | the sound system's modes (docs/formats/sound.md: world reinit) | no | the port always runs the sound engine |
| `showTPInputs` (i) | | `DAT_00D9D404` = 1 | 0 | `0x625350`, `0x625670` | prints the third-party inputs | no | no |
| `jobthd:N` | | `DAT_00D32704` | 3 | nothing found | the job threads | no | the port's own |
| `nouplaydummy`, `uplaydummy` | | `DAT_00DA763C` = 0, 1 | 0 | `0x6233D0` | the Uplay dummy services | no | no |
| `RagdollMaxCount[:N]` | N; none: 0 | `DAT_00D32700` | **5** | `0x645530` | the enemy manager's cap on awake ragdolls (motion.md 5.4) | no | `physics::Interface vt+0x10C` answers 5 |
| `hiresshadowbuffer` | | `DAT_00D9D2C8` = 1 | 0 | nothing found | | no | no |
| `gobs` | | `DAT_00D9D400` = 1 | 0 | nothing found | | no | no |
| `LimitFrame<N>` (i) | N | `DAT_00D326FC` | −1 | `0x45BCD0` | the frame limiter | no | no |
| `CheckMemory` (i) | | a call through `DAT_00D301C0` vt+0xC | | | a memory check | no | no |
| `socketSendBufferSize`, `socketRecvBufferSize` (i) | N | `DAT_00D9D2C0`, `C4` | 0 | nothing found | network buffers | no | no |
| `nopopup` (i) | | `DAT_00D326DE` = 0 | 1 | nothing found | | no | no |
| any other word | | | | | skipped to the next space | | |

"Nothing found" means the variable has no reader in the exe's code that Ghidra's references find
(a reader through a computed address would not show). The effect of the options with no reader is
read from the variable's name and the option's.

## 3. What this settles

- The cap `RagdollMaxCount` is 5 in retail and cannot be changed from outside; the port's 5 is the
  shipped value.
- A retail comparison cannot depend on a launch option; if one behaves differently on a machine, the
  cause is elsewhere (the profile's resolution and vsync, the frame rate, the data).
