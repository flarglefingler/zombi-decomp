#include "DataPack/BfzPacker.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "DataPack/AstcEncode.h"
#include "DataPack/AstcTexture.h"
#include "DataPack/BfzSoundChunk.h"
#include "DataPack/ParallelFor.h"

namespace Host::DataPack {

namespace {

constexpr u64 kPartSourceBytes = u64(256) << 20;
constexpr const char* kCommonFamilies[] = {"Gen_Common", "SndStream_Common", "Video_Common"};
constexpr const char* kDefaultCommon = "Gen_Common";
constexpr const char* kMip0Family = "Mip0_Common";
constexpr const char* kArchiveSuffix = ".lin.bfz";
constexpr const char* kMip0Extension = ".mip0";
constexpr const char* kSpillName = "mip0.spill.tmp";
constexpr BfzType kTypeOrder[] = {BfzType::Lzo, BfzType::Lzma, BfzType::FlacSound, BfzType::Stored};
constexpr size_t kMaxNameLength = 0x3F;

bool endsWith(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// An archive's family: its name without ".lin.bfz" and the part number ("Wor_87D11E44_1.lin.bfz" -> "Wor_87D11E44")
std::string familyOf(const std::string& archiveName) {
    std::string name = archiveName;
    if (endsWith(name, kArchiveSuffix)) name.resize(name.size() - std::string(kArchiveSuffix).size());
    const size_t underscore = name.rfind('_');
    if (underscore != std::string::npos && underscore + 1 < name.size() &&
        std::all_of(name.begin() + long(underscore) + 1, name.end(), [](char c) { return std::isdigit(u8(c)); })) {
        name.resize(underscore);
    }

    return name;
}

bool isCommon(const std::string& family) {
    return std::any_of(std::begin(kCommonFamilies), std::end(kCommonFamilies),
                       [&](const char* common) { return family == common; });
}

BfzType typeFor(const SourceContent& content, const BfzOptions& options) {
    if (options.profile == BfzProfile::Compatible) return BfzType::Lzo;
    switch (content.kind) {
        case ContentKind::Texture:
            return options.lzmaTextures ? BfzType::Lzma : BfzType::Lzo;
        case ContentKind::Sound:
            return content.wave ? BfzType::FlacSound : BfzType::Lzma;
        case ContentKind::Video:
            return BfzType::Stored;
        default:
            return BfzType::Lzma;
    }
}

BfzType textureType(const BfzOptions& options) {
    if (options.profile == BfzProfile::Compatible) return BfzType::Lzo;
    return options.lzmaTextures ? BfzType::Lzma : BfzType::Lzo;
}

bool splits(const SourceContent& content, const TextureDecision& decision, const BfzOptions& options) {
    return options.target == Target::Mobile && decision.heldBack >= 1 && content.kind == ContentKind::Texture &&
           content.texture && content.texture->faces == 1 && content.texture->mips >= 2;
}

std::string stemOf(const std::string& name) {
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}


// ASTC encoders for the worker threads, one each, handed out and back
class EncoderPool {
public:
    EncoderPool(bool wanted, unsigned threads, float quality) {
        if (!wanted) return;
        for (unsigned i = 0; i < threads; i++) {
            encoders_.push_back(std::make_unique<AstcEncoder>(quality));
            free_.push_back(encoders_.back().get());
        }
    }

    AstcEncoder* take() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (free_.empty()) return nullptr;
        AstcEncoder* encoder = free_.back();
        free_.pop_back();
        return encoder;
    }

    void give(AstcEncoder* encoder) {
        if (!encoder) return;
        std::lock_guard<std::mutex> lock(mutex_);
        free_.push_back(encoder);
    }

private:
    std::vector<std::unique_ptr<AstcEncoder>> encoders_;
    std::vector<AstcEncoder*> free_;
    std::mutex mutex_;
};

// The top levels of split textures, kept on disk between the archive that holds the reduced .tdt and Mip0_Common
class Spill {
public:
    explicit Spill(const std::filesystem::path& path) : path_(path) {
        fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (fd_ < 0) throw Gear::LoadError("can't create " + path.string());
    }

    ~Spill() {
        ::close(fd_);
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    void put(u32 content, std::span<const u8> bytes) {
        u64 at;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            at = size_;
            size_ += bytes.size();
            where_[content] = {at, bytes.size()};
        }

        if (::pwrite(fd_, bytes.data(), bytes.size(), off_t(at)) != ssize_t(bytes.size())) {
            throw Gear::LoadError("can't write " + path_.string());
        }
    }

    std::vector<u8> get(u32 content) const {
        std::pair<u64, u64> place;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto found = where_.find(content);
            if (found == where_.end()) throw Gear::LoadError("a .mip0 was never spilled");
            place = found->second;
        }

        std::vector<u8> out(place.second);
        if (::pread(fd_, out.data(), out.size(), off_t(place.first)) != ssize_t(out.size())) {
            throw Gear::LoadError("can't read " + path_.string());
        }

        return out;
    }

private:
    std::filesystem::path path_;
    int fd_ = -1;
    mutable std::mutex mutex_;
    u64 size_ = 0;
    std::unordered_map<u32, std::pair<u64, u64>> where_;
};

}  // namespace

std::string mip0EntryName(const std::string& textureName, u32 textureKey, bool withKey) {
    const std::string stem = stemOf(textureName);
    const std::string tail = (withKey ? Gear::format(".%08X", textureKey) : std::string()) + kMip0Extension;
    return stem.substr(0, std::min(stem.size(), kMaxNameLength - tail.size())) + tail;
}

BfzPlan planBfz(const SourceScan& scan, const std::vector<TextureDecision>& decisions, const BfzOptions& options) {
    BfzPlan plan;

    // The families, in the order their archives come
    std::vector<std::string> families;
    std::unordered_map<std::string, u32> familyIds;
    auto familyId = [&](const std::string& family) {
        auto [it, added] = familyIds.emplace(family, u32(families.size()));
        if (added) families.push_back(family);
        return it->second;
    };

    // Each content's families and each key's first entry, in the order the archives list them
    std::vector<std::vector<u32>> contentFamilies(scan.contents.size());
    std::vector<std::vector<u32>> contentKeys(scan.contents.size());
    std::unordered_set<u32> seenKeys;
    for (const SourceArchive& archive : scan.archives) {
        const u32 family = familyId(familyOf(archive.name));
        const auto& entries = archive.archive->entries();
        for (size_t e = 0; e < entries.size(); e++) {
            const u32 content = archive.entryContents[e];
            auto& list = contentFamilies[content];
            if (std::find(list.begin(), list.end(), family) == list.end()) list.push_back(family);
            if (seenKeys.insert(entries[e].key).second) contentKeys[content].push_back(entries[e].key);
        }
    }

    plan.keys = seenKeys.size();
    plan.contents = scan.contents.size();
    const u32 mip0Family = familyId(kMip0Family);

    // Each content's home family
    std::vector<u32> home(scan.contents.size(), 0);
    for (size_t content = 0; content < scan.contents.size(); content++) {
        const auto& list = contentFamilies[content];
        if (list.size() == 1) {
            home[content] = list[0];
            continue;
        }

        auto common = std::find_if(list.begin(), list.end(), [&](u32 family) { return isCommon(families[family]); });
        home[content] = common != list.end() ? *common : familyId(kDefaultCommon);
    }

    // The slots of each (family, type) group, in content order
    std::map<std::pair<u32, u32>, std::vector<BfzSlotPlan>> groups;
    for (u32 content = 0; content < scan.contents.size(); content++) {
        const SourceContent& source = scan.contents[content];
        if (contentFamilies[content].empty()) continue;  // no entry holds it
        if (splits(source, decisions[content], options)) {
            plan.splitTextures++;
            groups[{home[content], u32(typeFor(source, options))}].push_back({content, BfzSlotPart::Reduced});
            if (!options.omitHeldBack) {
                groups[{mip0Family, u32(textureType(options))}].push_back({content, BfzSlotPart::TopLevel});
            }
        } else {
            groups[{home[content], u32(typeFor(source, options))}].push_back({content, BfzSlotPart::Whole});
        }
    }

    // The .mip0 names and keys
    std::unordered_map<std::string, u32> mip0NameContent;
    u32 nextMip0Key = kMip0FirstKey;

    auto sourceBytesOf = [&](const BfzSlotPlan& slot) -> u64 {
        const SourceContent& source = scan.contents[slot.content];
        if (slot.part == BfzSlotPart::Whole) return source.size;
        const u64 top = source.texture->levels[0].pixelSize;
        return slot.part == BfzSlotPart::TopLevel ? top : source.size - top;
    };

    // The parts: the families in order, Mip0_Common last; each family's groups in the type order
    std::vector<u32> familyOrder;
    for (u32 family = 0; family < families.size(); family++) {
        if (family != mip0Family) familyOrder.push_back(family);
    }

    familyOrder.push_back(mip0Family);
    for (u32 family : familyOrder) {
        u32 part = 0;
        for (BfzType type : kTypeOrder) {
            auto found = groups.find({family, u32(type)});
            if (found == groups.end()) continue;

            BfzArchivePlan* archive = nullptr;
            for (const BfzSlotPlan& slot : found->second) {
                const u64 bytes = sourceBytesOf(slot);
                if (!archive || (archive->sourceBytes + bytes > kPartSourceBytes && !archive->slots.empty())) {
                    plan.archives.emplace_back();
                    archive = &plan.archives.back();
                    archive->family = families[family];
                    archive->fileName = Gear::format("%s_%u%s", families[family].c_str(), part++, kArchiveSuffix);
                    archive->type = type;
                }

                const u32 slotIndex = u32(archive->slots.size());
                archive->slots.push_back(slot);
                archive->sourceBytes += bytes;

                for (u32 key : contentKeys[slot.content]) {
                    auto name = scan.keyNames.find(key);
                    const std::string keyName = name == scan.keyNames.end() ? std::string() : name->second;
                    if (slot.part != BfzSlotPart::TopLevel) {
                        archive->entries.push_back({key, keyName, slotIndex});
                        continue;
                    }

                    // A .mip0 entry for this key of the texture
                    const u32 mip0Key = nextMip0Key++;
                    if (scan.keyContent.count(mip0Key)) {
                        throw Gear::LoadError(Gear::format("the .mip0 key %08X is a retail key", mip0Key));
                    }

                    std::string entryName = mip0EntryName(keyName, key, false);
                    auto [owner, added] = mip0NameContent.emplace(entryName, slot.content);
                    if (!added && owner->second != slot.content) {
                        entryName = mip0EntryName(keyName, key, true);
                        plan.mip0NamesWithKey++;
                    }

                    archive->entries.push_back({mip0Key, entryName, slotIndex});
                    plan.mip0Entries++;
                }
            }
        }
    }

    // The loose files: every other regular file of the folder, hidden ones aside
    for (const auto& item : std::filesystem::directory_iterator(scan.dataDir)) {
        const std::string name = item.path().filename().string();
        if (!item.is_regular_file() || name.empty() || name[0] == '.' || item.path().extension() == ".bfz") continue;
        plan.looseFiles.push_back(name);
    }

    std::sort(plan.looseFiles.begin(), plan.looseFiles.end());
    return plan;
}

BfzResult writeBfzFolder(const SourceScan& scan, const std::vector<TextureDecision>& decisions,
                         const BfzOptions& options, const ProgressSink& progress, const CancelToken& cancel) {
    const bool mobile = options.target == Target::Mobile;
    if (mobile && !astcAvailable()) {
        throw Gear::LoadError("the mobile target needs astcenc, and this build has none (ZD_ASTCENC_ROOT)");
    }

    const BfzPlan plan = planBfz(scan, decisions, options);

    // The output folder: refused when it holds archives already, unless replacing (then only our files go)
    std::filesystem::create_directories(options.output);
    for (const auto& item : std::filesystem::directory_iterator(options.output)) {
        const std::string name = item.path().filename().string();
        const bool ours = endsWith(name, ".bfz") || endsWith(name, ".bfz.tmp") || name == kSpillName ||
                          std::find(plan.looseFiles.begin(), plan.looseFiles.end(), name) != plan.looseFiles.end();
        if (!ours) continue;
        if (!options.replace && endsWith(name, ".bfz")) {
            throw Gear::LoadError(options.output.string() + " already holds archives (replace them with --replace)");
        }

        std::filesystem::remove(item.path());
    }

    const unsigned threads = resolveThreads(options.threads);
    EncoderPool encoders(mobile, threads, options.astcQuality);
    std::unique_ptr<Spill> spill;
    if (mobile && !options.omitHeldBack) spill = std::make_unique<Spill>(options.output / kSpillName);

    BfzResult result;
    std::mutex omittedMutex;
    u64 bytesTotal = 0, bytesDone = 0;
    for (const BfzArchivePlan& archive : plan.archives) bytesTotal += archive.sourceBytes;

    for (size_t a = 0; a < plan.archives.size(); a++) {
        if (cancel.cancelled()) throw Cancelled();
        const BfzArchivePlan& archive = plan.archives[a];
        if (progress) progress({"bfz", a, plan.archives.size(), bytesDone, bytesTotal, archive.fileName});

        // Each slot's bytes, made on the workers
        std::vector<std::vector<u8>> slots(archive.slots.size());
        parallelFor(archive.slots.size(), threads, 1, [&](size_t index) {
            if (cancel.cancelled()) throw Cancelled();
            const BfzSlotPlan& slot = archive.slots[index];
            if (slot.part == BfzSlotPart::TopLevel) {
                slots[index] = spill->get(slot.content);
                return;
            }

            const SourceContent& source = scan.contents[slot.content];
            std::vector<u8> bytes = scan.readContent(slot.content);
            if (mobile && source.kind == ContentKind::Texture && source.texture &&
                isBlockCompressedFormat(source.texture->format)) {
                AstcEncoder* encoder = encoders.take();
                try {
                    bytes = astcTexture(*source.texture, bytes, decisions[slot.content], *encoder).file;
                } catch (...) {
                    encoders.give(encoder);
                    throw;
                }

                encoders.give(encoder);
            }

            if (slot.part == BfzSlotPart::Reduced) {
                std::optional<SplitTexture> split = splitTopLevel(bytes);
                if (!split) throw Gear::LoadError(source.name + ": the texture doesn't split");
                if (spill) {
                    spill->put(slot.content, split->mip0);
                } else {
                    std::lock_guard<std::mutex> lock(omittedMutex);
                    result.omittedBytes += split->mip0.size();
                }

                bytes = std::move(split->reduced);
            }

            slots[index] = std::move(bytes);
        });

        std::vector<u64> slotSizes;
        u64 total = 0;
        for (const auto& bytes : slots) {
            slotSizes.push_back(bytes.size());
            total += bytes.size();
        }

        std::vector<u8> data;
        data.reserve(total);
        for (auto& bytes : slots) {
            data.insert(data.end(), bytes.begin(), bytes.end());
            std::vector<u8>().swap(bytes);
        }

        BfzChunkEncoder encoder;
        if (archive.type == BfzType::FlacSound) {
            // The waves' PCM in the unpacked address space
            const u32 chunks = u32((total + kBfzChunkBytes - 1) / kBfzChunkBytes);
            u64 offset = bfzDataStart(archive.entries.size(), chunks);
            auto ranges = std::make_shared<std::vector<PcmRange>>();
            for (size_t index = 0; index < archive.slots.size(); index++) {
                const SourceContent& source = scan.contents[archive.slots[index].content];
                if (source.wave) {
                    ranges->push_back({offset + source.wave->pcmOffset, source.wave->pcmSize, source.wave->format});
                }

                offset += slotSizes[index];
            }

            encoder = [ranges](std::span<const u8> chunk, u64 unpackedOffset) {
                return soundChunkCompress(chunk, unpackedOffset, *ranges);
            };
        } else {
            encoder = bfzEncoderFor(archive.type);
        }

        const BfzWriteResult written = writeBfz(options.output / archive.fileName, archive.type, slotSizes,
                                                archive.entries, data, encoder, threads);
        result.archives.push_back(
            {archive.fileName, archive.type, archive.entries.size(), written.unpackedBytes, written.fileBytes});
        result.fileBytes += written.fileBytes;
        bytesDone += archive.sourceBytes;
    }

    for (const std::string& name : plan.looseFiles) {
        std::filesystem::copy_file(scan.dataDir / name, options.output / name,
                                   std::filesystem::copy_options::overwrite_existing);
        result.looseBytes += std::filesystem::file_size(options.output / name);
    }

    if (progress) progress({"bfz", plan.archives.size(), plan.archives.size(), bytesTotal, bytesTotal, ""});
    return result;
}

}  // namespace Host::DataPack
