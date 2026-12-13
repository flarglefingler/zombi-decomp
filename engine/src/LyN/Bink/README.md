# Bink: The Bink video call layer

Original: RAD Bink; `bink::BinkPlayer` (PS4/PC exe), log tag `[Bink]`.
LyN tag: Bink      Namespace: `LyN::Bink`      Folder before: lyn/bink
What it is: kept: a product name.
Holds: 3 files (`BinkPlayer`, `Binkw32` with the stream that decodes through FFmpeg, `Ffmpeg`, a build file).

Playback reads seekable ranges through the BFZ archive chunk cache and queues the chunk 512 KiB ahead on its decoder workers. The library must outlive the stream. The standalone tools can also pass an in-memory clip.
