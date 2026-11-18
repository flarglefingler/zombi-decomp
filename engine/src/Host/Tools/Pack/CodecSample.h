#pragma once

#include "DataPack/SourceScan.h"

// zd_pack codec-sample: the .bfz target's chunk codecs measured per content kind on one thread (the phone-class
// question of data-optimiser.md 13.7): a deterministic sample of each kind (every Nth content until 64 MiB), laid back to
// back as an archive lays its files and cut into 512 KiB chunks, then encoded and decoded with our LZO encoder and the
// engine's LZO decoder, with LZMA (type 8) and, for sound, the FLAC sound chunks (type 16): the ratio, and the encode
// and decode speeds in MiB/s of unpacked bytes. The decode speed is the load-time cost.
// Ours.

namespace Host::Tools {

int codecSample(const DataPack::SourceScan& scan);

}  // namespace Host::Tools
