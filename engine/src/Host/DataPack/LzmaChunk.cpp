#include "DataPack/LzmaChunk.h"

#include <lzma.h>

#include <cstdlib>

#include "Gear/Types.h"

namespace Host::DataPack {

namespace {

constexpr u32 kDictionaryBytes = 1u << 19;  // a chunk is at most 512 KiB: a larger dictionary buys nothing

lzma_options_lzma optionsFor(u32 preset, size_t size) {
    lzma_options_lzma options;
    if (lzma_lzma_preset(&options, preset)) throw Gear::LoadError("LZMA: bad preset");
    options.dict_size = kDictionaryBytes;
    options.ext_flags = 0;  // no end marker: the size is known
    options.ext_size_low = u32(size);
    options.ext_size_high = u32(u64(size) >> 32);
    return options;
}

}  // namespace

std::vector<u8> lzmaChunkCompress(std::span<const u8> input, u32 preset) {
    lzma_options_lzma options = optionsFor(preset, input.size());
    lzma_filter filters[2] = {{LZMA_FILTER_LZMA1EXT, &options}, {LZMA_VLI_UNKNOWN, nullptr}};

    std::vector<u8> out(kLzmaPropertyBytes + input.size() + input.size() / 8 + 1024);
    lzma_filter propertyFilter = {LZMA_FILTER_LZMA1, &options};
    if (lzma_properties_encode(&propertyFilter, out.data()) != LZMA_OK) throw Gear::LoadError("LZMA: properties");

    size_t written = kLzmaPropertyBytes;
    const lzma_ret result =
        lzma_raw_buffer_encode(filters, nullptr, input.data(), input.size(), out.data(), &written, out.size());
    if (result != LZMA_OK) throw Gear::LoadError(Gear::format("LZMA: encode failed (%d)", int(result)));
    out.resize(written);
    return out;
}

std::vector<u8> lzmaChunkDecompress(std::span<const u8> chunk, size_t size) {
    if (chunk.size() < kLzmaPropertyBytes) throw Gear::LoadError("LZMA: chunk shorter than its properties");

    lzma_filter propertyFilter = {LZMA_FILTER_LZMA1, nullptr};
    if (lzma_properties_decode(&propertyFilter, nullptr, chunk.data(), kLzmaPropertyBytes) != LZMA_OK) {
        throw Gear::LoadError("LZMA: bad properties");
    }

    auto* options = static_cast<lzma_options_lzma*>(propertyFilter.options);
    options->ext_flags = 0;
    options->ext_size_low = u32(size);
    options->ext_size_high = u32(u64(size) >> 32);
    lzma_filter filters[2] = {{LZMA_FILTER_LZMA1EXT, options}, {LZMA_VLI_UNKNOWN, nullptr}};

    std::vector<u8> out(size);
    size_t in = kLzmaPropertyBytes, written = 0;
    const lzma_ret result =
        lzma_raw_buffer_decode(filters, nullptr, chunk.data(), &in, chunk.size(), out.data(), &written, out.size());
    std::free(options);
    if ((result != LZMA_OK && result != LZMA_STREAM_END) || written != size) {
        throw Gear::LoadError(Gear::format("LZMA: decode failed (%d, %zu of %zu bytes)", int(result), written, size));
    }

    return out;
}

}  // namespace Host::DataPack
