# Thread: the primitives of the render thread's hand-over

Original: the exe's thread and event wrappers (`0x475610` event, `0x475A40` thread) and the K3D device's Win32 mutex (`+0x1334`, `0x480640` / `0x480B60`): [docs/after-finishing/render-thread.md](../../../../docs/after-finishing/render-thread.md) 1.1.
Namespace: `Gear` (nothing in the exe shares these as a module: they are part of the K3D device's creation, `0x4777D0`)
Holds: `Event.h` (the auto-reset and manual-reset event), `RecursiveMutex.h` (the recursive mutex with the calling thread's depth, and `RecursiveLock`), `Thread.h` / `Thread.cpp` (a named thread with a stop flag).
Used by `Host/Render/RenderThread.h`. Checked by `zd_dump --check-thread` (the hand-over ping-pong: two threads, 10,000 frames, no lost wake-up, no deadlock at stop).
