#include "txt/text_file.h"

#include "core/bytes.h"

namespace txt {

const TextFile::Entry* TextFile::byRank(u32 rank) const {
    for (const Entry& e : entries)
        if (e.rank == rank) return &e;
    return nullptr;
}

const TextFile::Entry* TextFile::byId(u32 id) const {
    for (const Entry& e : entries)
        if (e.id == id) return &e;
    return nullptr;
}

TextFile parseTextFile(const res::Resource& resource) {
    resource.expectTag("TXD_");
    const auto data = resource.data();
    TextFile f;
    if (data.empty()) return f;  // 0x709F50: no data, no entries
    const u32 version = resource.version();
    if (version < 10) throw core::LoadError(core::format(".txd: version %u", version));
    res::Reader r(data);  // (a short file: core::LoadError)
    const u32 count = r.readU32();  // itemCount
    for (u32 i = 0; i < count; i++) {
        // 0x70A190
        TextFile::Entry e;
        e.id = r.readU32();         // mu_Id
        e.rank = r.readU32();       // mu_Rank
        e.attribute = r.readU32();  // mu_Attribute
        r.readU8();                 // mu_Category
        const u32 enabled = r.readU8(), disabled = r.readU8(), linked = r.readU8(), variants = r.readU8();
        r.readF32();  // mf_Period
        e.lineKey = r.readU32();  // mat_TextEntries[0..3].h_Key
        r.skip(12);
        r.skip(4 * size_t(enabled + disabled + linked));  // their u_RefIds
        for (u32 v = 0; v < variants; v++) e.variants.push_back(r.readU32());  // mat_VariantsItems
        r.skip(0x40);  // the stream's skip of 0x40 bytes (the OASIS label)
        r.skip(8);     // mu_OasisLineId, mu_OasisDialogId (0x54B530: skipped)
        e.user0 = r.readU16();  // mu16_User0
        e.user1 = r.readU16();  // mu16_User1
        // the reflection chunk (0x705AD0 -> 0x6201A0): the DLL registers rabbids::TXDLine, so
        // every entry has one
        r.skip(8);  // _chunkHeader.m_id
        const u32 size = r.readU32();
        if (size & 0x80000000u) r.readU32();  // m_nbChild
        r.skip(size & 0x7FFFFFFFu);
        f.entries.push_back(e);
    }
    f.trailingBytes = r.remaining();
    return f;
}

namespace {

// UTF-16LE (with surrogate pairs) to UTF-8, up to the first null
std::string utf8(const u8* p, size_t bytes) {
    std::string out;
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        u32 c = u32(p[i]) | u32(p[i + 1]) << 8;
        if (c == 0) break;
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < bytes) {
            const u32 lo = u32(p[i + 2]) | u32(p[i + 3]) << 8;
            c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
            i += 2;
        }
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += char(0xE0 | (c >> 12));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        } else {
            out += char(0xF0 | (c >> 18));
            out += char(0x80 | ((c >> 12) & 0x3F));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    }
    return out;
}

}  // namespace

std::vector<std::string> parseLine(const res::Resource& resource) {
    // 13 bytes, the label (u32 byte length + UTF-16), 2 bytes, then per language a u32 byte length
    // and the UTF-16 string, each followed by 12 bytes [I]
    resource.expectTag("OLI_");
    const auto data = resource.data();
    std::vector<std::string> out;
    size_t p = 13;
    if (p + 4 > data.size()) throw core::LoadError(".oli: too short");
    p += 4 + core::readU32(data.data() + p) + 2;
    while (p + 4 <= data.size()) {
        const u32 n = core::readU32(data.data() + p);
        if (n == 0 || p + 4 + n > data.size()) break;
        out.push_back(utf8(data.data() + p + 4, n));
        p += 4 + n + 12;
    }
    if (out.empty()) throw core::LoadError(".oli: no string");
    return out;
}

}  // namespace txt
