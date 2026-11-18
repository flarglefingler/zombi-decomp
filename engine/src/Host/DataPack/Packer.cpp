#include "DataPack/Packer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <mutex>
#include <regex>

#include "DataPack/AstcEncode.h"
#include "DataPack/BlockDecode.h"
#include "DataPack/ParallelFor.h"
#include "DataPack/SoundCodecs.h"
#include "DataPack/ZstdFrames.h"

namespace Host::DataPack {

namespace {

constexpr u64 kSegmentLimit = u64(1) << 30;  // a segment file is closed once it reaches 1 GiB
constexpr size_t kWindowPerThread = 16;       // contents encoded per thread before the window is written
constexpr u64 kSampleBytesPerKind = 48ull << 20;  // planPack: original bytes encoded per kind for the estimate
constexpr u64 kIndexBytesPerEntry = 48;           // planPack: the index's size per entry and chunk, before zstd
constexpr u64 kCodecOverheadDivisor = 128;        // planPack: the bound's allowance for a codec's worst case
constexpr u64 kCodecOverheadFixed = 1024;
constexpr auto kProgressInterval = std::chrono::milliseconds(100);

enum class Family : u8 { Base = 0, Mip1 = 1, Mip0 = 2, Video = 3 };
constexpr const char* kFamilyNames[] = {"base", "mip1", "mip0", "video"};

Family familyOf(Tier tier, ContentKind kind) {
    if (tier == Tier::Mip0) return Family::Mip0;
    if (tier == Tier::Mip1) return Family::Mip1;
    return kind == ContentKind::Video ? Family::Video : Family::Base;
}

// The bytes as one zstd frame, or raw when that is not smaller
EncodedPiece storePiece(std::span<const u8> bytes, PieceRole role, Tier tier, u8 level, int zstdLevel,
                        bool compress = true) {
    EncodedPiece piece;
    piece.role = role;
    piece.tier = tier;
    piece.level = level;
    piece.originalSize = u32(bytes.size());
    if (compress && !bytes.empty()) {
        std::vector<u8> frame = zstdCompress(bytes, zstdLevel);
        if (frame.size() < bytes.size()) {
            piece.codec = Codec::Zstd;
            piece.stored = std::move(frame);
            return piece;
        }
    }

    piece.codec = Codec::Raw;
    piece.stored.assign(bytes.begin(), bytes.end());
    return piece;
}

Tier tierOfLevel(u32 level, u8 heldBack) {
    if (level >= heldBack) return Tier::Base;
    return level == 0 ? Tier::Mip0 : Tier::Mip1;
}

void encodeTexture(EncodedContent& out, const SourceContent& content, std::span<const u8> bytes,
                   const TextureDecision& decision, const PackOptions& options, AstcEncoder* astc) {
    const TextureLayout& layout = *content.texture;
    out.textureFormat = layout.format;
    const bool reencode = options.target == Target::Mobile && isBlockCompressedFormat(layout.format);

    if (!reencode) {
        out.pieces.push_back(storePiece(bytes.subspan(0, layout.headerSize), PieceRole::TextureHeader, Tier::Base, 0,
                                        options.zstdLevel));
        for (const TextureLevelPiece& level : layout.levels) {
            const Tier tier = level.face == 0 ? tierOfLevel(level.level, decision.heldBack) : Tier::Base;
            out.pieces.push_back(storePiece(bytes.subspan(level.offset, level.size), PieceRole::TextureLevel, tier,
                                            u8(level.level), options.zstdLevel));
        }

        if (layout.tailSize) {
            out.pieces.push_back(storePiece(bytes.subspan(layout.tailOffset, layout.tailSize), PieceRole::TextureTail,
                                            Tier::Base, 0, options.zstdLevel));
        }

        out.storedOriginalSize = bytes.size();
        return;
    }

    // The mobile target: each level decoded from BC and re-encoded as ASTC, with the header's format and sizes
    // rewritten (the BC master stays in the retail folder)
    bool normalLayout = false;
    const u32 block = astcBlockFor(decision, layout.format, &normalLayout);
    const u8 format = astcFormatCode(block, normalLayout);
    std::vector<EncodedPiece> levels;
    u64 section1 = kTdtHeaderBytes;

    for (const TextureLevelPiece& level : layout.levels) {
        const std::vector<u8> rgba = decodeTextureLevel(layout.format, level.width, level.height,
                                                        bytes.subspan(level.pixelOffset, level.pixelSize));
        const std::vector<u8> blocks = astc->encode(rgba, level.width, level.height, block, normalLayout);

        std::vector<u8> piece;
        if (level.face > 0 || level.level > 0) {
            piece.insert(piece.end(), bytes.begin() + level.offset,
                         bytes.begin() + level.pixelOffset);  // the size prefix
        }

        piece.insert(piece.end(), blocks.begin(), blocks.end());
        section1 += piece.size();
        const Tier tier = level.face == 0 ? tierOfLevel(level.level, decision.heldBack) : Tier::Base;
        levels.push_back(storePiece(piece, PieceRole::TextureLevel, tier, u8(level.level), options.zstdLevel));
    }

    const std::vector<u8> header = rewriteTextureHeader(bytes.subspan(0, layout.headerSize), format, u32(section1));
    out.pieces.push_back(storePiece(header, PieceRole::TextureHeader, Tier::Base, 0, options.zstdLevel));
    for (EncodedPiece& piece : levels) out.pieces.push_back(std::move(piece));
    if (layout.tailSize) {
        out.pieces.push_back(storePiece(bytes.subspan(layout.tailOffset, layout.tailSize), PieceRole::TextureTail,
                                        Tier::Base, 0, options.zstdLevel));
    }

    out.transform = Transform::AstcFromBc;
    out.textureFormat = format;
    out.storedOriginalSize = kResourceHeaderBytes + section1 + layout.tailSize;
}

void encodeWave(EncodedContent& out, const SourceContent& content, std::span<const u8> bytes,
                const PackOptions& options) {
    const WaveLayout& wave = *content.wave;
    const auto pcm = bytes.subspan(wave.pcmOffset, wave.pcmSize);
    out.pieces.push_back(
        storePiece(bytes.subspan(0, wave.pcmOffset), PieceRole::WavePrefix, Tier::Base, 0, options.zstdLevel));

    EncodedPiece payload;
    payload.role = PieceRole::WavePcm;
    payload.originalSize = u32(pcm.size());
    if (options.lossyVorbisQuality && !pcm.empty()) {
        payload.codec = Codec::Vorbis;
        payload.stored = vorbisEncode(pcm, wave.format, *options.lossyVorbisQuality);
        out.transform = Transform::LossySound;
    } else if (options.flacSound && !pcm.empty() && wave.format.channels <= 8) {
        payload.codec = Codec::Flac;
        payload.stored = flacEncode(pcm, wave.format);
    } else {
        payload = storePiece(pcm, PieceRole::WavePcm, Tier::Base, 0, options.zstdLevel);
    }

    out.pieces.push_back(std::move(payload));
    const size_t suffix = wave.pcmOffset + wave.pcmSize;
    if (suffix < bytes.size()) {
        out.pieces.push_back(
            storePiece(bytes.subspan(suffix), PieceRole::WaveSuffix, Tier::Base, 0, options.zstdLevel));
    }

    out.storedOriginalSize = bytes.size();
}

// Removes what an unfinished run left: our segment files and a temporary index, and nothing else
void removeLeftovers(const std::filesystem::path& output) {
    const std::regex segmentName("(base|mip1|mip0|video)_[0-9]{3}\\.seg");
    for (const auto& item : std::filesystem::directory_iterator(output)) {
        const std::string name = item.path().filename().string();
        if (std::regex_match(name, segmentName) || name == std::string(kIndexFileName) + ".tmp") {
            std::filesystem::remove(item.path());
        }
    }
}

class SegmentWriter {
public:
    SegmentWriter(std::filesystem::path output, PackIndex& index) : output_(std::move(output)), index_(index) {}

    ~SegmentWriter() {
        for (auto& open : open_) {
            if (open.file) std::fclose(open.file);
        }
    }

    // Appends the bytes to the family's current segment; returns {segment, offset}
    std::pair<u32, u64> append(Family family, std::span<const u8> bytes) {
        Open& open = open_[size_t(family)];
        if (!open.file || index_.segments[open.segment].size + bytes.size() > kSegmentLimit) startSegment(family);

        SegmentRow& row = index_.segments[open.segment];
        const u64 offset = row.size;
        if (!bytes.empty() && std::fwrite(bytes.data(), 1, bytes.size(), open.file) != bytes.size()) {
            throw Gear::LoadError("can't write " + (output_ / row.fileName).string());
        }

        row.size += bytes.size();
        return {open.segment, offset};
    }

    void close() {
        for (auto& open : open_) {
            if (open.file && std::fclose(open.file) != 0) throw Gear::LoadError("can't finish a segment");
            open.file = nullptr;
        }
    }

private:
    struct Open {
        std::FILE* file = nullptr;
        u32 segment = 0;
        u32 count = 0;
    };

    void startSegment(Family family) {
        Open& open = open_[size_t(family)];
        if (open.file && std::fclose(open.file) != 0) throw Gear::LoadError("can't finish a segment");

        char name[32];
        std::snprintf(name, sizeof name, "%s_%03u.seg", kFamilyNames[size_t(family)], open.count++);
        open.file = std::fopen((output_ / name).c_str(), "wb");
        if (!open.file) throw Gear::LoadError("can't create " + (output_ / name).string());
        open.segment = u32(index_.segments.size());
        index_.segments.push_back({name, 0});
    }

    std::filesystem::path output_;
    PackIndex& index_;
    Open open_[4];
};

}  // namespace

EncodedContent encodeContent(const SourceContent& content, const std::vector<u8>& bytes,
                             const TextureDecision& decision, const PackOptions& options, AstcEncoder* astc) {
    EncodedContent out;
    if (content.kind == ContentKind::Texture && content.texture) {
        encodeTexture(out, content, bytes, decision, options, astc);
        return out;
    }

    if (content.kind == ContentKind::Sound && content.wave) {
        encodeWave(out, content, bytes, options);
        return out;
    }

    // Video is stored as it is (Bink is compressed already); the rest in parts of a retail chunk's size
    const bool compress = content.kind != ContentKind::Video;
    const size_t part = compress ? kZstdPartBytes : std::max<size_t>(bytes.size(), 1);
    for (size_t offset = 0; offset < bytes.size() || offset == 0; offset += part) {
        const size_t size = std::min(part, bytes.size() - offset);
        out.pieces.push_back(storePiece(std::span<const u8>(bytes).subspan(offset, size), PieceRole::Whole, Tier::Base,
                                        0, options.zstdLevel, compress));
        if (bytes.empty()) break;
    }

    out.storedOriginalSize = bytes.size();
    return out;
}

PackPlan planPack(const SourceScan& scan, const std::vector<TextureDecision>& decisions, const PackOptions& options) {
    PackPlan plan;
    plan.contents = scan.contents.size();

    // The estimate: a deterministic sample of each kind (every Nth content until the kind's sample bytes are met),
    // encoded with the options; its ratio applied to the kind's bytes
    constexpr size_t kKinds = 5;
    u64 kindBytes[kKinds] = {};
    u64 kindCount[kKinds] = {};
    for (const SourceContent& content : scan.contents) {
        kindBytes[size_t(content.kind)] += content.size;
        kindCount[size_t(content.kind)]++;
        plan.inputBytes += content.size;
        plan.bytesUpperBound += content.size + content.size / kCodecOverheadDivisor + kCodecOverheadFixed;
    }

    u64 entries = 0;
    for (const SourceArchive& archive : scan.archives) entries += archive.entryContents.size();
    const u64 indexBytes = (entries + scan.contents.size() * 4) * kIndexBytesPerEntry;
    plan.bytesUpperBound += indexBytes;

    std::unique_ptr<AstcEncoder> astc;
    if (options.target == Target::Mobile) astc = std::make_unique<AstcEncoder>(options.astcQuality);

    for (size_t kind = 0; kind < kKinds; kind++) {
        if (kindBytes[kind] == 0) continue;
        const u64 average = std::max<u64>(1, kindBytes[kind] / kindCount[kind]);
        const u64 wanted = std::max<u64>(1, std::min(kindCount[kind], kSampleBytesPerKind / average));
        const u64 step = std::max<u64>(1, kindCount[kind] / wanted);

        u64 seen = 0, sampledIn = 0, sampledOut = 0;
        for (u32 index = 0; index < scan.contents.size() && sampledIn < kSampleBytesPerKind; index++) {
            const SourceContent& content = scan.contents[index];
            if (size_t(content.kind) != kind || seen++ % step != 0) continue;
            const EncodedContent encoded =
                encodeContent(content, scan.readContent(index), decisions[index], options, astc.get());
            sampledIn += content.size;
            for (const EncodedPiece& piece : encoded.pieces) {
                if (options.omitHeldBack && piece.tier != Tier::Base) continue;
                sampledOut += piece.stored.size();
            }
        }

        plan.bytesEstimate += sampledIn ? u64(double(kindBytes[kind]) * double(sampledOut) / double(sampledIn)) : 0;
    }

    plan.bytesEstimate += indexBytes / 4;  // the index is zstd-compressed

    std::error_code error;
    std::filesystem::path probe = options.output;
    while (!probe.empty() && !std::filesystem::exists(probe, error)) probe = probe.parent_path();
    const auto space = std::filesystem::space(probe.empty() ? std::filesystem::current_path() : probe, error);
    plan.freeBytes = error ? 0 : space.available;
    return plan;
}

PackResult pack(const SourceScan& scan, const std::vector<TextureDecision>& decisions, const PackOptions& options,
                const ProgressSink& progress, const CancelToken& cancel) {
    if (options.target == Target::Mobile && !astcAvailable()) {
        throw Gear::LoadError("the mobile target needs astcenc, and this build has none (ZD_ASTCENC_ROOT)");
    }

    if (options.heldBackLevels > 2) throw Gear::LoadError("at most 2 levels can be held back (Mip0 and Mip1)");

    std::filesystem::create_directories(options.output);
    if (std::filesystem::exists(options.output / kIndexFileName)) {
        if (!options.replace) {
            throw Gear::LoadError(options.output.string() + " already holds a pack (replace it with --replace)");
        }

        std::filesystem::remove(options.output / kIndexFileName);
    }

    removeLeftovers(options.output);

    PackIndex index;
    PackHeader& header = index.header;
    header.target = options.target;
    header.heldBackLevels = options.heldBackLevels;
    header.flacSound = options.flacSound;
    header.lossySound = options.lossyVorbisQuality.has_value();
    header.lossyQuality =
        options.lossyVorbisQuality ? u8(std::clamp(*options.lossyVorbisQuality, 0.0f, 1.0f) * 100) : 0;
    header.zstdLevel = u8(options.zstdLevel);
    header.omittedTiers = options.omitHeldBack;
    header.sourceArchiveCount = u32(scan.archives.size());
    header.sourceBytes = scan.sourceBytes;
    header.sourceDigest = scan.sourceDigest;
    header.policyText = policyText();

    // The archives and their entries, as the source has them
    for (const SourceArchive& archive : scan.archives) {
        ArchiveRow row;
        row.name = archive.name;
        row.firstEntry = u32(index.entries.size());
        const auto& entries = archive.archive->entries();
        for (size_t e = 0; e < entries.size(); e++) {
            index.entries.push_back({entries[e].key, archive.entryContents[e], entries[e].name});
        }

        row.entryCount = u32(index.entries.size()) - row.firstEntry;
        index.archives.push_back(std::move(row));
    }

    PackResult result;
    SegmentWriter writer(options.output, index);
    const unsigned threads = resolveThreads(options.threads);
    const size_t window = size_t(threads) * kWindowPerThread;
    u64 totalBytes = 0;
    for (const SourceContent& content : scan.contents) totalBytes += content.size;

    std::vector<std::unique_ptr<AstcEncoder>> encoders(threads);
    std::mutex encoderMutex;
    std::vector<AstcEncoder*> freeEncoders;
    if (options.target == Target::Mobile) {
        for (auto& encoder : encoders) {
            encoder = std::make_unique<AstcEncoder>(options.astcQuality);
            freeEncoders.push_back(encoder.get());
        }
    }

    u64 bytesDone = 0;
    auto lastReport = std::chrono::steady_clock::now();
    for (size_t first = 0; first < scan.contents.size(); first += window) {
        if (cancel.cancelled()) throw Cancelled();
        const size_t count = std::min(window, scan.contents.size() - first);
        std::vector<EncodedContent> encoded(count);

        parallelFor(count, threads, 1, [&](size_t offset) {
            if (cancel.cancelled()) throw Cancelled();
            const u32 content = u32(first + offset);
            AstcEncoder* astc = nullptr;
            if (options.target == Target::Mobile) {
                std::lock_guard<std::mutex> lock(encoderMutex);
                astc = freeEncoders.back();
                freeEncoders.pop_back();
            }

            try {
                encoded[offset] =
                    encodeContent(scan.contents[content], scan.readContent(content), decisions[content], options, astc);
            } catch (...) {
                if (astc) {
                    std::lock_guard<std::mutex> lock(encoderMutex);
                    freeEncoders.push_back(astc);
                }

                throw;
            }

            if (astc) {
                std::lock_guard<std::mutex> lock(encoderMutex);
                freeEncoders.push_back(astc);
            }
        });

        // Written in content order
        for (size_t offset = 0; offset < count; offset++) {
            const SourceContent& source = scan.contents[first + offset];
            EncodedContent& content = encoded[offset];
            ContentRow row;
            row.digest = source.digest;
            row.size = source.size;
            row.storedOriginalSize = content.storedOriginalSize;
            row.kind = source.kind;
            row.transform = content.transform;
            row.textureClass = decisions[first + offset].textureClass;
            row.textureFormat = content.textureFormat;
            row.firstChunk = u32(index.chunks.size());

            for (EncodedPiece& piece : content.pieces) {
                ChunkRow chunk;
                chunk.storedSize = u32(piece.stored.size());
                chunk.originalSize = piece.originalSize;
                chunk.codec = piece.codec;
                chunk.role = piece.role;
                chunk.tier = piece.tier;
                chunk.level = piece.level;
                chunk.checksum = xxh64(piece.stored);
                if (options.omitHeldBack && piece.tier != Tier::Base) {
                    result.omittedBytes += piece.stored.size();
                } else {
                    const auto [segment, at] = writer.append(familyOf(piece.tier, source.kind), piece.stored);
                    chunk.segment = segment;
                    chunk.offset = at;
                    result.storedBytes += piece.stored.size();
                }

                index.chunks.push_back(chunk);
            }

            row.chunkCount = u32(index.chunks.size()) - row.firstChunk;
            index.contents.push_back(row);
            bytesDone += source.size;
        }

        const auto now = std::chrono::steady_clock::now();
        if (progress && (now - lastReport >= kProgressInterval || first + count == scan.contents.size())) {
            lastReport = now;
            progress({"pack", first + count, scan.contents.size(), bytesDone, totalBytes,
                      scan.contents[first + count - 1].name});
        }
    }

    writer.close();

    // The index last, under a temporary name, then renamed: a pack without it is unfinished
    const std::filesystem::path temporary = options.output / (std::string(kIndexFileName) + ".tmp");
    index.save(temporary);
    std::filesystem::rename(temporary, options.output / kIndexFileName);

    result.contents = index.contents.size();
    result.chunks = index.chunks.size();
    result.indexBytes = std::filesystem::file_size(options.output / kIndexFileName);
    return result;
}

}  // namespace Host::DataPack
