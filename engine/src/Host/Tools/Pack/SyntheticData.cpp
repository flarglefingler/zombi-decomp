#include "Tools/Pack/SyntheticData.h"

#include <cmath>
#include <cstring>
#include <fstream>

#include "DataPack/TextureLayout.h"

namespace Host::Tools {

namespace {

// The .bfz layout (tools/zombi/bfz.py)
constexpr size_t kHeaderBytes = 0x270;
constexpr size_t kChunkBytes = 0x80000;
constexpr size_t kFileRowBytes = 24;
constexpr size_t kNameSlotBytes = 0x60;
constexpr size_t kTableHeaderBytes = 16;
constexpr size_t kChunkRowBytes = 32;
constexpr size_t kMinimumLiteralRun = 4;  // the shortest literal run an LZO1X stream can start with

void putU32(std::vector<u8>& out, size_t at, u32 value) {
    for (int i = 0; i < 4; i++) out[at + i] = u8(value >> (8 * i));
}

void putU64(std::vector<u8>& out, size_t at, u64 value) {
    for (int i = 0; i < 8; i++) out[at + i] = u8(value >> (8 * i));
}

void appendU16(std::vector<u8>& out, u16 value) {
    out.push_back(u8(value));
    out.push_back(u8(value >> 8));
}

void appendU32(std::vector<u8>& out, u32 value) {
    for (int i = 0; i < 4; i++) out.push_back(u8(value >> (8 * i)));
}

// One LZO1X block that is a single literal run and the end marker (0x11 0x00 0x00)
std::vector<u8> lzoLiterals(const u8* data, size_t size) {
    std::vector<u8> out;
    if (size <= 18) {
        out.push_back(u8(size - 3));
    } else {
        out.push_back(0);
        size_t extra = size - 18;
        while (extra > 255) {
            out.push_back(0);
            extra -= 255;
        }

        out.push_back(u8(extra));
    }

    out.insert(out.end(), data, data + size);
    out.push_back(0x11);
    out.push_back(0);
    out.push_back(0);
    return out;
}

u32 nextRandom(u32& state) {
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

}  // namespace

void writeSyntheticArchive(const std::filesystem::path& path, const std::vector<SyntheticFile>& files) {
    // The unpacked address space: the files one after another
    std::vector<u8> unpacked;
    std::vector<u64> offsets;
    for (const SyntheticFile& file : files) {
        offsets.push_back(unpacked.size());
        unpacked.insert(unpacked.end(), file.bytes.begin(), file.bytes.end());
    }

    while (unpacked.size() < kMinimumLiteralRun) unpacked.push_back(0);

    // Chunks of 512 KiB (the last one merged into the one before when it would be too short for a literal run)
    std::vector<std::pair<size_t, size_t>> chunks;
    for (size_t at = 0; at < unpacked.size(); at += kChunkBytes) {
        chunks.push_back({at, std::min(kChunkBytes, unpacked.size() - at)});
    }

    if (chunks.size() > 1 && chunks.back().second < kMinimumLiteralRun) {
        chunks[chunks.size() - 2].second += chunks.back().second;
        chunks.pop_back();
    }

    const size_t filesOffset = kHeaderBytes;
    const size_t namesOffset = filesOffset + kTableHeaderBytes + files.size() * kFileRowBytes;
    const size_t chunksOffset = namesOffset + files.size() * kNameSlotBytes;
    const size_t dataOffset = chunksOffset + kTableHeaderBytes + chunks.size() * kChunkRowBytes;

    std::vector<u8> out(dataOffset, 0);
    std::memcpy(out.data(), "ABE\0", 4);
    putU32(out, 0x10, u32(kChunkBytes));
    putU32(out, 0x18, 1);
    putU32(out, 0x20, 1);  // chunk table blocks
    putU64(out, 0x28, filesOffset);
    putU64(out, 0x38, chunksOffset);
    putU32(out, 0x40, u32(files.size()));
    putU32(out, 0x48, u32(chunks.size()));
    putU32(out, 0x4C, u32(files.size()));
    putU32(out, 0x54, u32(chunks.size()));

    putU32(out, filesOffset, u32(files.size()));
    putU64(out, filesOffset + 8, ~u64(0));
    for (size_t i = 0; i < files.size(); i++) {
        const size_t row = filesOffset + kTableHeaderBytes + i * kFileRowBytes;
        putU64(out, row, offsets[i]);
        putU64(out, row + 8, files[i].bytes.size());
        putU32(out, row + 16, files[i].key);
        std::memcpy(out.data() + namesOffset + i * kNameSlotBytes, files[i].name.data(),
                    std::min<size_t>(files[i].name.size(), 0x40));
    }

    putU32(out, chunksOffset, u32(chunks.size()));
    putU64(out, chunksOffset + 8, ~u64(0));
    for (size_t i = 0; i < chunks.size(); i++) {
        const std::vector<u8> packed = lzoLiterals(unpacked.data() + chunks[i].first, chunks[i].second);
        const size_t row = chunksOffset + kTableHeaderBytes + i * kChunkRowBytes;
        putU64(out, row, chunks[i].first);
        putU64(out, row + 8, out.size());
        putU32(out, row + 24, u32(chunks[i].second));
        putU32(out, row + 28, u32(packed.size()));
        out.insert(out.end(), packed.begin(), packed.end());
    }

    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
}

std::vector<u8> syntheticResource(const char* tag, const std::vector<u8>& data, const std::vector<u32>& references) {
    std::vector<u8> out(DataPack::kResourceHeaderBytes, 0);
    putU32(out, 0, u32(data.size()));
    putU32(out, 4, u32(data.size()));
    putU32(out, 8, u32(references.size() * 12));
    putU32(out, 0x0C, 2);
    std::memcpy(out.data() + 0x14, tag, std::min<size_t>(std::strlen(tag), 4));
    out.insert(out.end(), data.begin(), data.end());
    for (u32 key : references) {
        appendU32(out, key);
        appendU32(out, 0);
        appendU32(out, 0);
    }

    return out;
}

std::vector<u8> syntheticTexture(u8 format, u32 width, u32 height, u32 seed) {
    u32 mips = 1;
    for (u32 w = width, h = height; w > 1 || h > 1; w = std::max(1u, w / 2), h = std::max(1u, h / 2)) mips++;

    std::vector<u8> data;
    appendU32(data, 2);
    data.push_back(format);
    data.push_back(u8(mips));
    data.push_back(0);
    data.push_back(0);
    data.push_back(format);
    data.push_back(DataPack::kTdtKindFlat);
    appendU16(data, u16(width));
    appendU16(data, u16(height));

    u32 state = seed;
    for (u32 level = 0, w = width, h = height; level < mips;
         level++, w = std::max(1u, w / 2), h = std::max(1u, h / 2)) {
        if (level > 0) {
            appendU16(data, u16(w));
            appendU16(data, u16(h));
        }

        const size_t size = DataPack::textureLevelSize(format, w, h);
        for (size_t i = 0; i < size; i++) data.push_back(u8(i % 16 < 4 ? nextRandom(state) : (i * 7 + level) & 0xFF));
    }

    return syntheticResource("TDT_", data, {});
}

std::vector<u8> syntheticWave(u32 channels, u32 sampleRate, u32 frames) {
    std::vector<u8> riff;
    auto chunk = [&](const char* id, const std::vector<u8>& body) {
        riff.insert(riff.end(), id, id + 4);
        appendU32(riff, u32(body.size()));
        riff.insert(riff.end(), body.begin(), body.end());
        if (body.size() & 1) riff.push_back(0);
    };

    std::vector<u8> lyse;
    for (u32 value : {1u, 16u, 0x7Fu, 0u}) appendU32(lyse, value);
    std::vector<u8> format;
    appendU16(format, 1);
    appendU16(format, u16(channels));
    appendU32(format, sampleRate);
    appendU32(format, sampleRate * channels * 2);
    appendU16(format, u16(channels * 2));
    appendU16(format, 16);

    std::vector<u8> pcm;
    for (u32 frame = 0; frame < frames; frame++) {
        for (u32 channel = 0; channel < channels; channel++) {
            const double tone = std::sin(double(frame) * (0.01 + 0.003 * channel)) * 12000.0;
            appendU16(pcm, u16(i16(tone + double((frame * 31 + channel * 7) % 17) - 8.0)));
        }
    }

    chunk("LySE", lyse);
    chunk("fmt ", format);
    chunk("data", pcm);

    std::vector<u8> file = {'R', 'I', 'F', 'F'};
    appendU32(file, u32(4 + riff.size()));
    file.insert(file.end(), {'W', 'A', 'V', 'E'});
    file.insert(file.end(), riff.begin(), riff.end());
    // A .son is the resource header and the RIFF file as its data section
    return syntheticResource("SON", file, {});
}

std::vector<u8> syntheticBytes(size_t size, u32 seed, bool compressible) {
    std::vector<u8> out(size);
    u32 state = seed;
    for (size_t i = 0; i < size; i++) out[i] = compressible && i % 8 != 0 ? u8((i / 64) & 0xFF) : u8(nextRandom(state));
    return out;
}

}  // namespace Host::Tools
