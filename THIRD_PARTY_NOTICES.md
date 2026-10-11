# Third-party notices

## FFmpeg 9.0.2

The Bink decoder links the unmodified FFmpeg 9.0.2 shared libraries. CMake downloads
the pinned release and builds only the Bink demuxer and Bink video and audio decoders.
FFmpeg is licensed under the GNU Lesser General Public License, version 2.1 or later.
The corresponding source and license texts are available from the
[FFmpeg 9.0.2 release](https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz).
The libraries are dynamically linked and can be replaced by a compatible build.
