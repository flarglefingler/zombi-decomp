# Reflection data (`.reflx`, `.rflxi`)

The gamecode's tuning values (the player's speeds, the torch's battery, the zombies' senses) aren't constants in the DLL. They're fields of reflected classes, filled from resource files at load. Research notes: [player.md](../player.md) uses them throughout.

## Classes and names

- The gamecode registers each class's fields as (name, offset, type). `rabbids::PlayableActor` does so in `FUN_100e88a0`, a function in `Rabbids.win32.f.dll`.
- Names are hashed (`FUN_1000B040`):
  ```
  h = 0
  for each byte c (signed):
      v = (h * 61) ^ (c - 32)   (64-bit)
      h = hi32(v) ^ lo32(v)
  ```
  For example, `rabbids::PlayableActor` hashes to `0x6AFBA810` [V].
- Hashes can be reversed with a dictionary of candidate names: the strings of the DLL and the exe.

## Files

- **`.rflxi`**: a class's defaults, one per class. Example: `rabbids_PlayableActor.rflxi` (`46D02608`, in `Gen_Common_0`).
- **`.reflx`**: an instance's values. Example: `PC_Actor.reflx` (`A8D00068`, in the player kit world `_kit_PC_character`, `Wor_F6000AA9`).

  A `.reflx` holds only some of the fields. The ones it lacks keep the `.rflxi` value [I: `m_Crouch_SpeedFactor`, `HighBeamToggleHoldTime`, `ConsumeSpeedLowBeam` and `OffsetRotations` exist only in the `.rflxi`, and the constructor `0x100D92A0` doesn't set them; the RFXI loader isn't traced].

Both are ordinary resources (header, data, reference table; see [world.md](world.md)). Their data is a tree of nodes, all little-endian:

```
"KUHC"  u32 0  u32 rootSize (bit 31 set)  u32 rootCount
node:  u32 nameHash  u8 type  u8 flags  u16 0x20  u32 size
       (flags: 0x08 a root class, 0x04 a field, 0x10 an array)
  size bit 31 clear: a value, `size` bytes follow
  size bit 31 set:   a container, u32 childCount, then (size & 0x7FFFFFFF) bytes:
     flags & 0x10:   an array: u32 ?, u32 capacity, u8 ?, u32 count (13 bytes), then
                     `count` packed elements (childCount 0) or child nodes
     otherwise:      a struct (a class, or a base class nested first) of childCount nodes
```

Types (the node's first byte after the hash; read together as a u16 they show as `0x410`, `0x430`… with the field flag `0x04`):

| Type (the byte) | Value |
|---|---|
| `0x00` | bool |
| `0x02` | u8 |
| `0x05` / `0x06` | i32 / u32 |
| `0x10` | f32 |
| `0x20` | a struct (a class) |
| `0x28` | an object key |
| `0x30`, `0x48` | vec3 |
| `0x31` | a `.crv` key |
| `0x33`, `0x34` | strings: u32 code-unit count, then bytes or UTF-16LE units (including the terminating zero); packed `0x34` arrays repeat this variable-length record, as in `Mng_Player.reflx`'s name tables |
| `0x35` | vec4 |

Keys are also in the resource's reference table (flags `0x10000001`, role = the value's byte offset). An instance file can carry hashes its class no longer registers (111 in `PC_Actor.reflx`); they're absent from the `.rflxi` and presumably ignored.

A class's base classes nest first. `PC_Actor.reflx` opens `rabbids::PlayableActor { rabbids::Actor { rabbids::Entity { rabbids::AIBasic { rabbids::AIRoot { ai::Model } } } … } … }`, and each level holds its own fields [V, decoded].
