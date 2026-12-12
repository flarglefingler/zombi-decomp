# Third-party notices

## FFmpeg 9.0.2

The Bink decoder links the unmodified FFmpeg 9.0.2 shared libraries. CMake downloads
the pinned release and builds only the Bink demuxer and Bink video and audio decoders.
FFmpeg is licensed under the GNU Lesser General Public License, version 2.1 or later.
The corresponding source and license texts are available from the
[FFmpeg 9.0.2 release](https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz).
The libraries are dynamically linked and can be replaced by a compatible build.

## The data optimiser's libraries (zd_pack only)

`zd_pack` and its library `Host/DataPack` (a dev tool, never part of ZOMBI.app) link these, none of them modified and
none of them in the repository:

- zstd (BSD licence), libFLAC (BSD 3-clause), libvorbis and libogg (BSD 3-clause): the system's or Homebrew's
  libraries, found with pkg-config.
- liblzma from the xz project (public domain / 0BSD, unmodified, found with pkg-config): the `.bfz` target's LZMA
  archives. The `.bfz` target's LZO encoder is our own, written from the stream format; no LZO library is used.
- Arm's astc-encoder 5.7.1 (Apache License 2.0), statically linked when it is found under `ZD_ASTCENC_ROOT`
  (built from the [release source](https://github.com/ARM-software/astc-encoder/releases/tag/5.7.1)); without it the
  tool has no mobile target.

## ENet 1.3.18 (the co-op transport)

The co-op line's transport (`engine/src/Host/Network`, the test tool `zd_net_test`) links ENet 1.3.18 statically. CMake
downloads the pinned release ([v1.3.18](https://github.com/lsalzman/enet/tree/v1.3.18), SHA-256
`28603c895f9ed24a846478180ee72c7376b39b4bb1287b73877e5eae7d96b0dd` of its tag archive) into the build directory;
it is unmodified and not in the repository.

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

## FreeType 2.14.1 and DejaVu Sans Mono 2.37 (the Windows and Linux overlay text)

The Windows and Linux builds draw the status overlay's and the developer menus' text with FreeType, fetched at the pinned
release by CMake, built statically and unmodified, and the DejaVu Sans Mono font, fetched at the pinned release and embedded
in the program as bytes. Neither is in the repository.

- FreeType is used under the FreeType License (FTL, a BSD-style licence with a credit clause). This portion of the software
  is based in part on the work of the FreeType Team ([freetype.org](https://freetype.org)). The licence text is FTL.TXT in the
  release's docs folder.
- DejaVu Sans Mono is released under the Bitstream Vera licence with the DejaVu changes in the public domain: the font may be
  embedded and redistributed with software, unmodified; it must not be sold on its own and a modified version must not be
  called "Bitstream Vera" or "DejaVu". The licence text is the release's `LICENSE`
  ([dejavu-fonts](https://github.com/dejavu-fonts/dejavu-fonts/releases/tag/version_2_37)).

The macOS build draws its text with the system's CoreText and carries neither.

## The Linux cross build's sysroot (a developer's build aid only)

`tools/linux_cross_sysroot.sh` downloads Debian 12 packages (glibc, the kernel's headers, libstdc++, libgcc and libcrypt) from
`deb.debian.org`, checks their SHA-256 and unpacks their headers and libraries into a build folder, so the engine can be
cross-compiled for Linux from macOS. Nothing of them is shipped or linked into a release: a Linux user's program links the
system's own. Their licences are the GNU C Library's and GCC's runtime library exception, among others, and are in the
packages.
