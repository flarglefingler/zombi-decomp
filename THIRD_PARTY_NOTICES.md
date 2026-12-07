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
