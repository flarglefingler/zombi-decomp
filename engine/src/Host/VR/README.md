# VR: the 3D view in a headset through OpenXR

Original: none. Ours, not the game's; built with `-DZD_VR=ON` and on in a run with `ZD_VR=1` ([docs/after-finishing/vr.md](../../../../docs/after-finishing/vr.md)).
Namespace: `Host::VR`
Holds: `Headset.h` and `Headset.mm` (the OpenXR session, its frame and the eyes' images; the two-eye preview in the window), `EyeCamera.h` and `EyeCamera.cpp` (a headset's eye pose set on the game's camera). `VR.cmake` is the build file: it fetches the Khronos loader at a pinned release. The eyes are drawn by `Renderer::drawEyes` (`Host/Render/Metal/EyeViews.mm`).
