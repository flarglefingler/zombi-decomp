#include "Texts/DialogSDK.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Resources/Set.h"
#include "Resource/ResourceContainer.h"
#include "Gear/Bytes.h"

// DialogSDK (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DialogSDK.cpp                     (no class of its own)
//   TextModifier.cpp                  (no class of its own)
//   DialogTexts.cpp                   (no class of its own)

namespace LyN::Texts {

const TextFile* DialogSdk::file(u32 key) {
    if (auto it = files_.find(key); it != files_.end()) return it->second.get();
    std::unique_ptr<TextFile> f;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");
        f = std::make_unique<TextFile>(parseTextFile(LyN::Resource::Resource(std::move(*bytes))));
    } catch (const std::exception& e) {
        Gear::logCoded("TXT", Gear::Severity::Warning, 9001, "text file $k%08X (%s): %s", key,
                       library_.nameOf(key).c_str(), e.what());
    }

    return files_.emplace(key, std::move(f)).first->second.get();
}

const Line* DialogSdk::line(u32 key) {
    if (auto it = lines_.find(key); it != lines_.end()) return it->second.get();
    std::unique_ptr<Line> l;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");
        l = std::make_unique<Line>(parseLine(LyN::Resource::Resource(std::move(*bytes))));
    } catch (const std::exception& e) {
        Gear::logCoded("TXT", Gear::Severity::Warning, 9002, "line $k%08X (%s): %s", key, library_.nameOf(key).c_str(),
                       e.what());
    }

    return lines_.emplace(key, std::move(l)).first->second.get();
}

const TextFile::Entry* DialogSdk::entry(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // 0x6E2680: the modifier's file of that rank; 0x6E2950: its entry with that rank field (0x709750);
    // `sub` (unsigned) below its variants' count (+0x30): that variant (+0x1C), else the entry itself.
    // [I] A variant is the entry of its id in the same file (the exe holds it as an entry already)
    const Modifier* m = LyN::Objects::modifierOf<Modifier>(txt, kComponent);
    if (!m || txtRank < 0 || size_t(txtRank) >= m->files().size()) return nullptr;
    const TextFile* f = file(m->files()[size_t(txtRank)]);
    const TextFile::Entry* e = f ? f->byRank(u32(txdRank)) : nullptr;
    if (e && u32(sub) < e->variants.size()) return f->byId(e->variants[u32(sub)]);

    return e;
}

i32 DialogSdk::languageMap(i32 language, bool audio) {
    switch (language) {
        case 0:
        case 2:
        case 3:
        case 4:
        case 5:
        case 0x1A:
            return language;
        case 6:
        case 7:
        case 0xB:
            return audio ? 0 : language;
        default:
            return 0;
    }
}

const char* DialogSdk::lineGet(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // then 0x6E2430: the line's string
    const TextFile::Entry* e = entry(txt, txtRank, txdRank, sub);
    const Line* l = e ? line(e->lineKey) : nullptr;
    const size_t language = size_t(textLanguageGet());

    return l && language < l->languages.size() ? l->languages[language].text.c_str() : nullptr;
}

u32 DialogSdk::entryUser0Get(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // then 0x6E27E0: the entry found by its id (0x709E40) and its +0x3C. [I] The entry found by
    // rank is the one its id names (the ids are unique in each file)
    const TextFile::Entry* e = entry(txt, txtRank, txdRank, sub);
    return e ? e->user0 : 0xFFFFFFFFu;
}

const TextFile::Entry* DialogSdk::resolve(TeXTs::TextCursor& c) {
    // 0x6E2950: none without entries; else the entry with the rank field (0x709750), its sub-entry
    // when `sub` (unsigned) is below its variants' count, the cursor's id the found one's (+0x24).
    // [I] As entry(): a variant is the entry of its id in the same file
    const auto* f = static_cast<const TextFile*>(c.file);
    if (!f || c.count == 0) {
        c.entry = 0xFFFFFFFFu;
        return nullptr;
    }

    const TextFile::Entry* e = f->byRank(u32(c.txdRank));
    if (!e) return nullptr;
    if (u32(c.sub) < e->variants.size()) e = f->byId(e->variants[u32(c.sub)]);
    c.entry = e ? e->id : 0xFFFFFFFFu;

    return e;
}

bool DialogSdk::fileGet(MDF* txt, i32 rank, TeXTs::TextCursor* cursor) {
    // 0x6E2680: the file (0x70BFF0), its count (+0x1C), rank 0, no sub-entry, then 0x6E2950
    const Modifier* m = LyN::Objects::modifierOf<Modifier>(txt, kComponent);
    const TextFile* f = m && rank >= 0 && size_t(rank) < m->files().size() ? file(m->files()[size_t(rank)]) : nullptr;
    *cursor = TeXTs::TextCursor{};
    cursor->count = f ? u32(f->entries.size()) : 0;
    cursor->txdRank = 0;
    cursor->sub = -1;
    cursor->file = f;
    cursor->txt = txt;

    return f && resolve(*cursor);
}

u32 DialogSdk::fileCountGet(MDF* txt) {
    // 0x6E28C0: the modifier's +0x30
    const Modifier* m = LyN::Objects::modifierOf<Modifier>(txt, kComponent);
    return m ? u32(m->files().size()) : 0;
}

bool DialogSdk::entrySelect(TeXTs::TextCursor* cursor, i32 txdRank, i32 sub) {
    // 0x6E2920 (0x6E28F0 passes −1)
    cursor->txdRank = txdRank;
    cursor->sub = sub;
    return resolve(*cursor) != nullptr;
}

u32 DialogSdk::entryLinesGet(const TeXTs::TextCursor* cursor, u32* lines) {
    // 0x709550: the entry of the cursor's id (0x709E40, [I] in the cursor's file); without its
    // attribute 0x1000, its four text entries, counted up to the first empty one. [I] With it (a pick
    // among its variants by their period, 0x70AD30, 0x709C70; 33 entries in the data, none in the
    // opening's dialogues), none
    for (u32 i = 0; i < 4; i++) lines[i] = 0;
    const auto* f = static_cast<const TextFile*>(cursor->file);
    const TextFile::Entry* e = f ? f->byId(cursor->entry) : nullptr;
    if (!e || (e->attribute & 0x1000)) return 0;
    u32 n = 0;
    for (u32 i = 0; i < 4; i++) lines[i] = e->lines[i];
    while (n < 4 && e->lines[n]) n++;

    return n;
}

const char* DialogSdk::lineTextGet(u32 key) {
    // 0x6E2430: the line (0x6E2860: the resource manager's, DAT_00DB9258 vt+0x28) and its text
    // language's string (+0x28 + language × 0x14, its +0x10)
    const Line* l = key ? line(key) : nullptr;
    if (!l) return "NotLoaded";
    const size_t i = size_t(textLanguageGet());

    return i < l->languages.size() ? l->languages[i].text.c_str() : nullptr;
}

const char* DialogSdk::lineOutputGet(u32 key) {
    // 0x6E2350 -> 0x6A19B0: with attributes (+0x1B), the first's value when its name is "LYN_Output"
    const Line* l = key ? line(key) : nullptr;
    if (!l || l->attributes.empty() || l->attributes.front().name != "LYN_Output") return nullptr;
    return l->attributes.front().value.c_str();
}

const SLibSound* DialogSdk::lineVoiceGet(u32 key) {
    // 0x6E2380: the audio language's voice, none for 0 or −1
    const Line* l = key ? line(key) : nullptr;
    const size_t i = size_t(audioLanguageGet());
    if (!l || i >= l->languages.size()) return nullptr;
    const u32 voice = l->languages[i].voice;
    if (voice == 0 || voice == 0xFFFFFFFFu) return nullptr;

    // (every line's voice in the data is a .set, SLib type 3)
    auto it = voices_.try_emplace(voice, LyN::Sound::Bank::Item{voice, u32(LyN::Sound::SlibType::Set)}).first;
    return reinterpret_cast<const SLibSound*>(&it->second);
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 txtKey, u32 objectKey) {
    auto bytes = library.read(txtKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", txtKey));
    const LyN::Resource::Resource r(std::move(*bytes));
    r.expectTag("TXT");
    std::vector<LyN::Resource::Ref> refs;
    for (const LyN::Resource::Ref& ref : r.refs())
        if (ref.flags == 0x10000001u) refs.push_back(ref);
    std::stable_sort(refs.begin(), refs.end(),
                     [](const LyN::Resource::Ref& a, const LyN::Resource::Ref& b) { return a.role < b.role; });
    std::vector<u32> files;
    for (const LyN::Resource::Ref& ref : refs) files.push_back(ref.key);

    return std::make_unique<Modifier>(std::move(files), txtKey, objectKey);
}

const TextFile::Entry* TextFile::byRank(u32 rank) const {
    // 0x709750 walks the file's rank list (+0x18), which the load's last step (0x708EB0 ->
    // 0x70B150) fills with the entries whose attribute lacks 0x2000: a variant group's items carry
    // 0x2000 (and the group's rank plus one), so a rank finds the group, not an item of the one
    // before it
    for (const Entry& e : entries)
        if (!(e.attribute & 0x2000) && e.rank == rank) return &e;

    return nullptr;
}

const TextFile::Entry* TextFile::byId(u32 id) const {
    for (const Entry& e : entries)
        if (e.id == id) return &e;
    return nullptr;
}

TextFile parseTextFile(const LyN::Resource::Resource& resource) {
    resource.expectTag("TXD_");
    const auto data = resource.data();
    TextFile f;
    if (data.empty()) return f;  // 0x709F50: no data, no entries
    const u32 version = resource.version();
    if (version < 10) throw Gear::LoadError(Gear::format(".txd: version %u", version));
    LyN::Resource::Reader r(data);  // (a short file: core::LoadError)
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
        for (u32& l : e.lines) l = r.readU32();  // mat_TextEntries[0..3].h_Key
        e.lineKey = e.lines[0];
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

Line parseLine(const LyN::Resource::Resource& resource) {
    resource.expectTag("OLI_");
    const auto data = resource.data();
    const u8* d = data.data();
    Line out;
    size_t p = 13;

    auto string = [&](std::string& to) {
        if (p + 4 > data.size()) return false;
        const u32 n = Gear::readU32(d + p);
        if (p + 4 + n > data.size()) return false;
        to = utf8(d + p + 4, n);
        p += 4 + n;

        return true;
    };

    std::string label;
    if (!string(label) || p + 2 > data.size()) throw Gear::LoadError(".oli: too short");
    const u32 attributes = d[p + 1];
    p += 2;
    for (u32 a = 0; a < attributes; a++) {
        Line::Attribute at;
        if (!string(at.name) || !string(at.value)) throw Gear::LoadError(".oli: short attribute");
        out.attributes.push_back(std::move(at));
    }
    while (p + 4 <= data.size()) {
        const u32 n = Gear::readU32(d + p);
        if (n == 0 || p + 4 + n + 12 > data.size()) break;
        Line::Language l;
        l.text = utf8(d + p + 4, n);
        l.voice = Gear::readU32(d + p + 4 + n);
        out.languages.push_back(std::move(l));
        p += 4 + n + 12;
    }

    if (out.languages.empty()) throw Gear::LoadError(".oli: no string");
    return out;
}

}  // namespace LyN::Texts
