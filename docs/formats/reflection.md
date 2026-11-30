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

  A `.reflx` holds only some of the fields. The ones it lacks keep the `.rflxi` value [V `0xBB14C0`, traced 2026-11-30 (see "How the engine applies them" below): the engine reads the class's defaults into the new instance first (`0x61FCC0`, field mask 1) and the instance's data over them (`0x704790`, mask `0xFF`), each by walking the nodes the file has, so a field a file lacks is not written; `m_Crouch_SpeedFactor`, `HighBeamToggleHoldTime`, `ConsumeSpeedLowBeam` and `OffsetRotations` exist only in the `.rflxi`, and the constructor `0x100D92A0` doesn't set them].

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

Keys are also in the resource's reference table (flags `0x10000001`, role = the value's byte offset). An instance file can carry hashes its class no longer registers (111 in `PC_Actor.reflx`); they're absent from the `.rflxi` and are skipped [V `0xBB14C0`: a node whose hash is no registered field is skipped over (`0xBB3730`), the read goes on; with a log context the engine says `UnknownDataRef`, a base-class node the class does not register `UnknownParentClass`, a struct of an unregistered class `UnknownClass`].

A class's base classes nest first. `PC_Actor.reflx` opens `rabbids::PlayableActor { rabbids::Actor { rabbids::Entity { rabbids::AIBasic { rabbids::AIRoot { ai::Model } } } … } … }`, and each level holds its own fields [V, decoded].

## How the engine applies them [V, traced 2026-11-30 from ZOMBI.exe]

- **Making an instance** (the AI modifier's class instance, the registrator's constructor from the DLL, `ai::Model` registered at `0x1000BCD0` with its size, constructor and destructor): the class's defaults first, `0x61FCC0`: the `.rflxi` of the class (`0x61FE10(class key)`) through the instance's reflective reader (vt+`0x28`) with the **field mask 1**; then the instance's own data, `0x704790(instance, 1)` (called by the modifier's init `0x7032B0`, which is also its re-init): the stored `.reflx` buffer (the modifier's `+0x4C`, rewound) read with the mask **`0xFF`**, then the instance's vt+`0x34`.
- **The reader `0xBB14C0`** (one struct): it walks the nodes **the file has** (`for each child of the node`), takes each only when its field mask passes (`mask == 0 && flags & 1`, or `mask & flags`; the mask is `(attributes >> 5) & 0xFF` of the node's `u16` attributes), finds the registered field by hash (a base-class node: the registered parent class's reader; a field: its type's reader) and writes it in place. A field the file lacks is therefore not touched: it keeps what the constructor and the defaults gave it. Unknown hashes and unregistered classes are skipped. **Every node of the 8,415 `.reflx` and `.rflxi` files of the data has the attributes `0x20` (mask 1: 424,430 nodes)**, so the mask passes for the defaults (flags 1) and for the instance (flags `0xFF`) alike: the distinction costs nothing here.
- **Arrays `0xBB2570`**: the stored count (`arraySize`) is compared with the vector's current size. **Equal: the elements are read in place**, so an element keeps, field by field, what the defaults gave the same index. **Different: every existing element is destroyed, the storage is replaced by zeroed memory of the new size, each element is default-constructed (the registered class's constructor, not the defaults' element) and then read**; so with a different count an instance's element is its file's fields over the constructor's values only. Packed arrays (keys, integers) are read whole. All 80 arrays of structs that an instance and its class's defaults both have in the data (8,034 instances) have the same count, so the two cases never differ in the shipped game (`Rabbids/Reflection`'s `View::element` takes the defaults' element at the same index, which is the equal-count case).
- **The re-init `0x7032B0`** (every `WOR_Reinit`, which also ends every level load): after `0x63EBC0` (the modifier's own apply flag), **`0x704790` reads the stored `.reflx` buffer through the same reader again, over the live instance, and `0x7043D0` re-initialises its method stock (`+0x44`: `0x702A60`, then vt+`0x2C(…, 1)`), before the instance's reset (vt+`0x10`)**. So a reflected field the gamecode changed at run time is **back at the file's value** for the reset and the init, except the fields the file lacks (they keep the changed value, because nothing writes them). The save does not go through this buffer: the registered save records have their own stream ([../gameplay/flow/saves.md](../gameplay/flow/saves.md)).
