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
game's global profile (`ZombiU_global`, a `DMC_` record read by `0x6D81B0`, before the window is made: 1.1) writes `DAT_00D9D3DC`
(fullscreen), `DAT_00D326F0` / `DAT_00D326F4` (width, height) and `DAT_00D9D3EC` (vsync), and the config
file (`default.cfg`, "Processing config file" in the boot, `0x6005A0`) sets the engine's own keys
(docs/formats/sound.md lists the sound ones). If a retail install showed anti-aliasing at start, it did
not come from `/msaa`.

### 1.1 The display at the boot: full screen from the first frame [V, 2026-11-24]

The boot `0x45B830` runs in this order, and the display's settings are known **before** the window exists:

1. `0x6073D0` builds the engine's interfaces; the last, named `lynutils::CommandLineInterface`, is made by `0x6095B0` /
   `0x6D80C0`, whose constructor calls `0x6D81B0`. That reads the global profile, the file `ZombiU_global` (the read
   `0xBC2FC0` / `0xBC3B50`: the file, its 16-byte STMF envelope checked by `0xBC36D0`, into a 0x800-byte buffer on the
   stack), and scans the payload byte by byte for the signature `DMC_` (`0x5F434D44`) with the version word 2. The record is
   eight words: signature, version, **fullscreen**, **width**, **height**, the two languages (`DAT_00D326EC`,
   `DAT_00D326E8`), **vsync**; it sets `DAT_00D9D3DC`, `DAT_00D326F0` / `F4` and `DAT_00D9D3EC` (the last record found
   wins; a file with no record leaves the static values: windowed, width and height -1, vsync 0). **When the read fails**
   (the file is missing, empty or its envelope is invalid: the operation's status `+0x58` is not 0) the else branch sets
   **fullscreen 1, 1280 by 720** (`0x500` by `0x2D0`), vsync 0 and both languages `0x21`: **a game with no profile file
   starts full screen.** The port's own writer of the record is `SaveManager::optionsCapture` (the `commandLineSave` block
   of the global save's options: the same eight words).
2. `0x5FEA10` parses `"/linfsz Data /nocpp"` (section 1): it changes none of the display's variables, so the profile's
   values stand unless a `/fullscreen`, `/res<W>x<H>` or `/vsync` overrides them (the parser runs after the profile; the shipped exe's constant string has none, the port's command line can).
3. `0x45B590` creates the window `LyN` / `LyN` (class style 0, no cursor, no background brush): client size `DAT_00D326F0`
   by `DAT_00D326F4` (0x500 by 0x2D0 when -1), style **`WS_POPUP` (`0x80000000`) when `DAT_00D9D3DC` is 1**, else
   `WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX` (`0xCA0000`), centred on the primary monitor (`AdjustWindowRect` for the
   caption).
4. `0x45B710` fills the display's description for `0x5A3030`: it asks the adapter for its **largest** mode (`0x5A1000`:
   the highest width and then height `EnumAdapterModes` gives), uses the saved size when it is not larger than that mode
   (else the largest mode), the swap interval from `DAT_00D9D3EC` (full screen: 0, 1 or 2; windowed: on or off), the
   multisampling from `/msaa` (0 here), and the display's flag bit 0 for a **windowed** display. So the retail full
   screen is Direct3D 9's exclusive full screen at the saved size (1280 by 720 by default), set at the display's
   creation, before the first frame; `ShowWindow` (`0x45B830`, after "Second init of ViD...") runs only for a
   windowed game.

So the logos already fill the screen in retail whenever the profile says full screen, and **the profile is read before
the window**: a player who chose windowed in the options gets a windowed game at the next boot, at the size they chose.
The gamecode reads the same fields again (the universe's save manager) and applies them through the display
interface once its global file is read (`0x1018E740`, `0x1018E490`; the port's `SaveManager::globalApply`); on a
second run that is the same state.

**The port** (`Host/App/DisplayStart.{h,cpp}`, `Host/Platform/MacOS/App.mm`; [../deviations.md](../deviations.md) T361): the
plain boot, the window with no `--size` and no `--play`, reads `ZombiU_global` before the window is made
(`LyN::SaveGame::SaveImplementation::globalProfileRead`, then `displayStartFromProfile`, `0x6D81B0`'s scan over the
payload) and opens the window full screen from the first frame when the exe's variable says so (no file: full screen,
as the exe's else branch), or windowed at the saved size otherwise. Every other window (the inspector's worlds,
`--size`, `--play`) opens windowed at its own size, as before; the offline runs have no window. The saved vsync is
applied at the start (the layer's display sync is on or off from the first frame, `0x45B710`; the gamecode applies the same value again after the intros), and `/fullscreen`, `/res` and `/vsync` of the command line override the profile's values (`displayStartOptionsApply`, `0x5FEA10` after `0x6D81B0`; deviations.md 23). The exe's
full screen is a display mode of the saved size; ours is macOS's full screen at the desktop's resolution (the saved
resolution is the windowed size only). `zd_dump --check-display-start` (regress case `display_start`) checks the
scan and the window's decision; `tools/check_window_start.py` (manual: it opens the window) shows the window's
state at the start and after the intros.

## 2. Every option the parser knows

Matching is `strncmp` (case-sensitive) unless the column says `i` (`_strnicmp`). "Default" is the
variable's static value in the exe. Port: whether the port acts on the option (section 4): `/Region:`, `/maxdtframes`,
`/forcedtframes`, `/RagdollMaxCount`, `/nosound`, `/fullscreen`, `/res`, `/vsync` and `/shaderlog` do; every other option is accepted by the port's parser as the exe's is
(its field of `ExeOptions` is set) and has no effect on macOS, where the port's own command line (`--data`, `--size`,
`--wog`), the window's settings and the status overlay's `ZD_OVERLAY` replace the ones that make sense.

| Option | Value | Variable | Default | Read by | Effect | Set by the shipped string | Port |
|---|---|---|---|---|---|---|---|
| `checkfpsmem`, `fpsmem` | | `DAT_00D9B4CC` = 2, 1 | 0 | nothing found | frame-time / memory counters | no | no |
| `mempools` | | `DAT_00D9B4D4` = 1 | 0 | nothing found | | no | no |
| `skipmips[:N]` | N, default 2 | `DAT_00D93DB0` | 0 | `0x479A60` | the highest texture mip levels dropped at load | no | no |
| `fullversion` | | `DAT_00D9D2CC` = 1 | 0 | nothing found | | no | no |
| `shareableSaveGame` (i) | | `DAT_00D9D2D0` = 1 | 0 | `0xB98120` | the save files' sharing | no | no |
| `forceaitarget[:debug\|release\|optimized\|final]` (i) | build name | `DAT_00DA7548` = 1, `DAT_00D3276C` = 0..3 | 0, 3 | `0x61F240` | which AI library build `Rabbids.win32.<d\|r\|o\|f>.dll` the loader asks for (3 = `f`, the shipped DLL's) | no | the port builds its own gamecode library |
| `Region:EU\|US\|JP\|GER` (i) | | `DAT_00D326E4` = 0x70, 1, 2, 0x40 | −1 | `0x607F40` | the region code | no | yes: the boot environment's territory (vt+0x14, read by the gamecode at vt+0x18) |
| `shaderlog[:N]` | N, default 1 | `DAT_00D310F8` | 1 | `0x5B44D0` | the shader compiler's log level | no | yes ([I]: the shader start-up check's line for each entry point at 2 or more, `Host/Render/ShaderManifest.h`, T380) |
| `cfg-define`, `cfg-undef`, `cfg-target` | a name | three strings at `0xD9CCB8`, `0xD9CEB8`, `0xD9D0B8` | empty | the config file's reader | `default.cfg` defines, undefines and target | no | no |
| `nodirectXhardware` | | `DAT_00D9D3E0` = 1 | 0 | `0x45B710` | the display's software flag | no | no |
| `fullscreen` | | `DAT_00D9D3DC` = 1 | 0 | `0x45B590`, `0x45B710`, `0x45B830` | fullscreen (the profile, read before the parser, is overwritten by it: 1.1) | yes | the plain boot's window opens full screen (1.1, `displayStartOptionsApply`) |
| `res<W>x<H>` (or `<W>*<H>`) | digits | `DAT_00D326F0` / `F4` | −1 | `0x45B590`, `0x45B710`, `0x45EE70`, `0xBC1F10` | the resolution | yes | the plain boot's windowed size, and the full-screen mode's saved size (1.1); `--size` |
| `CPUProfiler`, `GPUProfiler` | | `DAT_00D9D3F0`, `F4` = 1 | 0 | nothing found | profilers | no | no |
| `vsync[:N]`, `vsynch` | N; none: 1 | `DAT_00D9D3EC` | 0 | `0x45B710` | the swap interval (the profile is read before the parser; 1.1) | yes | the window's display sync, on or off, from the first frame |
| `maxdtframes:N` | frames | `DAT_00D30204` = N / 60 | 10 / 60 s | `0x469930` | the largest frame time (TIME, `0x469930`) | no | yes: the window's `gameDt` clamps as `0x469930` does |
| `forcedtframes:N` | frames | `DAT_00D93A68` = N / 60 | 0 | `0x469930`, `0x770B90`, `0x791060` | a fixed frame time | no | yes: the window's `gameDt` only |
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
| `soundnoengine`, `soundstub`, `soundnodata`, `nosound`, `soundxaudio2dbglog`, `soundxaudio2dbgbreak`, `soundcafedsp` | | `0x5C1C50(1, 0x10, …, 4, 8, 0x20)` | | SLib's flags `DAT_00D9B7C0` | the sound system's modes (docs/formats/sound.md: world reinit): only flag 1 (`/soundnoengine`: no system start, no update steps) and the values 4, 8 and 0x40 are read; **flag 2 (`/nosound`, `/soundnodata`, and `/soundnoengine` with it) has no reader** | partly | `/nosound`, `/soundnodata` and `/soundnoengine`: the window starts no audio, the port's own (deviations.md T359); the other flags: no |
| `showTPInputs` (i) | | `DAT_00D9D404` = 1 | 0 | `0x625350`, `0x625670` | prints the third-party inputs | no | no |
| `jobthd:N` | | `DAT_00D32704` | 3 | nothing found | the job threads | no | the port's own |
| `nouplaydummy`, `uplaydummy` | | `DAT_00DA763C` = 0, 1 | 0 | `0x6233D0` | the Uplay dummy services | no | no |
| `RagdollMaxCount[:N]` | N; none: 0 | `DAT_00D32700` | **5** | `0x645530` | the enemy manager's cap on awake ragdolls (motion.md 5.4) | no | yes: the physics manager's cap, which `physics::Interface vt+0x10C` answers (5 without the option) |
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

## 4. How the port reads them

`Host/App/ExeOptions.{h,cpp}` is `0x5FEA10` over a string: the same words, the same order of matches, the same prefix
rules (`strncmp` or `_strnicmp` as the table of section 2 says), the same end of a word (an option that has its own
digits ends there and the rest of the word is read as the next word; the ones with no digits skip to the next blank),
and the same fields with the exe's static values. The text it reads is, in this order (a later word wins):

1. the aliases `ZD_REGION` (as `/Region:<value>`), `ZD_EXE_FLAGS` (a list of words in the exe's spelling; commas and
   semicolons also separate, a missing `/` is added) and `ZD_NO_SOUND` (as `/nosound`);
2. the command line's words that begin with `/` and name no file or folder (a path on macOS begins with `/` too), from
   every mode (`ZOMBI`, `ZOMBI --headless`, the offline runs). They are taken out of the command line before the port's own
   options read it. This is ours: the shipped exe's command line is thrown away (section 1; [../deviations.md](../deviations.md) 23).

Who reads the result: the window's frame time reads `/maxdtframes` and `/forcedtframes` (`gameDt`) and the audio start
`/nosound`; the player session (`Tools/Play/PlayerSession.cpp`, which the window and the headless mode share) does what
the exe's boot does with the others: `0x607F40` hands `/Region:` to `bootEnvironment::Interface` (vt+0x14) when the
option was given and the gamecode asks it back (vt+0x18, `rabbids::Universe` `0x1018F507`: 2 is the Japanese version,
-1 the PC's), and `/RagdollMaxCount` is the physics manager's cap (`DAT_00D32700`, read through physics vt+0x10C at
`0x645530`; a bare `/RagdollMaxCount` is 0). `/fullscreen`, `/res` and `/vsync` change the display's start (1.1). A window launched with an option the port accepts and does not act on says so
once, in an Info line (`exe options accepted and not acted on in this port: /msaa`), only when one was given.
`zd_dump --check-exe-options` (regress case `exe_options`) prints what the parser sets for the options of the table and for the
quirks below.

**What the parser reproduces that looks like a mistake** (it is the exe's; [../known-bugs.md](../known-bugs.md) 264, 265):

- `/mempools` and `/soundstub` compare their name **with the closing NUL** (`strncmp(word, name, 9)`), so they match
  only a word that ends the whole text: `/mempools /nocpp` skips the first word.
- `/res` matches any word that starts with it (`/resolution` is a width-less resolution and the bare word `olution`),
  `/maxdtframesZ:5` sets nothing and `Z:5` is the next word (a bare word, the folder), `/fullscreenfoo` sets
  fullscreen and `foo` is the folder, and `/Region:JPN` is JP.
- `/soundnoengine` compares 11 of its 13 characters; flag 1 brings flag 2 (`0x5C1C50`).
- `/cfg-define`, `/cfg-undef` and `/cfg-target` append the rest of the word up to a blank (a colon included) and a `;`;
  `/cfg-define BAR` appends just the `;` and `BAR` is the folder.
- `/LimitFrame` and the two socket sizes look for an `=` and then a digit in the text with no check for its end
  (`0x600B20`, `0x600A80`): the exe reads past the buffer when there is none. Ours stops at the end of the text and leaves
  the value alone [I].
- `/projectid:<name>` takes the length of a project name the exe's list holds (`0x6066B0`); the only name read is
  `Rabbids` (the boot's, `0x462910`) [I].
