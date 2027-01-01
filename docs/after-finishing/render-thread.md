# The render thread: a design for one later, clean change

Status: **designed and built 2026-11-30** (steps 1 to 7 of 7.1; section 10 is what was built, what was seen and what is not verified; sections 0 to 9 are the design as traced, corrected where the code since then made a line stale). It follows the rules of [README.md](README.md): the change keeps the output identical where it can and puts the one deliberate difference behind a switch (`ZD_RENDER_THREAD`, [debug_switches.md](../debug_switches.md); [deviations.md](../deviations.md) T377). The exe's side was traced from `ZOMBI.exe` through Ghidra (read only) on the day; every address below was read in the decompiler or the disassembly, and a claim marked **[V]** is what those say. **[I]** is inferred, and **not verified** is a thing the trace did not reach (collected in section 8).

What the exe has that ours has not: the draw runs on its own thread, `K3D_Render`, while the main thread computes the next frame. The picture a thread draws is the one the frame before prepared. The host draws at the end of its own frame on the one thread ([deviations.md](../deviations.md) T363 is the one place this was seen; [marker-sweep.md](marker-sweep.md) M019 and the picture-in-picture are its neighbours).

## 0. What the design says in ten lines

1. The exe always runs threaded: the K3D device is made with the thread flag `+0x3D8` = 1 (`0x45B830` → `0x478140` → vt+0xC `0x4832C0(window, 0, 1)` → `0x4777D0`). It also has a synchronous path for `+0x3D8` = 0, which no shipped run takes (section 1.9).
2. Three Win32 objects carry the whole hand-over: a recursive mutex (`device+0x1334`), an auto-reset event "K3D_StartJob" (`+0x134C`) and one "K3D_FinishJob" (`+0x1350`). The main thread takes the mutex, swaps two buffers, signals Start, and releases it; the render thread waits for Start, takes the mutex for the whole draw, signals Finish and releases it.
3. **Frame N + 1 starts by handing over the data frame N prepared**, then runs its update while the thread draws N. At the end of N + 1 it prepares, then waits for Finish. The draw is therefore one frame of simulation behind in time, with the same content.
4. The main thread **may not touch the renderer's data while the thread draws**, and the exe enforces it by a rule in the mutators: a K3D change made without the device lock does not apply, it queues (`0x47E670`, `0x47E6F0`, `0x47EAF0`, `0x63E620`, `0x756370`, `0x76D3E0` test a thread-local lock depth) and the queue is applied inside the next hand-over, with the thread idle.
5. The state that is double-buffered by pointer swap: the view items (ten records of `0x2D0` bytes, `+0x12F4` and `+0x12F8`), ten command queues (five slots by two buffers, index `+0x12F0`). The rest is the queue-and-flush discipline of 4, plus a few unprotected globals (section 1.8).
6. The render thread does **more than draw**: it steps the K3D items (particles, effects, trails, flares, sprite generators: `0x48D630`), advances FIRe's players (`0x62A9A0`), runs the command queues and makes the render requests' targets. Those read the **next** frame's `dt` and clock, which `0x469930` has already set when the exchange happens.
7. Our design splits our frame at the same seam: the update half and the submit half (the exe's `0x63BC00` body), a `FrameSubmission` between them, and the encode on a thread. The host's `ZD_RENDER_THREAD=0` is the current order (the exe's own `+0x3D8` = 0 order), and stays the headless default, so every baseline stays identical.
8. A third mode, `inline`, runs the threaded order on one thread (the submit half rotated to the next frame's start, no concurrency). It is the oracle of the thread: threaded and `inline` must give the same pixels bit for bit, and they differ from the first mode only by named, listed effects (section 4.3).
9. Our particle, FIRe and K3D-item steps stay on the main thread inside the hand-over. The exe's overlap of them with the main thread has no defined order (the shared random generators, section 1.8), and nothing can be compared against a race.
10. The order of the work in section 5: the object pass (M007) first, then the boundary (steps 1 to 4), then the queued renderer items written against it (M016, M019, M020), then the thread (steps 5 to 8). M023 and the second backend do not depend on it.

## 1. The exe

### 1.1 The objects

All offsets are the K3D device's (`DAT_00D93CB0` and `DAT_00D93CA0`, the same object, made by `0x477BA0`, which also makes the two thread-local slots below). The device's constructor is `0x475BE0` (vtable `0xC696F8`, then `0xC69B08` for the derived class `0x4813D0`).

| What | Where | Made at | Notes |
|---|---|---|---|
| Device mutex | `+0x1334` (`[0x4CD]`) | `0x475BE0` (`CreateMutexA(NULL, FALSE, NULL)`) | A Win32 mutex: recursive for its owner. Held by the render thread for a whole draw; the main thread's "device lock" is the same handle. |
| Second mutex | `+0x1338` (`[0x4CE]`) | `0x475BE0` | Guards only the pending flag in `0x480BE0` (the wait). |
| Start event | `+0x134C` | `0x4777D0` (`0x475610("K3D_StartJob", 0)`) | `CreateEventA(NULL, bManualReset = 0, FALSE, NULL)`: auto-reset, the name is only a label. |
| Finish event | `+0x1350` | `0x4777D0` ("K3D_FinishJob") | Same. |
| Suspend event | `+0x1354` | `0x4777D0` ("K3D_Suspend") | Made and closed (`0x476930`); nothing signals or waits on it in the code scanned (section 8). |
| Thread | `+0x133C` | first hand-over, `0x480690` → `0x475A40` | `CreateThread` suspended, stack `0x40000`, ideal processor `DAT_00D3015C` (1 in the image), normal priority, start routine `0x47F3F0`, name "K3D_Render" (`0xC699AC`), then `ResumeThread`. Object: `+0` the address `0xD93E24`, `+4` the stop flag, `+8` the handle, `+0xC` the id. |
| Pending flag | `+0x1348` | set by `0x480690` when it signals Start; cleared by `0x480BE0` | "A draw was started and Finish is not yet consumed". |
| Idle flag | `+0x1358` | the thread loop | 1 while the thread waits for Start; read by nothing in the ranges scanned. |
| Window index, kind | `+0x1340`, `+0x1344` | `0x480690` (its two arguments; every caller passes 0, 0) | `+0x1344 == 0` is the "main frame": `0x47FD00` runs FIRe's step (`0x4C1050`) and some of its passes only then. |
| View items | `+0x12F4` (front, drawn), `+0x12F8` (back, filled): two blocks of `0x1C20` bytes = 10 items of `0x2D0` | `0x4777D0` | Swapped by pointer in `0x480690`. |
| Item counts | `+0x1300` (front), `+0x1304` (back) | | `0x480480` adds one (at most 10); `0x480690` copies back to front and zeroes back. |
| Command queues | `+0x12C8 + (slot * 2 + buffer) * 4`: slots 0 to 3 a view's, slot 4 the global; two buffers each | `0x4777D0` (`0xB60200`) | The slot is `DAT_00D30210` (4 at start; `0x477B70` sets it: `0x63C260` puts a view's index there while it submits that view, then 4). The buffer is `+0x12F0` (`0x477B80` flips it, only when `+0x3D8` is set). Push: `0x477AF0` → `0xB60BA0` (a growable byte buffer of records; each record's first word is a reference-counted target, size at `+10`). Run: `0x477AB0(slot)` → `0xB60B00` (waits the queue's own mutex, calls every record's target at vt+4) then `0xB60E90(0)` clears; with the thread on it reads the buffer that was being written before the flip. |
| Lock depth | thread-local slot `DAT_00D93CB4` | `0x477BA0` (`TlsAlloc`) | `0x480640` (lock) takes the mutex and adds 1; `0x480B60` (unlock) subtracts 1 and releases. The render thread adds 1 around its draw. **It is read** (section 1.5). |
| "Is the render thread" | thread-local slot `DAT_00D93CB8` | `0x477BA0` | The thread sets 1 (`0x47F3F0`); `0x4777D0` sets the main thread's 0. Nothing else reads it in the ranges scanned. |
| First-frame flag | `DAT_00D32714` = 1 in the image | | `0x603290` skips the frame-start hand-over while it is 1 and then sets it 0; nothing else touches it. |
| Armed flag | `DAT_00D93E24` | `0x4804B0` (sets 1, called from `0x601690` before `0x603290`); the thread's start sets 1 | `0x480830` runs the dt-driven updates (`0x48D630`, `0x499180`) only while it is set, and clears it at the draw's end: **once per main frame**, whatever the number of draws. |
| World mutex | `world+0x40B4` | `0x604060` | `0x63BC00`'s own guard; `0x6208B0` takes it by `0x63C5F0` / `0x63C610`. |
| World gate | `world+0x4178` | `0x604060` writes 0 | While it is 1, `0x63BC00` hands nothing over: written 1 by the Bink video code (`0x6AD7F0` when a video opens with flag `0x10` and `DAT_00D93F54+0x2F34` is set; `0x6AD8C0`, `0x6AE930`, `0x6AED50`, `0x6AF890`, `0x6AFA10`, `0x6AFC30`) and 0 by `0x6AE0D0` (the per-frame sweep of finished videos, `0x603290`), `0x6AF710`, `0x6AE930` [V]. What a gated frame draws is section 3. |

### 1.2 The frame, with the thread

`0x45BCD0` is the main loop: pump the window's messages (`PeekMessageA`), `GetWindowRect`, `0x601690`, the exit test. There is no sleep and no limiter on the main thread; pacing is the render thread's `Present` (the swap interval of the profile, `DAT_00D9D3EC`, [formats/engine_options.md](../formats/engine_options.md)) and the wait for Finish.

`0x601690` → `0x603A60` (the message queue `0x608520`), `0x4804B0` (arm), then the world's frame `0x603290`. Its order for frame **N + 1**, the parts that matter:

| # | Where | What |
|---|---|---|
| 1 | `0x469930` | TIME: dt from the wall clock (capped), the global clock `DAT_00D93A58` advances. First thing; **before the hand-over**. |
| 2 | `0x608520`, `0x462B70`, `0x464E40`, `0x6249D0`, `0xB84FA0`, the pause calls | Events, input, universe. |
| 3 | `0x63BC00(0, 1)`, unless `DAT_00D32714` (the first frame) | **The hand-over of frame N's data** (1.3). |
| 4 | `0x6056B0(2)`, the object pass `0x601010`, `0x601280`, events 6 and 3, `0x610BE0`, the physics `0x647E00`, event 1, event 4, the world's other steps | The update. The thread draws N meanwhile. |
| 5 | `0x63B910` (`0x463400`, `0x6A6920`, `0x63B9C0`, a pass over the worlds' objects `0x6A2270`, `0x463950`) | **The preparation** of N + 1's data: the visible objects' modifiers' vt+0x3C, the user manager's events `0x800000` and `0x1000000`. |
| 6 | `0x60F340`: if the loader is busy, `0x63B130` (a `Sleep(0)`) | The loader's yield. |
| 7 | `0x480BE0`, then `0x469910(wait)` | **Wait for Finish**: if the pending flag is set, take `+0x1338`, wait on the Finish event (INFINITE), clear the flag, release; the time waited is stored (`DAT_00D93A80`; read by `0x4698B0` in `0x62AA90`). |
| 8 | `0x620E00`, `0x5B32C0`, **`0x480640`** | Then a locked section of the main thread: `0x6014C0` (the deletion queue: **mirrored 2026-11-30**, M007, `Objects::deletionRun`, [deviations.md](../deviations.md) T27), the world's deferred render-bit recomputes (`world+0x4198`, count `+0x419C`: `0x632D10` on each object, then the list emptied: not deletes), `0x47E450`, `0x60E690` (the loader's step), **`0x480B60`**. The thread is idle here (7 waited for it), so the deletion queue runs with no draw in progress. |
| 9 | the deferred pauses `+0x7608` / `+0x760C`, the reinit `+0x7600` (`0x601880`), `0x463B00` | The world's frame end. |

At the first frame the hand-over of step 3 is skipped (`DAT_00D32714` = 1), and step 5 still prepares; frame 2's start hands frame 1 over. **The first frame is drawn during frame 2's update** [V].

### 1.3 The hand-over, `0x63BC00` (thiscall on the world manager)

In order: wait on the world mutex (`+0x40B4`); the user manager's event `0x8000` (vt+0x48, `0x463640`); `0x63BB80` (the list of the four CAM views whose flag `0x80` is clear, to `world+0x8730`, ended by -1); **if `+0x3D8` is 0 the preparation `0x63B910` runs here (the synchronous path)**; then, when the gate `+0x4178` is 0:

1. `0x480BE0`: wait for the draw before to be finished (a no-op in the usual case: step 7 of 1.2 has done it).
2. `0x610AE0`: **the object-change flush**: `0x480640`, wait on `world+0x4848`, for each queued object (`+0x6C` flags) `0x63DB30` and `0x63E1E0` (the modifiers take their changes: matrices, lights, visibility), clear, `0x480B60`.
3. `0x603960`: lock; `0xB60B00` on the world's own queue (`world+0x7BF8`); unlock; clear it.
4. `0x63BD40(0, 0)`: for each of the four CAM views (`0x615560(i)`) whose flag `0x80` is clear, `0x63C260(view, 0, i, i)`: `0x477B70(i)` (the command slot), the world's event 5 with a view record (`0x6056B0(5, ...)`: the listeners that submit per-view commands), `0x607270` (**the view's render parameters evaluated for this item**, `0x6A6940`, with the view's data copied in by `0x63C4E0`), the view's own set-up (`0x4766D0`, or for views with flags `0x800` / `0x1000` the picture-in-picture rectangle set-up), then, for a view whose flag `0x20` is clear (the first such view takes them all), the world's pending **render requests** (`world+0x7C10`, `0x11C` bytes each, count `+0x8728`, `0x63BEF0`: each becomes an item with bits 0 and 4 set, a capture from its own position, or for request type 4 a plane's reflection [I]), the count then zeroed, `0x480480` (the item joins the back array; at most 10), `0x477B70(4)`.
5. **`0x480690(0, 0)`** (thiscall on the device): the exchange itself (1.4).
6. `0x5B32C0` (a frame-stamped resource list), the user manager's event `0x10000` (vt+0x4C, `0x463B90`), **`0x4AAF70(dt)`** (the STR store's timed entries count down), release the world mutex.

### 1.4 The exchange, `0x480690`

With `+0x3D8` set: create the thread if `+0x133C` is 0; **wait on the device mutex**; add 1 to the lock depth; `0x477B80` flips the command buffer index; store the two arguments; `front count = back count`, `back count = 0`; swap the item arrays; call the device's **vt+0x18 (`0x4830D0`)** with the window index: it returns 0 if the window is gone (then the front count is zeroed and nothing is drawn), and otherwise resizes first (below); on success set the pending flag and **signal Start**; subtract 1 from the lock depth, **release the mutex**.

`0x4830D0` runs on the main thread inside the exchange, with the render thread idle: it asks `IsWindow`, `0x483D40` the client rectangle, and when the size changed it takes the lock again, resets the device (`0x4ACA10`, `0x482700`, `0x49D3D0`, `0x4C4210`, `0x4B90A0`, a callback `DAT_00DB9300(2, 0, 0)`, the render targets `0x482E00`, ...). **A window resize is applied in the hand-over, never during a draw** [V].

With `+0x3D8` = 0 (1.9): no thread, no mutex, no flip; `DAT_00DB92F0 = DAT_00DB92F4` (the profiler slot), `0x480830` is called at once, in line.

### 1.5 The rule that keeps the main thread out: the lock depth

The thread-local depth (`DAT_00D93CB4`) is not bookkeeping: with the thread on, **six K3D mutators test it and queue instead of applying when it is 0**:

| Function | What it does without the lock (depth 0) | With the lock |
|---|---|---|
| `0x47E670`, `0x47EAF0` (vtables `0xC69920`, `0xC6992C`; the visual manager's add and remove) | Records the item in a deferred array (`+0x10`, 8-byte entries, the item's slot in `+0x80`) | `0x4A32A0` / `0x4A3880`: applies |
| `0x47E6F0` (the add with flags) | Records `(item, flag, mask)` in `+4` (12-byte entries, slot in `+0x7C`) | `0x4A3310`, `0x47E180` |
| `0x63E620` (an object's flags change) | Queues a command (kind `0x20`, size `0xC`) with `0x603200` → `0xB60BA0` [I: the world's queue `world+0x7BF8` that `0x603960` runs] | Applies to `+0x14`, `0x632D10` |
| `0x756370`, `0x76D3E0` (modifiers' visual refresh) | Sets the object's change bit `0x80` in `+0x6C` and queues it (`0x60CEB0`) for the next `0x610AE0` | Calls the modifier's vt+0xC at once |

So **the gamecode's and the engine's calls from the update never change K3D state while the thread may draw**: they queue, and the queues are applied in `0x610AE0` / `0x603960` / the deferred arrays' flush inside the hand-over, at the one moment nothing draws [V that the six test the depth; I that the deferred arrays are flushed there, not traced: the flush function of `+4` / `+0x10` was not read]. Every other K3D change is made under the lock itself: the sites of `0x480640` / `0x480B60` are the world's reinit and teardown (`0x601880`, `0x601CF0`, `0x6028F0`, `0x60D330`, `0x60EC90`), the destruction of an object (`0x6A23C0`), the device's resize (`0x4830D0`), the K3D asset code (`0x483..`, `0x4B78F0`, `0x4C2850`, `0x4DA1A0`) and `0xBC1D10` / `0xBC1F10` (the boot sequence). **A main-thread lock waits out the draw in progress** (the thread holds the same mutex): the main thread is stopped, not the thread.

### 1.6 What the thread does, `0x47F3F0` and `0x480830`

The loop: initialise (the TLS flag, a profiler context `0xB68740`, `DAT_00D93E24` = 1), set the idle flag, **wait on Start**, clear the idle flag; then, until the stop flag or the process's exit flag (`DAT_00D9CCB2`, `0x5FE9D0`) is set: take the device mutex, lock depth + 1, `0x480830`, **signal Finish**, lock depth - 1, release the mutex, store the draw's time (`0x4698F0`), set the idle flag, wait on Start again. At the end `0x5A3810(1)`.

`0x480830` (the draw):

1. `0x620850(0)`; if it says no, `0x4BE980` (a per-draw toggle of a render-state word).
2. **`0x477AB0(4)`: the global command queue** runs first.
3. **If `DAT_00D93E24` is set** (once per main frame): `0x48D630` steps the K3D items (the update list: particle systems, effects, trails, lens flares, shape sprite generators; each at vt+0x5C = `0x538420` for a particle system, [formats/vfx.md](../formats/vfx.md)) with **`DAT_00D93A64`, the dt of whatever frame the main thread is in**; `0x499180` adds it to a render-side double clock; the profiler marks.
4. `0x4804C0`: the callbacks registered with the device (`+0x131C`, 16 bytes each, `0x478FD0` adds one) run with the flag.
5. vt+0x2C (`0x482BB0`): begin: the clear of the uncovered screen (`0x4828E0`), `0x476DD0` (the draw counter `+0x344`, **the shader clock `+0x340 += DAT_00D93A64`**, `0x476640`), `0x5A9730`.
6. For each front item with bit 0 set (the render requests), `0x4B60A0` makes or resizes its render target ("RenderTargetID_Viewpoint") when the size or kind changed.
7. For each front item i: **`0x477AB0(i)` (its view's command queue)**, then `0x4802C0` (an item with bit 0 clear: a view of the CAM manager, the picture in picture's included; set-up `0x4B5FB0`, `0x47FD00` the scene and its post chain, which, **for the main frame only, ends with `0x4C1050`: FIRe's players advance by the dt in microseconds (`0x62A9A0`) and draw (`0x62A6D0`)**, then the 2D flush `0x47F5E0`) or, with bit 0 set, `0x480100` (a render request: a capture, six faces for kind 3).
8. vt+0x30 (`0x482C80`): end (`0x476E50`, the viewport reset `0x481730`). `DAT_00D93E24` = 0.
9. vt+0x24 (`0x482830`): **if a capture was asked (`+0x334`), `0x483E20` reads the back buffer and calls the callback; then, unless the device is in its no-present mode (`+0x2A0`), `0x5A3810(0)` → `0x5A25C0` → the D3D9 device's `Present` (vt+0x44), then `ValidateRect`.**
10. The front count is zeroed (the last store of `0x480830`).

The present is therefore **inside the mutex hold and before Finish**: the main thread's next lock or wait is paced by the swap interval.

### 1.7 What is double-buffered, and how

| State | Mechanism | Where it is made / read |
|---|---|---|
| The views: matrices, focal, viewport, flags, render parameters' block | **Copied into the item at the hand-over** (`0x63C260`, `0x607270`, `0x63C4E0`); the thread reads the item, never the CAM view | The gamecode's live CAM views (`CAM_ViewMatrixSet`, `0x64A4C0`, set at the end of the preparation by `0x102E0C10`) are the main thread's; this is why T363's picture-in-picture plan is the camera of the block as the frame began |
| The item array | Two blocks swapped by pointer | `0x480690` |
| The command queues (materials and their animations, MATANIM_*, MAT_ActivateMaterialMask, the PAR flags `0x490C60`, the texture projectors' commands (gore.md 6.3), the TRG_* natives: the ~60 callers of `0x477AF0`) | Two buffers, flipped at the exchange, read by the thread the frame after | `0x477AF0` / `0x477AB0` |
| The object changes (matrices, visibility, lights, the modifiers' visual state) | The change bits of `+0x6C` and the queue `world+0x483C` (count `+0x4840`), applied under the lock | `0x610AE0` |
| The world's own queue | `world+0x7BF8` | `0x603960` (run under the lock) |
| The deferred K3D registrations | The arrays of 1.5 | `0x47E670`, `0x47E6F0`, `0x47EAF0` |
| The render parameters (post-process blocks, fades) | Evaluated at the hand-over into the item, at the clock of that moment | `0x607270` → `0x6A6940` |
| The particle and effect buffers | Owned by the thread: the update list's step (`0x48D630`) writes them at the draw's start and the draw reads them; the main thread reaches them only through the command queue (the PAR flags, `0x490C60` → `0x477AF0`) or the deferred registration; no copy [V the step and the queue, I that nothing else reads them] | `0x48D630`, [formats/vfx.md](../formats/vfx.md) |
| The picture in picture and the other views | Items of the same array, drawn in the same pass one after another, from the same submission | `0x63BD40` / `0x480830` |
| The overlay and the STR text | **Not double-buffered**: the STR store's entries are read by the draw (`0x47F5E0`...) while `0x4AAF70` counts them down on the main thread right after the exchange; the exe's "drawn once more" flag (T304) is what keeps a timed entry from vanishing mid-draw [I] | `0x4AAF70`, [formats/video.md](../formats/video.md) |

The "constant uploads" of a D3D9 renderer are made by the thread itself while it draws (`0x4C4210`, the pass code); nothing in the main thread's code writes them. The device (D3D9) is used by the render thread, and by the main thread only inside the lock sites [I: from the lock sites; whether the device is created `D3DCREATE_MULTITHREADED` was not read].

### 1.8 What the thread reads and the main thread writes without a lock (the exe's races)

Not a race: **dt and the clocks**. `0x469930` sets `DAT_00D93A64` and `DAT_00D93A58` before the exchange of frame N + 1 and the main thread does not run it again until step 7 has waited for the draw's Finish, so the draw of N reads one steady dt (N + 1's: `0x476DD0`, `0x48D630`, `0x499180`, `0x4C1050`, `0x476E50`). What is left unguarded in the code read: **FIRe's players**: `HudElement::update` (the DLL, `0x10125740`, in the pass) sets movie values while the thread advances and draws the same players (FIRe's own critical section `0xAB9200` serialises the access, [formats/fire.md](../formats/fire.md): the order is the race's); **the shared random generators** (the 17-bit generator, the four-lane generator and the 2,048-float table with its cursor, [formats/vfx.md](../formats/vfx.md)): the particle step runs on the thread (item 3 of 1.6), while the main thread's sound, sprites and post chain draw from the same sources ("a particle's numbers depend on every draw made before it"), so **the retail's interleaving of those draws is not defined by the code**; the STR store (above), counted down by `0x4AAF70` on the main thread right after the exchange while the thread starts reading it.

These are why the exe's pictures are not reproducible bit for bit between runs of the same input, and why our oracle cannot be "the exe's threaded run" (section 4).

### 1.9 The exe's synchronous mode, and the "render now"

**`+0x3D8` = 0** (the path no run takes: the one caller passes 1 [V]): `0x603290` skips the hand-over at its start; its end calls `0x63BC00(0, 1)` instead of `0x63B910`: `0x63BC00` runs the preparation itself, then the flush `0x610AE0`, `0x603960`, the views `0x63BD40` and the exchange, which **draws in line** (`0x480830`), then `0x4AAF70`. So the sync order is: update, preparation, flush, views' render parameters at the frame's own clock, draw, STR count: **the order our host has now**, which is [I] the reason `LyN::Camera::viewsSubmit` was needed for the plan's icons (T363).

**`0x6208B0` ("render now")**: lock the world mutex, `0x469930` (a new dt), `0x6B05F0`, `0x620E00`, `0x63BD40(0, 0)`, `0x480690(0, 0)`, **`0x480BE0` (wait for Finish)**, release. A hand-over that the caller waits for, `DAT_00D93E24` not armed (no dt-driven step, no FIRe step: the draw does not advance time). Callers: `0x6A23C0` (an object's destruction, from the world's teardown, `0x60E810` and the level swap `0x610FD0`: with the lock released around the call, every 300 objects while the loader is busy `0x60F340`, and once at the end if none came) and `0x4DA1A0` (a vtable method at `0xC6C808`, when its argument is set). It is what draws the loading screens while the main thread is inside a long loop.

## 2. Our frame, and what would change

### 2.1 The order today (the host is the sync order)

| Our code | The exe's counterpart | Half |
|---|---|---|
| `Platform::run`'s `frame()` (`Host/Platform/MacOS/App.mm`): `nextDrawable`, SDL events, input, `handler.update(dt)`, `handler.render(commandBuffer, pass, w, h)`, `presentDrawable`, `commit` | the loop `0x45BCD0`; the present `0x482830` | host |
| `PlayerSession::frameRun` (`Host/Tools/Play/PlayerSession.cpp`): `LyN::Time::frame(dt)`, `LyN::Camera::viewsSubmit()`, `objects_.pass`, `endFrame`, motion, queries, callbacks | `0x469930`, step 3 of 1.2 (T363's view copy), step 4 | update |
| `objects_.prepare()` | `0x63B910` | update (step 5) |
| `LyN::Strings::system().tick(dt)` | `0x4AAF70` | **submit** (after the exchange in the exe) |
| `renderParams_.viewUpdate(0..)` | `0x63BD40` → `0x607270` → `0x6A6940` | **submit** |
| `objects_.flush()` | `0x610AE0` | **submit** |
| `objects_.renderUpdate(dt, ...)` | the update list `0x48D630` (thread) | **thread** |
| `slibAi_.update()`; FIRe's `feedPointer`, `advance(dt)` | the SLib AI step; `0x62A9A0` (thread) | main / **thread** |
| `objects_.worldFrameEnd()`, `loading_.frameEnd()` | step 9 | update |
| `Viewer::update` (`Host/App/Viewer.cpp`) after the session's frame: the `renderer_.set*` calls, `particles_.placeObjects` / `prepare` / `update`, `renderer_.advance(dt)`, the sound | the submit's reads of K3D and the thread's clocks | **submit** |
| `Viewer::render` → `Renderer::encode` (`Host/Render/Metal/Renderer.mm`) | `0x480830` | **thread** |

The frame is already "update half, then render half" in one function. The seam is after `objects_.prepare()`; everything marked submit and thread follows it.

### 2.2 The split and its files

* `PlayerSession::frameRun` becomes `frameUpdate` (up to `objects_.prepare()` and the frame's end) and `frameSubmit` (the submit rows of the table). In the first mode they run back to back, which is the same code in the same order. [The file says its functions are kept whole to hold the object code of the exe's order; the split is a proven-by-render change, not a fingerprint one.]
* `Viewer::update` (`Host/App/Viewer.cpp`) stops calling `renderer_.set*`; it fills a **`FrameSubmission`** (a new header beside `Host/Render/Renderer.h`, backend-neutral plain data): the main camera, the size, the display gamma, the view masks, the lights, visuals, particle items, trails, effects, sprite packs, event video frames, texture projectors, the render parameters' view, the placements, FIRe's players and displays, the boot image, the overlay's text, the capture request.
* `Renderer` (`Host/Render/Renderer.h`, `Host/Render/Metal/Renderer.mm`, `RendererImpl.h`, `Scene.cpp`, `VisualItems.mm`, `Lights.mm`, `Particles.mm`, `Projectors.mm`, `UserInterface.mm`): the `set*` functions become the submission's fields, `encode(const FrameSubmission&, ...)` reads only the submission and what the render side owns. The renderer's own mutable state (the post chain's history, the shadow-map caches, `shFrameStamp`, the lens flare readbacks, the GPU caches) is owned by the render thread only.
* `Host/Render/RenderThread.{h,cpp}` (new, neutral): the thread, the mutex, the two events, `handOver(FrameSubmission&&)`, `waitFinished()`, `lock()` / `unlock()`, `drawAndWait()` (the "render now").
* `Gear` (a new `Thread` module, mirroring the exe's wrappers `0x475610` (event), `0x475A40` (thread), the Win32 mutex): `Event`, `RecursiveMutex`, `Thread`. Names in `docs/names.csv` when built.
* `Host/Platform/MacOS/App.mm` and `Platform.h`: `AppHandler::render` splits into `submit()` (main thread: fills the submission) and `draw(const FrameSubmission&, commandBuffer, pass, w, h)` (render thread). `nextDrawable`, the pass, `presentDrawable` and `commit` move to the render thread (CAMetalLayer's `nextDrawable` may be called from any thread; the SDL event pump stays on the main thread, which macOS needs). `displayPresentationSet` (vsync, size) goes through the hand-over like the exe's resize.
* The headless tools (`Host/Tools/Play/HeadlessRun.cpp`, `HeadlessFrame.cpp`, `PlayerTool.cpp`, and `Viewer.cpp`'s `renderToPng` / `renderSequenceToPngs` users at 1959, 2222, 2242, 2291, 2332, 2343, 2350, 2690, 2714) call `frameUpdate`, `frameSubmit` and `draw` in the first mode's order, one thread: unchanged by construction.
* **Views (2026-11-30, M019, M020).** The later views are already decided from submitted data: a `Renderer::Display` carries the view's rectangle as the CAM view had it (fractions), its camera (the submitted matrix and focal, T363), its masks and its render parameters' `View` (a copy: `RenderParamsManager::viewUpdate` builds it in the update half, with the frame's shared composite list in `View::shared`). The rectangle in pixels and the projection that puts the view in it are pure functions of those and of the display's size (`LyN::Camera::viewRect`, `viewProjection`, `Camera::projection`), evaluated in the encode, as the exe's submit does (`0x63C260`, `0x48CDA0`, `0x48C9F0`); the volumes' registration (`RenderParams::Modifier::prepare` / `applyChanged`) is the update half's, so a thread that draws a submission reads no live manager state for them.
* The things the encode read live, as the design listed them, and what became of each (**built**, 10.2): `setParticles(world*)` and the scene's `ParticleWorld` are not copied (the main thread changes it in the hand-over window only); `setFire(Player*)` and `Display::fire` are walked at the hand-over into `FireRecording`s; the run-time `EffectModifier`s, trails and particle systems are copied by their `set*` call; `setSpritePacks(packs*)` is not copied (the packs change in the hand-over window; the draw's `drawRetire` is the thread's write); `setOverlay` / `setDebugOverlay` take a `prepare` step; the `Assets&` and `Scene&` caches are the loader's lock and `Assets`' own mutex; `sectorStatus()` and `FrameStats` are published by the draw under a mutex (`Viewer::publish`); `prepareVisualItems()` runs under the device lock.

### 2.3 What stays on the main thread, and why (a difference from the exe, to log)

The exe steps the K3D items, advances FIRe's players and runs the command queues on the render thread. We keep them on the main thread, in the hand-over, **before the encode**: `objects_.renderUpdate`, FIRe's `advance` and the queue's work run in `frameSubmit` at the frame's own submit time. Reason: they draw from shared random sources and read a live HUD; the exe's order against the main thread is undefined (1.8), and a defined order is the only thing a regression can hold. What this loses is the overlap of those steps with the update (their cost, CPU-bound by the particle systems: [performance_report.md](../performance_report.md) F-items). It is logged as a deviation (a new T number) when built, [I]. Moving them to the thread later is a separate change that must first give the random sources an owner.

## 3. Cases where retail depends on the thread

| Case | In the exe | In our design |
|---|---|---|
| **The picture against the simulation** | The picture drawn during N + 1's update is frame N's, content and all; it is on the screen about one update later than with the draw at the frame's end: **one frame more of input-to-photon time**. Nothing in the picture is a frame stale relative to its own frame. | Same, in the threaded and `inline` modes. The first mode has the old timing. |
| **The first frame** | Not drawn at its own start (`DAT_00D32714`); shown during frame 2's update [V]. | The submit of frame 1 is skipped as the exe's; the first mode's first frame is drawn at its end as today. |
| **Clocks the draw reads** | The shader clock `+0x340`, the K3D items' step, FIRe's advance and the render-side clock use the dt of frame N + 1. **The render parameters** (`0x6A6940`, the post-process fades) are evaluated at the hand-over with TIME's clock *after* `0x469930` added N + 1's dt. So a fade or particle phase in the drawn frame is one dt ahead of the first mode's. | The threaded and `inline` modes do the same; the first mode keeps the clocks of its own frame. This is the whole difference of 4.3. |
| **Screenshots** | Only the AI native `PHOTO_Take` (`0x654AA0`) asks for a capture: it stores a request on the device (`0x4776B0`: rectangle, flags, callback `0x654B00`, only if none is pending); the thread serves it at the end of its next draw, before the present (`0x482830`), and the callback runs **on the render thread**. Whether the shipped game calls `PHOTO_Take` was not checked (section 8). | The capture request is a field of the submission; the callback is invoked by the render thread, and the main thread learns of it through the next Finish. Our own `P` key capture (`Renderer::captureOutput`) already completes on a Metal handler. |
| **Fades and the fade to black** | A fade is a render parameter; evaluated at the hand-over like the rest. No fade needs the thread. | As above. |
| **Present timing, vsync** | `Present` is in the draw, inside the mutex hold; its interval comes from the profile (`0x45B710`, `DAT_00D9D3EC`; windowed: on or off, full screen: 0, 1 or 2). With vsync the main thread is held by the wait of step 7 and by every lock it takes; without vsync the thread draws as fast as it is handed frames, and the wait costs nothing. | The render thread owns `nextDrawable` and the present; `ZD_RENDER_THREAD`'s mode is independent of the display sync. The main thread waits for Finish at the end of the frame. The GPU's three-deep overlap stays below that. |
| **Resize, full screen** | In the exchange, on the main thread, with the thread idle (`0x4830D0`). | Marshalled through the hand-over: `displayPresentationSet`'s request becomes a field of the submission, applied by the render thread before the draw. |
| **Pause menu** | Nothing stops the thread. `WOR_PauseRender` (`0x6B3420` → `0x6B3310`) sets render-pause bits on the objects and queues change `0x101`; the menu is FIRe's HUD (`HUD_MENU`), drawn by the thread like any HUD. | Nothing special. |
| **Load screens, level swaps** | The world's teardown and reinit hold the device lock (the main thread waits for the draw), and **present now** (`0x6208B0`) every 300 objects while the loader is busy and once at the end: the loading screen is drawn from the main thread's loop, synchronously, without arming the time step. The loader thread (`0x63AE00`) also takes the lock for its K3D work and yields (`0x63B130`). | A level state's commit and `Renderer::setScene` / `prepareSceneResources` run under `RenderThread::lock()`; a `drawAndWait()` is the "render now". The commit is the one place the first mode and the thread differ by a wait. |
| **Full-screen videos** | The Bink code's `world+0x4178` = 1 gates the hand-over off (flag `0x10` videos while `DAT_00D93F54+0x2F34` is set); the frames then come through `0x6208B0` from the video code [I: `0x4DA1A0` is the likely caller, not traced]. The "BinkLyN" thread (`0x6AD7F0`, `0x6AF4A0`) decodes. | The boot videos and cinematics already go through the normal frame (`Renderer::setEventVideoFrames`, `setBootImage`); the gate is an item of step 8 to decide: gate our submit the same way, or leave the videos on the normal path as now (no visible difference expected). |
| **A render target's release** | A modifier's teardown that owns one waits for Finish first (`0x75F8A0` → `0x480BE0`, then the release). | Our CCTV and picture-in-picture targets are the renderer's own: released by the thread. |
| **Shutdown** | `0x45BE40` runs `0x60D330` (the teardown, under the lock: waits for the draw), then K3D's release (`0x476930`): sets the thread's stop flag (`obj+4` = 1), signals Start, `WaitForSingleObject(thread)`, closes the handle and the events. The thread also leaves its loop on the exit flag `DAT_00D9CCB2` and runs `0x5A3810(1)`. | `RenderThread::stop()`: set the flag, signal, join; then the renderer's release. |
| **A window that is gone or minimised** | `0x4830D0` returns 0: the front count is zeroed, no draw, the pending flag is not set. | The submit still runs; the draw is skipped; `waitFinished()` returns at once. |

## 4. Determinism: how the output stays identical

### 4.1 The three modes

| Mode | `ZD_RENDER_THREAD` | Order | Used by |
|---|---|---|---|
| **sync** (`0`) | `0` (unset for a headless run) | update, prepare, flush, render parameters, step, draw, all in `frameRun`'s order today | **every headless run, every regress case, the text baselines, and `--bench`** (the default of those); the window with `ZD_RENDER_THREAD=0`. It is the exe's own `+0x3D8` = 0 path (1.9) [V]. |
| **inline** (`inline`) | `inline` | The exe's threaded order on one thread: `frameSubmit(N)` + the draw run at the start of frame N + 1 (after `LyN::Time::frame`), then the update of N + 1; the last frame's submit and draw run at the end (the "render now") | The comparison oracle for the thread. |
| **threaded** (`1`) | `1` | `inline`'s order, the draw on the render thread | The live window. |

Nothing in sync mode changes by the work: the same functions, in the same order, called from the same places; the proof is the full regress (renders, texts) and `tools/cleanup_output_contract.py check`.

### 4.2 Threaded against inline

The two are the same sequence of function calls on the same data, the thread only moving the encode to another thread; so **their frames must be identical bit for bit**, and a difference is a race in our code. The check: a scripted session (`--play --play-input ...`, a fixed `dt`) run to a window of frames with `renderSequenceToPngs`'s offscreen path in both modes (a threaded offscreen path is step 6), every frame's PNG compared; also the 100-frame `--front-end-play` and a level swap, since the swap is the lock's test. The comparison runs under Metal's validation layer and the thread sanitizer for the CPU side. This is a regress case (`render_thread_inline_eq`): it passes or fails on pixels, no baseline.

### 4.3 Inline against sync: the named differences

They are exactly what the exe's order adds, and each is checkable by a printed value:

1. The render parameters at the hand-over clock (`0x6A6940` after `0x469930` of N + 1): the fades' phase is one dt later (`render_params_nightmare`, `fade_title_airlock` show it).
2. The K3D items' step, FIRe's advance, the shader clock and the render-side clock take N + 1's dt.
3. The STR timed entries count down (`0x4AAF70`) after the exchange in both of the exe's orders; ours runs the count before the encode (T304's "drawn once more" flag covers it). In `inline` the count moves to the submit's end, after the draw is kicked, as the exe's: whether any text shown changes is measured by `str_drawn` and `ui_cursor_menu` before it is believed either way.
4. The first frame is drawn in frame 2.
5. The picture in picture is drawn from the views as they stood at the submit, which is what T363 fakes in the first mode with `viewsSubmit`: in `inline` and threaded the hack is the natural order; in sync it stays (so `minimap_lag` passes in all three).
6. The last frame: after the final update a submit and a draw run (the "render now"); a headless `--screenshot` already renders after its last frame, so in `inline` it is the same picture as sync, except for 1 to 3 evaluated one dt later. **That is why the headless runs stay on sync**: moving them to `inline` is a deliberate baseline change (step 9 of the plan) with a list of the cases that move and why, not a side effect.

### 4.4 What in our headless paths assumes "draw now"

* `Renderer::renderToPng(camera, w, h, path, frames)` and `renderSequenceToPngs(cameras, ..., beforeFrame)` (`Renderer.mm`): `beforeFrame(i)` runs the game's frame, then `encode` draws it at once. Under the first mode they are unchanged. For `inline` they become `frameUpdate(i)`, `submit`, `draw` per entry with the draw of entry i - 1 first, and a last draw: the oracle's driver.
* `Viewer.cpp`'s `playFrame` / `showPlayer` / `tick` lambdas (lines 2100 to 2330) that call `renderer.set*` after each frame: they fill the submission instead.
* `--minimap-lag` (`Host/Tools/Play/HeadlessMinimapLag.cpp`, `tools/check_minimap_lag.py`) measures the icons against the drawn plan in the first mode with the `viewsSubmit` copy: it must pass in all three.
* The text lines that read the renderer after a frame: `HeadlessRun::afterFrame` (`HeadlessFrame.cpp`, the `--render-params` table: reads the render parameters' state after `frameRun` at the frame's own clock), the sector line (`Renderer::sectorStatus`), `--fire-players`. They read sync-order state and stay on sync.
* The exe's own capture is the reference for what a capture shows under the thread: the frame the thread just finished drawing (`0x482830`, before `Present`), not the frame the main thread is computing.

## 5. The queued renderer work, and the order

| Item | What touches the boundary | Order against the thread |
|---|---|---|
| **M007** the object pass, deletion queue, first-load order | The deletion queue `0x6014C0` and the deferred render-bit recomputes are in step 8 of 1.2, after the wait and under the lock: the frame's tail. Callbacks of destroyed objects, the reinit order. | **Before.** It is the frame's update half and independent of rendering; the split should find the tail in its final place. **Done 2026-11-30** ([marker-sweep.md](marker-sweep.md) M007): `PlayerSession::frameRun` runs `deletionRun` after the render's update, SLib's step and FIRe's advance and before the deferred pauses and the reinit, which is where the split will leave it. |
| **M015 / OT-0078** light multipliers, **OT-0492 / T43** projector commands | Both go through the render side's queue in the exe (`0x477AF0`, run by the thread's next `0x477AB0`: a frame later in a threaded run); ours apply at the frame's placements (OT-0078) or at once (OT-0492). With the command queues of 1.1 as the boundary they become the exe's, and are checkable. | **After step 4**: put the queue in the submission; the rows then close with a golden (a blinking light, a projector's frame). **Not done by the thread change** (the queue of `0x477AF0` is not mirrored: the host's calls still apply when the `set*` call or the object flush makes them). |
| **M016** run-time lights, hidden instances and visuals through their render instance | The K3D registration (the deferred arrays of 1.5) is what it mirrors: the exe's run-time objects join K3D by `0x47E670` and their changes by `0x610AE0`. | **Built 2026-11-30 (M016) before the thread**; its items are the submission's (`lightItems`, `visualItems`, `objectPlacements`). |
| **M019** views and the picture in picture | The items array: at most 10, views by index, the render requests, per-view command slots, the render requests' targets made by the thread (`0x4B60A0`). `Renderer::Display` and `setDisplays` become `FrameSubmission::views`. T363's `viewsSubmit` and `displayMatrix` become a plain "the item's matrix". | **Built 2026-11-30 (M019) before the thread**: `Display` is in `FrameSubmission.h`, with its camera, masks, render parameters' view and, now, its players' recordings. |
| **M020** render-parameter groups | The blocks are evaluated at the submit (`0x607270` → `0x6A6940`) for each view's item; only view 0 is today. Their clock is the hand-over's: in `inline` the fix of 4.3 item 1 applies to every view. | **Built 2026-11-30 (M020) before the thread**: `PlayerSession::frameSubmit` evaluates every view's block (the hand-over's clock in the thread's order). |
| **M023** the shader audit | Shaders only. | Independent; any time. |
| **The second backend** (Vulkan, D3D12 or SDL_GPU: [shader-rewrite.md](shader-rewrite.md) 3.4 and 5, roadmap's step 7) | Section 6. | **After step 8**: its natural entry is the neutral half this design makes. |

The recommended sequence is M007; steps 1 to 4 (the boundary, identical output); M015's rows, M016, M019, M020 against the submission; steps 5 to 9; M023 and the backend.

## 6. What a Vulkan (or any second) backend needs from the boundary

**Neutral** (written once, `Host/Render/`): `FrameSubmission` and its member types (plain C++ data, no `id<...>`, no `void*` GPU handles); `RenderThread` (the thread, mutex, events, hand-over, wait, lock, stop; a new `Thread` module of `Gear`); the frame loop's order and the three modes; the capture request and its callback; the resize and vsync request; the overlay's text lines (not a callback into a Metal texture).

**Backend** (a folder beside `Render/Metal/`): `Renderer`'s encode and its owned state; the present surface behind a small interface (`acquire()`, `present(commandBuffer)`, `resize`, `setVsync`), which replaces `Platform::run`'s `nextDrawable` / `presentDrawable` / `commit`, and the `void*` `commandBuffer`, `pass` of `AppHandler::render`; the text renderer for the overlay (`Host/Overlay/MacOS`); `DrawCounters` and `ResourceStats`; frames in flight (Vulkan's per-frame fences and descriptor pools sit under the one frame the thread draws, as Metal's three-deep drawables do now).

The two Metal facts the neutral half must not assume: a `CAMetalLayer` drawable is acquired on the draw's thread and may block there (the thread's wait is the pacing); and Metal tracks the hazards of its resources within a queue, which a Vulkan backend does not: it needs its own barriers and per-frame resources kept alive until the frame's fence, so nothing in the neutral half may lean on Metal's implicit tracking [I].

## 7. The steps, the risks and the retail checks

### 7.1 Steps (each is one commit, each checkable)

1. **The `Thread` module of `Gear`** *(done, 2026-11-30)*: `Event`, `RecursiveMutex`, `Thread`, with a unit-style check of the hand-over (two threads ping-pong 10,000 frames, no lost wake-up, no deadlock at stop). Not used. Check: build, the thread sanitizer run.
2. **`FrameSubmission`** *(done, 2026-11-30)* and `Renderer::submit(FrameSubmission)`: the `set*` functions remain as thin writers into one submission member; `encode` reads from it. Output identical. Check: full regress, `cleanup_output_contract.py check`, the benchmark's draw counters unchanged (`--bench`).
3. **Live reads removed** *(done, 2026-11-30)*: each item of the list at the end of 2.2 becomes a snapshot taken in `submit` or moves its owner (sprite packs). One commit per item with its own render case. Check: the same, plus a ThreadSanitizer-style test that stubs the main data read-only (a debug switch `ZD_SUBMISSION_FREEZE=1` that unmaps or poisons the live structures after the submit and before the draw, in the first mode).
4. **The split** *(done, 2026-11-30)* `frameUpdate` / `frameSubmit` and `AppHandler::submit` / `draw`; the first mode calls them in the old order. Check: full regress identical; the headless frame counts and printed lines identical.
5. **`RenderThread` inline** *(done, 2026-11-30)*: the hand-over object, `inline` mode and its driver for the offscreen tools. New check: `render_thread_inline_eq` is not yet meaningful; the check here is that `inline` reproduces the exe's order (4.3 items 1 to 4) on a fade case.
6. **Threaded** *(done, 2026-11-30)*: the thread runs `draw`; the offscreen threaded driver for the tools. Check: `render_thread_inline_eq`: threaded == inline on a set of scripted sessions, 300 frames each, under the validation layer; the level swap case.
7. **The lock and the query paths** *(done, but see 10, 2026-11-30)*: `lock()` around the level commit, `setScene`, `prepareSceneResources`, the debug setters; `sectorStatus` and `FrameStats` as results of the Finish; the capture and resize requests; the overlay's text snapshot. Check: the same plus a stress run (a swap every 50 frames for 5,000).
8. **The live default** *(decided in 10.4, 2026-11-30)*: the window runs threaded; log the deviation(s) (2.3's stay-on-main, the gate decision for videos); retire T363's "what stays" paragraph (the world is now one frame behind its HUD as the exe's); update [gameplay/minimap.md](../gameplay/minimap.md), the roadmap, `docs/debug_switches.md` (`ZD_RENDER_THREAD`) and `docs/names.csv`.
9. **Optional, the maintainer's decision**: move the headless runs to `inline`, with the list of the render cases that move (4.3) and a stored new baseline. Not part of the change.

### 7.2 Risks

* **Hidden shared state in `Renderer::Impl`** that the main thread reads or writes (`Viewer::status`'s `stats_`, `sectorStatus`, `captureLeft_`, the bench counters, `resourceStats`, the debug setters). Step 3's poison switch is the guard; a missed one is a data race that shows as a rare flicker.
* **GPU-resource creation from the main thread** (`prepareVisualItems`, `setScene`, the async level loader's `prepareSceneResources`): Metal allows it, but the caches (`std::unordered_map`s in `Impl`) are single-owner; those calls must go through the lock or become requests.
* **The random sources**: any step moved onto the thread without an owner for the generators changes particle numbers. 2.3 keeps the steps on the main thread for this.
* **Frame pacing**: the thread owns `nextDrawable`; with vsync on the main thread waits for the thread at the frame's end (as the exe's step 7), and with the throttled fanless chip the CPU/GPU overlap changes: [performance_report.md](../performance_report.md) 5 describes the present limiter (the 24 ms frame). The threaded mode adds a frame of latency: `--bench` measures it in the same harness, and a "reduced latency" mode (the first mode on the live window) stays available as `ZD_RENDER_THREAD=0`.
* **Object code**: `frameRun` and `Viewer::update` are kept whole on purpose (their comments say the compiler lays them out differently when cut). The split changes their object code; the fingerprint tool will say so, and the proof is the render and text regress alone.
* **The unverified parts of the exe** (section 8): a design decision resting on one of them is marked where it is made.
* **Text checks that read the renderer's state** (the sector line, the render-parameter table): they read sync-order state, so they stay on the first mode; a threaded run would print them a frame late.

### 7.3 What can be verified in retail

* **Overlap**: set the profile's vsync to 0 and look at the frame rate in a CPU-bound scene (many zombies, little to draw) and a draw-bound one (the particle-heavy rooms): a threaded exe holds `1 / max(update, draw)` in both, a serial one `1 / (update + draw)`. An external frame counter is enough (a capture card, an overlay of the operating system, a stopwatch over a counted run): the exe's own profiler switches (`/CPUProfiler`, `/GPUProfiler`, `/fpsmem`: [debug_features.md](../debug_features.md)) cannot be turned on in retail, whose command line is a constant string ([deviations.md](../deviations.md) 23). The two times the exe keeps itself are `DAT_00D93A80` (the main thread's wait for Finish, read by `0x4698B0`) and `DAT_00D93A84` (the draw's time, written by `0x4698F0`; no reader in the ranges scanned).
* **The extra frame of input latency**: a phone camera at 240 fps on the mouse button and the muzzle flash; the count of frames between the click and the first frame with the flash, against ours in the first mode and later in the threaded one.
* **The scanner's tags** in a fast turn (T363): the tags (`CAM_View3Dto2D(0)`) should sit one frame behind the main view's world in retail if the order is as traced, and on the world in a serial draw [I: not reported].
* **The first frames after launch**: nothing on screen until the second frame's update is done (not visible to a player).

## 8. Not verified, and what each would change

* **The Direct3D present interval and `D3DCREATE_MULTITHREADED`**: the swap interval's value reaches the device parameters in code not read here (`0x5A2D..`), and whether the device is created multithreaded was not read. If it is not, the exe's main-thread D3D calls (resource creation under the lock) are only safe because of the lock, which the design already assumes.
* **The deferred arrays' flush** (the `+4` and `+0x10` arrays of `0x47E670` / `0x47E6F0` / `0x47EAF0`): who applies them and when. Taken as the hand-over.
* **The device's `K3D_Suspend` event** (`+0x1354`) and the idle flag (`+0x1358`): no reader in the ranges scanned (`0x460000`-`0x4E0000`, `0x5A0000`-`0x5C0000`, `0x600000`-`0x720000`). A reader outside them would add a way to park the thread (a debugger or a mode change).
* **`PHOTO_Take`'s use**: whether the shipped data or the DLL calls ABI index 1227 was not counted. If not, the capture request is dead code in the exe and ours.
* **The video path under the gate** (`world+0x4178`): which function presents a full-screen video's frames while the world is gated off, and whether it is `0x6208B0` through `0x4DA1A0`.
* **Where the view slot of the commands goes when a view is skipped**: `0x63BD40` passes the view's index to `0x63C260` (the command slot) while `0x480830` runs slot = the item's position; with a CAM view of flag `0x80` between two enabled ones the two differ. Nothing in the shipped data was checked for a skipped middle view. If one exists it is an original defect (`docs/known-bugs.md`).
* **What `0x6A6940` reads as the clock**: taken from [gameplay/minimap.md](../gameplay/minimap.md) and [formats/postprocess.md](../formats/postprocess.md) (`DAT_00D93A58`), not re-read here.
* **Our own ordering of `objects_.renderUpdate` against the exe's update list**: the exe's membership and join order differ (vfx.md, M007), independent of this change.
* The main thread's other threads: the loader (`0x63AE00`), "BinkLyN" (`0x6AD7F0`), the sound worker. Only the loader's lock use was seen.

## 9. Sources

The trace's anchors, so that the next reader can find them again: the loop `0x45BCD0`; the frame `0x601690` / `0x603290`; the hand-over `0x63BC00`; the views `0x63BD40`, `0x63C260`, `0x607270`; the exchange `0x480690`; the thread `0x475A40`, `0x47F3F0`; the draw `0x480830`, `0x4802C0`, `0x480100`, `0x47FD00`, `0x4C1050`; the present `0x482830`, `0x5A3810`, `0x5A25C0`; the lock `0x480640`, `0x480B60`; the wait `0x480BE0`; the render-now `0x6208B0`; the device `0x475BE0`, `0x4777D0`, `0x4832C0`, `0x477BA0`, `0x477D20`, `0x476930`; the queues `0x477AB0`, `0x477AF0`, `0x477B70`, `0x477B80`, `0xB60B00`, `0xB60BA0`; the deferral sites `0x47E670`, `0x47E6F0`, `0x47EAF0`, `0x63E620`, `0x756370`, `0x76D3E0`; the capture `0x654AA0`, `0x4776B0`, `0x483E20`; the resize `0x4830D0`, `0x483D40`. The existing statements this design replaces or sharpens: [deviations.md](../deviations.md) T363, T304, T43; [open-traces](../open-traces/) OT-0078, OT-0492; [gameplay/minimap.md](../gameplay/minimap.md) 4.2; [gameplay/gore.md](../gameplay/gore.md) 6.3; [performance_report.md](../performance_report.md) 5.

## 10. As built (2026-11-30)

The design's steps 1 to 7 are built, in order, each checked against the stored baselines before the next; step 8's default is decided at the end of this section; step 9 (the headless runs on `inline`) is not part of the change. What the code does, where it differs from the design above, and what was seen:

### 10.1 What exists

| Piece | Where | What |
|---|---|---|
| Thread primitives | `Gear/Thread/` (`Event.h`, `RecursiveMutex.h`, `Thread.h`) | The exe's event (`0x475610`), the device mutex with its lock depth (`0x480640` / `0x480B60`) and the thread wrapper (`0x475A40`). `zd_dump --check-thread` (regress `thread_handover`): the events' two kinds, the mutex's depth, 10,000 frames through Start and Finish in order, the stop. |
| The submission | `Host/Render/FrameSubmission.h` | The renderer's `set*` calls write into its pending submission (a field set again keeps its last value; `steps` holds the order the fields and the clock steps were last set in); `encode` (the sync path) applies it first, `Renderer::takeSubmission` takes it whole and `Renderer::draw` applies it and encodes (the render side). `Camera` and `Display` live here now. The sync order makes the same copies as the threaded one: one code path. |
| The thread | `Host/Render/RenderThread.{h,cpp}` | The exe's objects: the recursive device mutex, the auto-reset Start and Finish events, the pending flag, the stop. `handOver` waits for the draw before (`0x480BE0`), stores the submission under the mutex and signals Start; the thread holds the mutex for a whole draw and signals Finish inside the hold; `lock()` / `unlock()` are the main thread's device lock; `drawAndWait` is "render now". `Mode::Inline` runs the draw inside `handOver` on the caller's thread. |
| The frame's parts | `PlayerSession::frameRun` = `frameStart` (TIME's step, the input), `frameUpdate` (the object pass to the preparation), `frameSubmit` (the STR count, the views' render parameters, the object flush, the K3D items' step, SLib's AI, FIRe's advance), `frameEnd` (the deletion queue, the deferred pauses, the loader's commit) | Sync: start, update, submit, end: the old order, the same calls. With the hooks (`frameHooksSet`: the host's frames `frame` and `frontEndFrame`, never `runToPlay`): start, `viewsSubmit`, the last frame's submit rows and the hand-over hook, update, the wait hook, end; the first frame hands nothing over (`DAT_00D32714`). `submitNow` is the exe's "render now" for the last frame: the submit rows at dt 0. |
| The host's side | `Host/App/Viewer.cpp`: `feedRenderer`, `handOver`, `drawSubmission`, `playerFrame`; `Host/Platform` `drawFrame`, `surfaceSize`, `AppHandler::drawsOnThread`, `stop` | `Viewer::update` records what the frame's kind asks the renderer to draw; in the sync order `feedRenderer` runs at the frame's end (where the calls were), in the thread's order from the hand-over hook. The window's loop leaves the drawable, the pass and the present to `drawFrame` on the render thread (the thread's `nextDrawable` is the pacing, as the exe's `Present`); the main thread meets the draw at the wait hook. A frame without a player's frame (the logos, the free camera) hands its data over at its own end. |
| Mode | `ZD_RENDER_THREAD` (`docs/debug_switches.md`) | `0`: the sync order (also the default of every headless run, regress case, `--front-end-play` and `--bench`). `inline`: the exe's threaded order on one thread. `1`: the draw on the render thread, the window's default. Read for the window and for `--front-end-play` (offscreen frames at `--size`; `--front-end-play-shots N` writes each Nth frame's PNG from the draw, `--front-end-play-resize FRAME,WxH` changes the offscreen window's size, and a run prints `render thread: N frames, the main thread waited X ms, the draws took Y ms`). |

### 10.2 What the draw reads, and how each live read was removed (step 3)

The rule that made this tractable: **the main thread changes the data the draw reads only in the hand-over window, with the thread idle**. The hand-over's feed (`Viewer::feedRenderer`: the scene's particles `placeObjects` / `prepare` / `update`, the renderer's `advance`, the `set*` calls), `frameSubmit` and `frameEnd` (the level's commit) run after the wait for Finish and before the next hand-over; the level loader's callbacks that run in the update (`prepareSceneResources`, an area change's `setScene`) hold the device lock. What the update half changes while the thread draws, and the draw read live, became a copy:

| The draw read | Now | Where |
|---|---|---|
| the run-time particle systems (`ParticleItem::system`) | the system copied when `setRuntimeParticles` is called (the submission owns the copies) | `Renderer::setRuntimeParticles` |
| the trails (`TrailModifier`) and effects (`EffectModifier`) | `TrailRender` / `EffectRender` values | `setTrailItems`, `setEffectItems` |
| the event videos' Bink frames | the frame copied (YUV planes) | `setEventVideoFrames` |
| the render-parameter blocks' live settings (`View::source`) | `RenderBlock` values, the view without its block pointers | `setRenderParams` |
| FIRe's players (the walk of the display list) | the walk run at the hand-over into a `FireRecording` (the calls on the render device), replayed by `FirePass` | `Renderer::takeSubmission` / `Impl::snapshotLive`, `Render/FireRecording.*` |
| STR's strings | the entries that show copied | `snapshotLive` |
| `K3D::renderGlobals()` (the ratio, the clear colour) | a copy; `RenderGlobalsScope` makes the draw's thread answer with it | `snapshotLive`, `Renderer::draw`, `K3D/WorldVisuals.h` |
| the overlays' live reads (the status overlay, the developer features' text, the developer console's lines and input, `ZD_CONSOLE`) | the lines taken by a `prepare` step at the hand-over, painted by the draw | `Renderer::setOverlay(overlay, prepare)`, `setDebugOverlay`, `setConsoleOverlay` |
| the camera, size, gamma, masks, lights, visuals, placements, projectors, displays | values already (copies made by the setters), now in the submission | |

Not copied because nothing the update does changes it while the thread draws: the scene's particle world (`ParticleWorld`: changed in the feed only), the sprite packs (the generators run in `renderUpdate`, in the hand-over; the draw's `drawRetire` is the draw's write to main-owned data, read only in the window), the scene and the asset caches (the commit; `Assets` has its own mutex), the shader and pipeline caches (the renderer's). `ThreadSanitizer` (10.4) is the check of this list.

### 10.3 What was seen

- **The sync order is unchanged.** 260 of 260 render cases are pixel-identical (every pixel, no tolerance) to the parent commit's build `a1b3bb5de`, run side by side; the text cases are compared with their stored baselines by the full regression (the one render that differs from the stored baseline, `safehouse_navmesh`, differs the same 2194 pixels with the parent's build: not this change). `zd_dump --check-thread` and the two new cases pass.
- **Threaded equals inline, bit for bit** (`render_thread_inline_eq`, `tools/check_render_thread.py`): the front end's menu (18 frames: FIRe, STR, the pointer, the fades), a Safe House session with the pause menu (28), the Front Gates' mounted weapon fired (14: muzzle flash, tracers, run-time lights), and the Nightmare's start from the level's commit on (9). A stress run of 5,000 frames with a level swap every 50 frames (99 commits, through the loader's callbacks under the device lock) gives the same frames in both. The loading screen's Bink video plays on the wall clock: its frames differ from one run to the next **in any one mode** (inline against inline too), so that scenario compares from the commit on.
- **`inline` is the exe's order**: the first frame is drawn at the second's start, the render parameters, the K3D items' step and FIRe's advance take the new frame's dt (4.3, items 1 to 4: by construction of `frameRun`'s call order; an offscreen `--front-end-play` in the sync order draws only the frames asked for, so its post chain's history is not the continuous one and its pictures are not comparable with `inline`'s: the sync-against-inline comparison is not a test, as 4.3 item 6 said).
- **The stopwatch** (`render_thread_stopwatch`, printed in milliseconds, on a machine that was running the soak and builds, so only its order of magnitude counts): 600 Safe House frames at 1280 x 720, the load included (about 3 s): the draw in line (`--bench`) 5.1 s, `inline` 6.6 s, threaded 6.6 s with the main thread waiting 1.7 s for draws that took 2.8 s in all: the overlap hides about 1.1 s of the draws behind the update. Not a measurement: re-run it on a quiet machine.

### 10.4 ThreadSanitizer, the soak and the default

**ThreadSanitizer** (`-fsanitize=thread` build of the whole project, `engine/build-rtb-tsan` in a worktree; the offscreen threaded path on the scenarios of the check and a swap stress of 11 loads). It found **one real race**: `LyN::K3D::SectorItems::place`, called by a run-time item's `show` in the update (a duplicated actor's body), against `SectorItems::indexOf` in the draw's `lightCollectionRank`: the sector arrays are the exe's K3D visibility registry, whose unlocked mutators queue (1.5). Fixed the exe's other way: `SectorItems::show` takes the device lock (`lockHookSet`, which the viewer points at `RenderThread::lock()`), so a registration waits out a draw in progress and the draw never sees half of one. After it the five scenarios report only races whose one side is Metal's own completion handler (`FrameBuffers::attach`'s block, the capture's PNG write: Metal orders them, TSan cannot see it; the sync order has the same reports). The Metal API validation layer cannot be used for the check: `MTL_DEBUG_LAYER=1` aborts the unchanged parent build too (`cs_cull_lights`: read-only bytes bound to a writable argument).

**The soak** (`ZD_RENDER_THREAD=1`, the offscreen `--front-end-play` path, which is `Viewer::update` with the render thread on): a script of 482,950 frames of the Safe House session, walking and the pause menu opened and closed in cycles, a level state loaded every 6,000 frames (about 80 commits, through the loader's callbacks under the device lock) and the offscreen window resized every 2,500 frames among twelve sizes (960 x 540 to 1200 x 630), run through to its end in 646 s (134 minutes of the game's time at 60 Hz): exit status 0, no crash, no hang, no log line of a failure; and the same stress at a swap every 50 frames for 5,000 frames (99 commits), threaded and inline. A second run of 21 wall-clock minutes is in the change's report, not here.

**The window's default** is now the render thread: `ZD_RENDER_THREAD` unset in the window (the plain boot, `--wog ... --play`, `--map`) takes `1`; `ZD_RENDER_THREAD=0` is the old order (a frame less of input latency, no overlap), `--front-end-play`, `--bench` and every headless run stay in the sync order. Evidence for it: threaded equals inline on the four scenarios and the swap stress; the sync order is pixel-identical to the parent; ThreadSanitizer is clean of ours; the 20-minute soak above; and three short live windows (the retail boot with its logo video, the Safe House inspection window, and the default) that drew, captured their frames through the render thread's capture request (`ZD_CAPTURE`) and ended cleanly on `SIGTERM` (SDL's quit). What it does not rest on is a real window resize or a full-screen change, which no test here made: the offscreen soak resizes the target, which exercises the renderer's targets and the size of the recordings, not `Platform::drawFrame`'s dropped frame; the maintainer's playtest is that check (revert: `ZD_RENDER_THREAD=0`, or the default in `renderThreadModeOf`).

### 10.5 Not verified

- The live window beyond three short runs (the retail boot with its logo video, the Safe House inspection window, the default; 10 to 22 s each, frames captured, ended on `SIGTERM`): a real window resize, a full-screen change, occlusion and a long run on a display are not exercised. The offscreen runs take the same `Viewer::update` path with the render thread, but `Platform::drawFrame`'s size check against a real resize, the drawable's pacing under a real vsync and the layer's drawable timeout (a frame dropped when no drawable comes) are the live loop's alone (`Loop::frame` skips the drawable wait when `drawsOnThread()`).
- The exe's behaviour under a real overlap of the K3D items' step and FIRe's advance with the update (T377 (1)); retail's input latency (7.3).
- Whether `D3DCREATE_MULTITHREADED` matters (section 8): ours has no Direct3D.
