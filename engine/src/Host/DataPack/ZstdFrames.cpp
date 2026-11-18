#include "DataPack/ZstdFrames.h"

#include <zstd.h>

namespace Host::DataPack {

std::vector<u8> zstdCompress(std::span<const u8> bytes, int level) {
    std::vector<u8> frame(ZSTD_compressBound(bytes.size()));
    const size_t size = ZSTD_compress(frame.data(), frame.size(), bytes.data(), bytes.size(), level);
    if (ZSTD_isError(size)) throw Gear::LoadError(std::string("zstd: ") + ZSTD_getErrorName(size));
    frame.resize(size);
    return frame;
}

std::vector<u8> zstdDecompress(std::span<const u8> frame, size_t originalSize) {
    std::vector<u8> bytes(originalSize);
    const size_t size = ZSTD_decompress(bytes.data(), bytes.size(), frame.data(), frame.size());
    if (ZSTD_isError(size)) throw Gear::LoadError(std::string("zstd: ") + ZSTD_getErrorName(size));
    if (size != originalSize) throw Gear::LoadError("zstd: a frame decoded to the wrong size");
    return bytes;
}

}  // namespace Host::DataPack
