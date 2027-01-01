# Third-party notices

The [GPL-3.0 license](LICENSE) covers this project's own code. It does not cover the material below.

## ZOMBI

ZOMBI, ZombiU and LyN are Ubisoft's. The logo, app icons and game screenshots in this repository
(`data/github`, `engine/assets`, `ZOMBI.ico`) show Ubisoft's artwork and are not licensed by this project. No game data is included.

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

## Linux cross-compilation

`tools/linux_cross_sysroot.sh` uses Debian 12 packages to build for Linux from macOS.
The packages include their licenses and are excluded from releases.

## Co-op networking

ZOMBI uses [ENet 1.3.18](https://github.com/lsalzman/enet/tree/v1.3.18) under the MIT license.

```
Copyright (c) 2002-2024 Lee Salzman

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```
