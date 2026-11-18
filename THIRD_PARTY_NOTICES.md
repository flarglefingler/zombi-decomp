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
