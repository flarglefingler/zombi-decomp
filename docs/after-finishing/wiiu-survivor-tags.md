# Wii U infected survivor nametags

**Co-op can use the PC game's HUD font and positioning.** The missing piece is the FIRe display object. The Wii U game creates a separate animated clip for each infected survivor. PC still sends the events, but its HUD has no listener or tag clip. The three original image regions are transparent on PC. A new name-only clip with the existing font is a practical first step for co-op.

This is a static trace of the Wii U release, 2026-12-15. It extends [the earlier co-op notes](coop.md) and [the PC actor trace](../gameplay/zombie_actor_fields.md). No gameplay or rendering changes.

## From survivor to screen

Addresses are PowerPC virtual addresses in the decompressed `Rabbids_cafe_f.rpl`. Function roles are inferred from Ghidra, data references and the matching PC paths.

| Wii U | What happens |
| --- | --- |
| `0257C1A8` | The player-zombie spawn path sets the actor's former-survivor byte at `+E02`, request ID at `+E04`, score from record `+A0` at `+E08`, and name at `+E0C`. It selects the identity name at `+C2C` when valid, otherwise calls `02757DD8` on record `+28` for the survivor name. |
| `02165198` | The actor checks that flag and the HUD player's draw state. If the element at `+E3C` is absent, the call at `02165694` creates it. The icon flag is 1 when at least one of `+C20/+C24` differs from −1 and `+C28` also differs from −1. |
| `022EA88C` | Formats the four strings below, dispatches through FIRe vtable `+24`, creates the HUD element and records its ID and actor reference in the HUD list at `+84`. PC counterpart `1012D2F0`. |
| `02165198`, after creation | Checks the forward dot product, sight test at `025F38B8` with π, and a usable view. Projects the eye point plus 0.2 m vertically via `CAM_View3Dto2D` (slot 199, byte offset `31C`). Both coordinates must be strictly between 0 and 1. Places the clip at `(1280 × x, 720 × y)`. |
| Same update | On entering visibility, requests frame 2 with play and sets the latch at `+E10`. Hiding clears the latch. The element still receives updates while hidden. The clip is reused across visibility changes. |
| `022E5960` | Dispatches removal for the ID and releases its element. Called by actor cleanup `021600A0` and HUD cleanup `022E5B7C`. PC counterpart `1012FBC0`. |

PC already implements the producer in `BunnyActorDamage.cpp` (`gamerTagUpdate`) and `HudLogs.cpp` (`Hud::gamerTagAdd/Remove`). The PC HUD uses FIRe player 4. Its actor offsets differ from Wii U.

## The movie contract

- `gamerTagAdderEvent("gamertag_<id>", name, localizedScoreLine, "0" or "1")`. The score string uses menu text 7/0x31, a space and the decimal score. The last string controls only the online badge.
- `gamerTagRemoverEvent("gamertag_<id>")`.
- The Wii U root action block at `0xAE77` registers both listeners through `ExtendedEvents`. Within that disassembly, `0x67A7` holds the add handler and `0x698A` the remove handler. Add looks up `gamertag_container[gamertagName]`, attaches the export `GAMERTAG_ANIME` at the next free depth if absent, and sets `_fireDPSId` to the instance name. Even an existing clip gets fresh text and icon visibility. Remove clears the ID before `removeMovieClip`.
- The dynamic container is root depth 249, sprite 607. The separate `mc_gamertag_message` at depth 247 uses `SetGamerTagEvent`. Driving that single instance would conflate multiple players.
- Export 342 contains `txt_gametag` (spelling as shipped), sprite 341. The 15 frames at 30 fps stop at zero-based frames 0, 7 and 14. Alpha rises from 0 to full in seven intervals and falls back in seven. The native show request starts playback from the second frame. The presence of an outro does not establish that every hide plays it.
- Name sprite 340 and score sprite 336 both use **FetteMitD at 14 layout pixels**. The white name has a black copy 1.25 px right and 0.55 px down. The grey score (#CCC) has a black copy 0.55 px right and 0.90 px down. The handler writes both copies through `field.htmlText` and uses `parseInt(hasIcon)` for sprite 338.

## What survived in PC data

Both releases use HUD key `44D01C30`. The Wii U resource is 228,535 bytes. The PC resource is 333,193 bytes. A search of the mounted PC movies found no gamer-tag event strings. The font survives at `44D05544` (`FetteMitD_Default.ffd`), HUD character 241 on Wii U and **299 on PC**.

All three Wii U bitmap fills reference `HUD_0_DA.tex` (`6E00263D`). The PC image at `6E00263E` decodes to 1024 × 1024. Every channel, including alpha, was zero across each rectangle below. This rules out reusing the same UVs. It does not rule out similar art packed elsewhere.

| Sprite / shape / bitmap | Top left in pixels | Source size | Use |
| --- | --- | --- | --- |
| 332 / 331 / 150 | 575, 339 | 46 × 20 | Backing stretched to about 140 px |
| 334 / 333 / 148 | 1006, 135 | 16 × 16 | Fixed detail |
| 338 / 337 / 149 | 1007, 268 | 11 × 15 | Optional online badge |

## Suggested first implementation

1. Keep `CoopLink::nameTagsPublish` for teammate names, head positions, occlusion, menu gating and 30–40 m fade. Keep the existing camera and aspect-ratio handling in `Host/Overlay/NameTagPlace` until the HUD projection matches it. Use a stable per-peer ID such as `coop_tag_2` independent of display name and array order.
2. Prototype one FIRe clip per peer in the PC HUD with the PC font, shadow and new vector decoration. Use plain text for player input. Skip the score and online badge. Keep the peer list separate from the zombie references in `Hud::tags_`. Apply the existing fade once and remove the overlay draw only when the HUD owns the tag.
3. Clear clips on disconnect and HUD replacement, then recreate from current peers. Check overlapping names, duplicate names, ladders, pause, wide and tall windows and rejoining. The runtime already handles `attachMovie`, `getNextHighestDepth`, `_fireDPSId` and removal. A new symbol or equivalent display-list construction is still needed.
4. For enhancements, reuse that visual component behind the original events, retaining localized score and optional badge. The PC spawner currently supplies an offline identity. Avoid replacing the full PC HUD or bundling Wii U assets.

## Reproducing the trace

The connected Ghidra project contained only the PC binaries. I used a separate headless Ghidra project with `PowerPC:BE:32:default`, `tools/wiiu_rpx_to_elf.py`, the RPL function symbols and `tools/ghidra/WiiuCreateFunctions.java`. The RPL SHA-256 is `d35025f0314414c8fd975bc2bb658fd53be87afaded4df255dac7d6d2b7034a5`. Direct PowerPC branches to the two functions in [gamecode_map.csv](../wiiu/gamecode_map.csv) identify the callers above.

Extract key `44D01C30` with `tools/wiiu_big_list.py` from the Wii U BinCafe archives. For this release the embedded UEF starts at **0x2A8 (680 bytes)**, correcting the older 660-byte note. Pass the bytes starting at UEF to `PYTHONPATH=tools python3 -m zombi.feu <file> --tree --actions`. For PC, read the resource directly with `zombi.feu.Movie` and inspect the atlas with `zombi.texture.parse_tdt` and `to_image`. No live Wii U capture was used.
