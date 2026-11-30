# Sweep and prune (SnP): the broadphase of the collision objects and the characters

LyN's own broadphase for the COB and the DYN, not MOTION's k-d tree ([motion_library.md](motion_library.md) 8.3). The DYN's collision pass (`0x7B8F60`, [physics.md](physics.md) 2.3) does not look the COBs up by a box: it reads the list of **pairs** of its reference in the SnP manager, in the order the manager's sort made them. This page is the manager's spec; the engine's code is `engine/src/LyN/SweepAndPrune` and is checked against the exe's own code, run under an x86 emulator (`tools/snp_golden.py`, `zd_physics --snp-check`, regress `snp`). Marks: `[V]` read from the exe and proved by the golden, `[I]` inferred.

## 1. The objects

**The manager** (`0x48` bytes; constructor `0xB7ED10`, set-up `0xB7EF30`) [V]. The exe has one, index 0: `0xB7F3C0` makes the list of managers with the literal count 1 and `0xB7F270` sizes manager 0 by `default.cfg`'s `SNP_SizeColmapZDM` (3600 references: 7,200 endpoints; 0x400 only when the variable is missing). It holds:

| offset | what |
|---|---|
| +0x00 / +0x04 | the list of **suspended** references (pointer, count) |
| +0x0C / +0x10 | the **queue** of references whose box changed (pointer, count) |
| +0x18 | the endpoints in each list (two a reference) |
| +0x1C | the endpoints each list can hold (the size asked, 8 at least, 0xFFFF at most) |
| +0x1E | the number of axes (3) |
| +0x20 | the references by slot (half the endpoints' count of pointers) |
| +0x24 | the pair bits: three a pair, `(n(n−1) >> 6) + 1` times 12 bytes for n slots |
| +0x28, +0x2C, +0x30 | the three axes (x, y, z) |
| +0x40 | 1 for manager 0: its sort every frame (`0xB85950`) is never run |
| +0x44 | the mutex |

**An axis** (`0xC` bytes): the sorted array of endpoints (`0x10` bytes each: the reference, the value, the pointer to the coordinate and the flags), the manager and the axis number.

**An endpoint**'s flags (+0x0C): bit 0 the low end of the box, bit 1 the high end, bit 3 the position is added to the coordinate, bits 30 and 31 the axis. Its value is `(int)((coordinate [+ position on the axis]) × 100.0f)`, truncated as `CVTTSS2SI` does (`0x80000000` when it doesn't fit), then `0x7FFFFFFF` is made `0x7FFFFFFE` and `0x80000000` `0x80000001` (`0xB85F10`).

**A reference** (`0x84` bytes; constructor `0xB7EDE0`):

| offset | what |
|---|---|
| +0x00, +0x04 | the owner and its modifier (the manager never reads them) |
| +0x08 | three floats the box setter copies and nothing reads |
| +0x14, +0x20 | the box's low and high corners, in the body's space (a 0.01 margin each side, `0xB7FB60`); at first −1 and +1 |
| +0x2C to +0x40 | the places of its six endpoints in the three lists (min x, max x, min y, ...) |
| +0x50, +0x5C | the box as it was when the manager last sorted it (the same at first) |
| +0x68 | flags: 1 at creation (never read), 2 queued, 4 suspended, 0x10 sweeps |
| +0x6C, +0x70, +0x74 | its **pairs**: the references it overlaps on all three axes, in the order they were found (pointer, count, capacity) |
| +0x78 | its slot (u16) |
| +0x7C, +0x80 | the position of its body now, and its old position (`0x633B20`): pointers into the object's transforms, read when a value is made (`0xB7FCC0`, `0xB7FC80`) |

## 2. The sort

**A reference's update** (`0xB85C90`). With flag 0x10 the box is swept first (`0xB85430`): per axis the union of the box where the old position put it at the last sort (+0x50, +0x5C plus the old position) and where the current position puts it now, taken back by the current position; the box as it was is kept in +0x50 / +0x5C. Then each axis (`0xB85DA0`): the low end takes its value (`0xB85F10`) and goes **down** the list while its value is below its lower neighbour's (`0xB85B80`); the high end takes its value and goes down the same way, or else up while the neighbour above has a lower value (`0xB85C00`); the low end, when it did not go down, goes up while the neighbour above has a lower value. The sweep is put back (`0xB85380`: +0x14 and +0x20 from +0x50 and +0x5C).

**A swap of two neighbours** (`0xB850E0`) does nothing when they are two ends of one reference (the loops go on past them). A high end below a low end of another reference that goes the other way (the boxes begin to overlap on this axis) sets the pair's bit for the axis (`0xBC1660`); when the three bits are set the pair is made: **each reference pushes the other at the end of its list**, the lower one's list first. A low end going below a high end clears the bit, and a pair that had three bits is taken out of both lists: the first entry that matches is replaced by the list's **last** entry (`0x610DC0`), so a removal reorders the list. The two references' places in the list move by one.

**The pair bits** (`0xBC1660`): the pair of slots (low, high) is number `n·low − (low+1)·low/2 − 1 + (high − low)`; its three bits start at three times that, the second and third bits in the next word when they pass a word's end.

## 3. The queue and the suspended references

**The queue** (`0xB7F990`, `0xB85B00`): a reference is queued once (flag 2; not put in the list when it is suspended) when its box changes or it is made. The flush serves **the first of the list** and takes it out, which puts the **last in its place** (queued 1, 2, 3, 4, 5 are served 1, 5, 4, 3, 2), until the list is empty.

**Suspended references** (`0xB7FA90`, `0xBB66D0` with flag 0): a body that stops applying does not free its reference; it is flagged 4, kept in the lists and the pairs, taken out of the queue and put at the end of the list of suspended ones. `0xBB6C40` makes a reference by taking the **first suspended one** (its positions and owners cleared, queued again) when there is one, else a new one at the first free slot (the last when none is free, the old one leaked) with its endpoints at the end of each list and the values `0x7FFFFFFD` and `0x7FFFFFFE`. The frame frees the first suspended reference while more than ten are kept (`0xB7F900`, `0xBB6BF0`): `0xBB66D0` with flag 1 takes it out of both lists, of every pair (`0xBB6AC0`) and of the three axes (`0xBB68A0`).

## 4. Who owns a reference

A **COB modifier** (class 0x14; `0x6B9FF0` makes its reference, `0x6B9830` makes or suspends it at the object's apply, `0x6B9A50` frees it, `0x6B3CB0` is its box) and a **DYN modifier** (class 0x15; `0x74FE20`, `0x74DA40`, `0x74DE10`, `0x74D4E0`). The box is the body's shape through its transform's axes without the position: a COB's mesh bounds turned (`0xB76AE0`: the eight corners through `0x479230`); a DYN's shapes, each a sphere (`0xB755C0`), a box (`0xB76AE0`) or an ellipsoid (`0xBBA200`), the radius times the transform's largest scale unless the shape's flag 1 is set, merged; a DYN with no shape has ±100.

**The world's list of changed objects** (`0x60CE30`, from every setter of an object's matrix: `0x62F880`, `0x62FA40`, `0x62F250`, `0x62F540`, `0x62FB10`, `OBJ_SetPosition`): an object joins once (its flag 0x80); `0x60FF40` (the frame, and each DYN query) takes each one's modifiers' vt+0x64 in the order they joined (the box update of a COB or a DYN: the box set and queued) and empties the list. A world's load takes its objects out of the list at its end (`0x6A2C40`, `0x610470`).

## 5. What a DYN reads (`0x7B8F60`)

If the DYN has a reference: `0x60FF40`, the flush `0xB85B00`, then its pairs in order. A pair is a candidate when its reference is not suspended, its owner is active (`0x602FE0`), its modifier's object is not the DYN's own, the modifier's apply flag is set, its class is 0x14, its COB type is 0 and its object is not in the DYN's list of objects it doesn't collide with; the father's COB is left alone in the pre-pass and the first iteration. Each candidate goes to `0x7BAD20`.

## 6. Checked against the exe

`tools/snp_golden.py` runs the manager's own functions (`0xB7ED10`, `0xB7EF30`, `0xBB6C40`, `0xB7FCC0`, `0xB7FC80`, `0xB7FB60`, `0xB7F990`, `0xB85B00`, `0xBB66D0`, `0xB7F900`) under Unicorn on invented references (walls, rooms and characters; coordinates on a grid so that many endpoints have equal values; still and moving objects, boxes changed, flushes, suspensions, frees, references made again and trims past ten) and writes, after each change, a hash of the manager's words (the three lists' endpoints, the slots, the queue, the suspended references, each reference's flags, boxes and pairs, the pair bits) and the pairs of some references in order. `zd_physics --snp-check tools/snp_golden.txt` runs the engine's manager on the same operations and compares each hash and each list: 40 scenarios, 4,294 checks (each a state hash or a pair list), 0 differ; the regress case `snp` runs it. Under the emulator the mutexes are one thread's and the allocator is a bump allocator.

Not mirrored, and why: the sort of every frame `0xB85950` with the `0xB858D0` / `0xB853D0` boxes and `0xB85A30`'s insertion sort runs only for a manager whose +0x40 is 0, and the exe's only manager has 1; a second manager (`0xB7F3C0` counts 1) does not exist. The sizes beyond the lists' capacity (the exe writes past its arrays) are not reachable at 3600 references; here the lists grow.

Not traced, [I]: the time at which the exe makes the references of a level's objects (its object loads and initialisations interleave; the engine makes the level's references together, in the scene's object order, then suspends the ones whose object doesn't apply) and the exe's other users of the matrix setters (the list of changed objects is fed from the engine's matrix setter, [deviations.md](../deviations.md) T377).
