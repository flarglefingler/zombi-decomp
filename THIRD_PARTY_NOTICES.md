# Third-party notices

The [GPL-3.0 license](LICENSE) covers this project's own code. It does not cover the material below.

## ZOMBI

ZOMBI, ZombiU and LyN are Ubisoft's. The logo, app icon and game screenshots in this repository
(`data/github`, `engine/assets`) show Ubisoft's artwork and are not licensed by this project. No game data is included.

## Video playback

ZOMBI uses unmodified [FFmpeg 9.0.2](https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz)
shared libraries for Bink video and audio. You can replace them with a compatible build.
The linked source archive includes the GNU LGPL 2.1 or later license.

## Windows and Linux text rendering

- This software is based in part on the work of the [FreeType Team](https://freetype.org/).
  FreeType 2.14.1 is used under the FreeType License (`docs/FTL.TXT`).
- [DejaVu Sans Mono 2.37](https://github.com/dejavu-fonts/dejavu-fonts/releases/tag/version_2_37)
  is embedded unmodified under the Bitstream Vera license. The DejaVu changes are in the public domain.
  See `LICENSE` in the font release for redistribution and naming terms.

## VR

Builds with `ZD_VR` link the Khronos [OpenXR loader 1.1.67](https://github.com/KhronosGroup/OpenXR-SDK/releases/tag/release-1.1.67),
used under the Apache License 2.0 (`LICENSE` in the source archive).

They also show Meta's Quest 2 Touch controllers (`engine/assets/vr`, converted from the Oculus controller art). Meta allows
that art solely to refer to the product in a video game or VR experience, without implying a partnership, and provides it as is.

## Linux cross-compilation

`tools/linux_cross_sysroot.sh` uses Debian 12 packages to build for Linux from macOS.
The packages include their licenses and are excluded from releases.
