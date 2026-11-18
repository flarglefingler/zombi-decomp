#include "DataPack/Statistics.h"

#include <cstdarg>
#include <cstdio>
#include <map>

namespace Host::DataPack {

namespace {

constexpr double kMiB = 1024.0 * 1024.0;
constexpr double kGiB = kMiB * 1024.0;
constexpr size_t kKinds = 5;
constexpr u32 kLevelRows = 4;  // mip 0, 1, 2, then 3 and smaller

void line(std::string& out, const char* format, ...) {
    char buffer[512];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(buffer, sizeof buffer, format, arguments);
    va_end(arguments);
    out += buffer;
    out += '\n';
}

const char* formatName(u8 format) {
    switch (format) {
        case kFormatA8R8G8B8:
            return "A8R8G8B8";
        case kFormatDxt1:
            return "DXT1";
        case kFormatDxt3:
            return "DXT3";
        case kFormatDxt5:
            return "DXT5";
        case kFormatL8:
            return "L8";
        case kFormatA8L8:
            return "A8L8";
        case kFormatBc4:
            return "BC4";
        case kFormatBc5:
            return "BC5";
        default:
            return "?";
    }
}

u64 levelBytes(const TextureLayout& layout) {
    u64 total = 0;
    for (const TextureLevelPiece& level : layout.levels) total += level.pixelSize;
    return total;
}

}  // namespace

std::string scanStatistics(const SourceScan& scan, const std::vector<TextureDecision>& decisions) {
    std::string out;

    u64 entries = 0;
    for (const SourceArchive& archive : scan.archives) entries += archive.entryContents.size();
    line(out, "archives %zu, %.2f GiB on disk", scan.archives.size(), double(scan.sourceBytes) / kGiB);
    line(out, "entries (copies) %llu, keys %zu, unique contents %zu, keys whose copies differ %llu",
         (unsigned long long)entries, scan.keyContent.size(), scan.contents.size(),
         (unsigned long long)scan.keysWithDifferingCopies);

    // Bytes by kind: every copy, and one per content
    u64 allBytes[kKinds] = {}, uniqueBytes[kKinds] = {};
    for (const SourceContent& content : scan.contents) {
        allBytes[size_t(content.kind)] += content.size * content.copies;
        uniqueBytes[size_t(content.kind)] += content.size;
    }

    line(out, "\n%-10s %12s %12s", "kind", "all GiB", "unique GiB");
    u64 allTotal = 0, uniqueTotal = 0;
    for (size_t kind = 0; kind < kKinds; kind++) {
        line(out, "%-10s %12.2f %12.2f", contentKindName(ContentKind(kind)), double(allBytes[kind]) / kGiB,
             double(uniqueBytes[kind]) / kGiB);
        allTotal += allBytes[kind];
        uniqueTotal += uniqueBytes[kind];
    }

    line(out, "%-10s %12.2f %12.2f   (unpacked bytes)", "total", double(allTotal) / kGiB, double(uniqueTotal) / kGiB);

    // Textures: formats, sizes, levels
    std::map<u8, std::pair<u64, u64>> formats;
    std::map<u32, std::pair<u64, u64>> sizes;
    u64 levels[kLevelRows] = {};
    u64 flat = 0, cube = 0, single = 0, textureBytes = 0;
    for (const SourceContent& content : scan.contents) {
        if (content.kind != ContentKind::Texture) continue;
        const TextureLayout& layout = *content.texture;
        if (layout.faces != 1) {
            cube++;
            continue;
        }

        flat++;
        if (layout.mips == 1) single++;
        const u64 bytes = levelBytes(layout);
        textureBytes += bytes;
        formats[layout.format].first++;
        formats[layout.format].second += bytes;

        u32 bucket = 4;
        while (bucket < std::max(layout.levels[0].width, layout.levels[0].height)) bucket *= 2;
        sizes[bucket].first++;
        sizes[bucket].second += bytes;
        for (const TextureLevelPiece& level : layout.levels)
            levels[std::min(level.level, kLevelRows - 1)] += level.pixelSize;
    }

    line(out, "\ntextures: %llu flat (%llu with one level), %llu cube maps, %.0f MiB of flat levels",
         (unsigned long long)flat, (unsigned long long)single, (unsigned long long)cube, double(textureBytes) / kMiB);
    for (const auto& [format, row] : formats) {
        line(out, "  %-9s %7llu %8.0f MiB", formatName(format), (unsigned long long)row.first,
             double(row.second) / kMiB);
    }

    line(out, "  larger side up to: count, MiB, share");
    for (const auto& [bucket, row] : sizes) {
        line(out, "  %5u %7llu %8.0f %5.1f%%", bucket, (unsigned long long)row.first, double(row.second) / kMiB,
             textureBytes ? 100.0 * double(row.second) / double(textureBytes) : 0.0);
    }

    line(out, "  level shares: mip0 %.1f%%, mip1 %.1f%%, mip2 %.1f%%, smaller %.1f%%",
         100.0 * double(levels[0]) / double(textureBytes ? textureBytes : 1),
         100.0 * double(levels[1]) / double(textureBytes ? textureBytes : 1),
         100.0 * double(levels[2]) / double(textureBytes ? textureBytes : 1),
         100.0 * double(levels[3]) / double(textureBytes ? textureBytes : 1));

    // Classes, and what each held-back depth leaves resident
    struct ClassRow {
        u64 count = 0, bytes = 0, diskBytes = 0, tiered = 0, mip0 = 0, mip1 = 0;
    };

    std::map<size_t, ClassRow> classes;
    for (u32 index = 0; index < scan.contents.size(); index++) {
        const SourceContent& content = scan.contents[index];
        if (content.kind != ContentKind::Texture) continue;
        const TextureDecision& decision = decisions[index];
        size_t order = kTexturePolicy.size();
        for (size_t i = 0; i < kTexturePolicy.size(); i++) {
            if (kTexturePolicy[i].textureClass == decision.textureClass) order = i;
        }

        ClassRow& row = classes[order];
        const u64 bytes = levelBytes(*content.texture);
        row.count++;
        row.bytes += bytes;
        row.diskBytes += content.size * content.copies;
        if (decision.heldBack > 0) {
            row.tiered++;
            row.mip0 += content.texture->levels[0].pixelSize;
        }

        if (decision.heldBack > 1) row.mip1 += content.texture->levels[1].pixelSize;
    }

    line(out, "\n%-15s %7s %9s %10s %7s %9s %9s", "class", "count", "MiB", "GiB copies", "tiered", "mip0 MiB",
         "mip1 MiB");
    u64 held0 = 0, held1 = 0;
    for (const auto& [order, row] : classes) {
        const char* name = order < kTexturePolicy.size() ? textureClassName(kTexturePolicy[order].textureClass) : "-";
        line(out, "%-15s %7llu %9.0f %10.2f %7llu %9.0f %9.0f", name, (unsigned long long)row.count,
             double(row.bytes) / kMiB, double(row.diskBytes) / kGiB, (unsigned long long)row.tiered,
             double(row.mip0) / kMiB, double(row.mip1) / kMiB);
        held0 += row.mip0;
        held1 += row.mip1;
    }

    line(out, "resident without the held-back levels: %.0f MiB of %.0f (%.1f%%)",
         double(textureBytes - held0 - held1) / kMiB, double(textureBytes) / kMiB,
         100.0 * double(textureBytes - held0 - held1) / double(textureBytes ? textureBytes : 1));
    return out;
}

}  // namespace Host::DataPack
