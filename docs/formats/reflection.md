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
"KUHC"  u32 ?  u32 rootSize (bit 31 set)  u32 rootCount
node:  u32 nameHash  u16 type  u16 flags  u32 size
  size bit 31 clear: a value, `size` bytes follow
  size bit 31 set:   a container, u32 childCount, then (size & 0x7FFFFFFF) bytes:
     type & 0x1000:  an array: u32 ?, u32 capacity, u8 ?, u32 count (13 bytes), then
                     `count` packed elements (childCount 0) or child nodes
     otherwise:      a struct (a class, or a base class nested first) of childCount nodes
```

Types seen (the low bits; `0x400` marks a value):

| Type | Value |
|---|---|
| `0x410` | f32 |
| `0x430`, `0x448` | vec3 (3 × f32) |
| `0x431` | a resource key (u32); the reference table lists it when it's a reference (a `.crv` curve, for example) |
| `0x428` | a key or id (u32) |
| `0x404`, `0x405` | integers (u32 / i32) |
| `0x400` | a byte or bool |
| `0x020`, `0x820` | a class (struct) |

A class's base classes nest first. `PC_Actor.reflx` opens `rabbids::PlayableActor { rabbids::Actor { rabbids::Entity { rabbids::AIBasic { rabbids::AIRoot { ai::Model } } } … } … }`, and each level holds its own fields [V, decoded].
