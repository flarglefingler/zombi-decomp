// The engine's text side: the DialogSDK that serves the gamecode its strings, the TXT modifier and the readers of the
// dialog text files.
// In the order of the file: the constants and the UTF-16 helper, DialogSdk (the engine's TeXTs::DialogSDK), then
// Modifier::load (the TXT modifier, which lists an object's text files), TextFile and parseTextFile (a .txd) and
// parseLine (an .oli). (The order is the old sources'; the compiled code keeps it, the header's order differs.)
// Was: DialogSDK.cpp (DialogSdk), TextModifier.cpp (Modifier), DialogTexts.cpp (TextFile, Line and their readers).
// Specified in docs/formats/fire.md 7.4 and docs/deviations.md T36.
#include "Texts/DialogSDK.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Resources/Set.h"
#include "Resource/ResourceContainer.h"
#include "Gear/Types.h"

namespace LyN::Texts {
namespace {

// The .txd: its version and the sizes parseTextFile skips (0x709F50 -> 0x70A190)
constexpr u32 kTextFileVersion = 10;               // the version the loader reads (none below ships)
constexpr size_t kRefIdBytes = 4;                  // one u32 id of the enabled, disabled and linked lists
constexpr size_t kOasisLabelBytes = 0x40;          // the stream's skip of 0x40 bytes (the OASIS label)
constexpr size_t kOasisIdsBytes = 8;               // mu_OasisLineId, mu_OasisDialogId (0x54B530: skipped)
constexpr size_t kChunkIdBytes = 8;                // _chunkHeader.m_id (a u64)
constexpr u32 kChunkChildCountFlag = 0x80000000u;  // bit 31 of a chunk's size: a u32 child count follows
constexpr u32 kChunkSizeMask = 0x7FFFFFFFu;        // the chunk's byte size, without that bit

// An entry's attribute bits (+0x28 mu_Attribute)
constexpr u32 kEntryAttributePeriodPick = 0x1000;   // [I] a pick among the variants by their period (0x70AD30)
constexpr u32 kEntryAttributeVariantItem = 0x2000;  // an item of a variant group: not in the rank list (0x70B150)

// The .oli's layout [I] (read off the data: 2,837 shipped files, tools in docs/formats/fire.md 7.4)
constexpr size_t kLineHeaderBytes = 13;    // before the label (version 2: a flag byte, the id, a category, a key)
constexpr size_t kLineHeaderBytesV1 = 9;   // version 1 (the four lines of Tuto.txd): the same without the category
constexpr size_t kAfterLabelBytes = 2;     // a byte (0 in every file), then the attribute count
constexpr u32 kLengthPrefixBytes = 4;      // each string's u32 byte length
constexpr u32 kLanguageTrailerBytes = 12;  // the voice's key (u32) and 8 bytes, after each language's string
constexpr size_t kLineLanguageCount = 32;  // the strings of a line: every one of the 2,837 shipped files holds 32

// UTF-16 and UTF-8 (the .oli's strings): surrogate pairs and the encoded lengths' limits
constexpr u32 kHighSurrogateBegin = 0xD800;  // a high surrogate: 0xD800..0xDBFF
constexpr u32 kLowSurrogateBegin = 0xDC00;   // the low surrogates follow: 0xDC00..0xDFFF
constexpr u32 kSupplementaryBase = 0x10000;  // the first code point that needs a surrogate pair (4 UTF-8 bytes)
constexpr u32 kOneByteEnd = 0x80;            // below it: one UTF-8 byte
constexpr u32 kTwoByteEnd = 0x800;           // below it: two UTF-8 bytes
constexpr u32 kLead2 = 0xC0;                 // the lead byte of two
constexpr u32 kLead3 = 0xE0;                 // of three
constexpr u32 kLead4 = 0xF0;                 // of four bytes
constexpr u32 kContinuation = 0x80;          // a continuation byte's marker
constexpr u32 kPayloadMask = 0x3F;           // and its six payload bits

// "None" for an id the engine hands back as -1
constexpr u32 kNoEntryId = 0xFFFFFFFFu;     // a cursor without an entry (0x6E2950)
constexpr u32 kNoEntryUser0 = 0xFFFFFFFFu;  // the user field of a missing entry (0x6E27E0)
constexpr u32 kNoVoice = 0xFFFFFFFFu;       // a line without a voice (0x6E2380: 0 or -1)

// The language ids of LyN's table (0x6A1A60). [I] Which language each is isn't traced (0 is English in the shipped
// data); the names say what the table does with it.
constexpr i32 kLanguageEnglish = 0;
constexpr i32 kLanguage2 = 2;
constexpr i32 kLanguage3 = 3;
constexpr i32 kLanguage4 = 4;
constexpr i32 kLanguage5 = 5;
constexpr i32 kLanguage1A = 0x1A;
constexpr i32 kLanguage6 = 6;     // text only: the voices get 0
constexpr i32 kLanguage7 = 7;     // text only
constexpr i32 kLanguage0B = 0xB;  // text only

// The text modifier's references: a text file is a reference with this flag (the loader isn't traced) [I]
constexpr u32 kTextFileReferenceFlags = 0x10000001u;

// UTF-16LE (with surrogate pairs) to UTF-8, up to the first null
std::string utf8(const u8* utf16, size_t byteCount) {
    std::string out;
    for (size_t i = 0; i + 1 < byteCount; i += 2) {
        u32 c = u32(utf16[i]) | u32(utf16[i + 1]) << 8;
        if (c == 0) break;
        if (c >= kHighSurrogateBegin && c < kLowSurrogateBegin && i + 3 < byteCount) {
            const u32 lo = u32(utf16[i + 2]) | u32(utf16[i + 3]) << 8;
            c = kSupplementaryBase + ((c - kHighSurrogateBegin) << 10) + (lo - kLowSurrogateBegin);
            i += 2;
        }

        if (c < kOneByteEnd) {
            out += char(c);
        } else if (c < kTwoByteEnd) {
            out += char(kLead2 | (c >> 6));
            out += char(kContinuation | (c & kPayloadMask));
        } else if (c < kSupplementaryBase) {
            out += char(kLead3 | (c >> 12));
            out += char(kContinuation | ((c >> 6) & kPayloadMask));
            out += char(kContinuation | (c & kPayloadMask));
        } else {
            out += char(kLead4 | (c >> 18));
            out += char(kContinuation | ((c >> 12) & kPayloadMask));
            out += char(kContinuation | ((c >> 6) & kPayloadMask));
            out += char(kContinuation | (c & kPayloadMask));
        }
    }

    return out;
}

}  // namespace

// ---- DialogSdk ----

const TextFile* DialogSdk::file(u32 key) {
    if (auto it = files_.find(key); it != files_.end()) return it->second.get();
    std::unique_ptr<TextFile> loaded;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");
        loaded = std::make_unique<TextFile>(parseTextFile(LyN::Resource::Resource(std::move(*bytes))));
    } catch (const std::exception& error) {
        Gear::logCoded("TXT", Gear::Severity::Warning, 9001, "text file $k%08X (%s): %s", key,
                       library_.nameOf(key).c_str(), error.what());
    }

    return files_.emplace(key, std::move(loaded)).first->second.get();
}

const Line* DialogSdk::line(u32 key) {
    if (auto it = lines_.find(key); it != lines_.end()) return it->second.get();
    std::unique_ptr<Line> loaded;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");
        loaded = std::make_unique<Line>(parseLine(LyN::Resource::Resource(std::move(*bytes))));
    } catch (const std::exception& error) {
        Gear::logCoded("TXT", Gear::Severity::Warning, 9002, "line $k%08X (%s): %s", key, library_.nameOf(key).c_str(),
                       error.what());
    }

    return lines_.emplace(key, std::move(loaded)).first->second.get();
}

const TextFile::Entry* DialogSdk::entry(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // 0x6E2680: the modifier's file of that rank; 0x6E2950: its entry with that rank field (0x709750);
    // `sub` (unsigned) below its variants' count (+0x30): that variant (+0x1C), else the entry itself.
    // [I] A variant is the entry of its id in the same file (the exe holds it as an entry already)
    const Modifier* modifier = LyN::Objects::modifierOf<Modifier>(txt, kComponent);
    if (!modifier || txtRank < 0 || size_t(txtRank) >= modifier->files().size()) return nullptr;
    const TextFile* textFile = file(modifier->files()[size_t(txtRank)]);
    const TextFile::Entry* textEntry = textFile ? textFile->byRank(u32(txdRank)) : nullptr;
    if (textEntry && u32(sub) < textEntry->variants.size()) return textFile->byId(textEntry->variants[u32(sub)]);

    return textEntry;
}

i32 DialogSdk::languageMap(i32 language, bool audio) {
    switch (language) {
        case kLanguageEnglish:
        case kLanguage2:
        case kLanguage3:
        case kLanguage4:
        case kLanguage5:
        case kLanguage1A:
            return language;
        case kLanguage6:
        case kLanguage7:
        case kLanguage0B:
            return audio ? 0 : language;
        default:
            return 0;
    }
}

const char* DialogSdk::lineGet(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // then 0x6E2430: the line's string
    const TextFile::Entry* textEntry = entry(txt, txtRank, txdRank, sub);
    const Line* textLine = textEntry ? line(textEntry->lineKey) : nullptr;
    const size_t language = size_t(textLanguageGet());

    return textLine && language < textLine->languages.size() ? textLine->languages[language].text.c_str() : nullptr;
}

u32 DialogSdk::entryUser0Get(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // then 0x6E27E0: the entry found by its id (0x709E40) and its +0x3C. [I] The entry found by
    // rank is the one its id names (the ids are unique in each file)
    const TextFile::Entry* textEntry = entry(txt, txtRank, txdRank, sub);
    return textEntry ? textEntry->user0 : kNoEntryUser0;
}

const TextFile::Entry* DialogSdk::resolve(TeXTs::TextCursor& cursor) {
    // 0x6E2950: none without entries; else the entry with the rank field (0x709750), its sub-entry
    // when `sub` (unsigned) is below its variants' count, the cursor's id the found one's (+0x24).
    // [I] As entry(): a variant is the entry of its id in the same file
    const auto* textFile = static_cast<const TextFile*>(cursor.file);
    if (!textFile || cursor.count == 0) {
        cursor.entry = kNoEntryId;
        return nullptr;
    }

    const TextFile::Entry* textEntry = textFile->byRank(u32(cursor.txdRank));
    if (!textEntry) return nullptr;
    if (u32(cursor.sub) < textEntry->variants.size()) textEntry = textFile->byId(textEntry->variants[u32(cursor.sub)]);
    cursor.entry = textEntry ? textEntry->id : kNoEntryId;

    return textEntry;
}

bool DialogSdk::fileGet(MDF* txt, i32 rank, TeXTs::TextCursor* cursor) {
    // 0x6E2680: the file (0x70BFF0), its count (+0x1C), rank 0, no sub-entry, then 0x6E2950
    const Modifier* modifier = LyN::Objects::modifierOf<Modifier>(txt, kComponent);
    const TextFile* textFile = modifier && rank >= 0 && size_t(rank) < modifier->files().size()
                                   ? file(modifier->files()[size_t(rank)])
                                   : nullptr;

    *cursor = TeXTs::TextCursor{};
    cursor->count = textFile ? u32(textFile->entries.size()) : 0;
    cursor->txdRank = 0;
    cursor->sub = -1;
    cursor->file = textFile;
    cursor->txt = txt;

    return textFile && resolve(*cursor);
}

u32 DialogSdk::fileCountGet(MDF* txt) {
    // 0x6E28C0: the modifier's +0x30
    const Modifier* modifier = LyN::Objects::modifierOf<Modifier>(txt, kComponent);
    return modifier ? u32(modifier->files().size()) : 0;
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
    for (u32 i = 0; i < TextFile::Entry::kLineCount; i++) lines[i] = 0;
    const auto* textFile = static_cast<const TextFile*>(cursor->file);
    const TextFile::Entry* textEntry = textFile ? textFile->byId(cursor->entry) : nullptr;
    if (!textEntry || (textEntry->attribute & kEntryAttributePeriodPick)) return 0;
    u32 count = 0;
    for (u32 i = 0; i < TextFile::Entry::kLineCount; i++) lines[i] = textEntry->lines[i];
    while (count < TextFile::Entry::kLineCount && textEntry->lines[count]) count++;

    return count;
}

const char* DialogSdk::lineTextGet(u32 key) {
    // 0x6E2430: the line (0x6E2860: the resource manager's, DAT_00DB9258 vt+0x28) and its text
    // language's string (+0x28 + language × 0x14, its +0x10)
    const Line* textLine = key ? line(key) : nullptr;
    if (!textLine) return "NotLoaded";
    const size_t language = size_t(textLanguageGet());

    return language < textLine->languages.size() ? textLine->languages[language].text.c_str() : nullptr;
}

const char* DialogSdk::lineOutputGet(u32 key) {
    // 0x6E2350 -> 0x6A19B0: with attributes (+0x1B), the first's value when its name is "LYN_Output"
    const Line* textLine = key ? line(key) : nullptr;
    if (!textLine || textLine->attributes.empty() || textLine->attributes.front().name != "LYN_Output") return nullptr;
    return textLine->attributes.front().value.c_str();
}

const SLibSound* DialogSdk::lineVoiceGet(u32 key) {
    // 0x6E2380: the audio language's voice, none for 0 or −1
    const Line* textLine = key ? line(key) : nullptr;
    const size_t language = size_t(audioLanguageGet());
    if (!textLine || language >= textLine->languages.size()) return nullptr;
    const u32 voice = textLine->languages[language].voice;
    if (voice == 0 || voice == kNoVoice) return nullptr;

    // (every line's voice in the data is a .set, SLib type 3)
    auto it = voices_.try_emplace(voice, LyN::Sound::Bank::Item{voice, u32(LyN::Sound::SlibType::Set)}).first;
    return reinterpret_cast<const SLibSound*>(&it->second);
}

// ---- Modifier ----

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 txtKey, u32 objectKey) {
    auto bytes = library.read(txtKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", txtKey));
    const LyN::Resource::Resource resource(std::move(*bytes));
    resource.expectTag("TXT");
    std::vector<LyN::Resource::Ref> refs;
    for (const LyN::Resource::Ref& ref : resource.refs())
        if (ref.flags == kTextFileReferenceFlags) refs.push_back(ref);
    std::stable_sort(refs.begin(), refs.end(),
                     [](const LyN::Resource::Ref& a, const LyN::Resource::Ref& b) { return a.role < b.role; });
    std::vector<u32> files;
    for (const LyN::Resource::Ref& ref : refs) files.push_back(ref.key);

    return std::make_unique<Modifier>(std::move(files), txtKey, objectKey);
}

// ---- TextFile and its reader ----

const TextFile::Entry* TextFile::byRank(u32 rank) const {
    // 0x709750 walks the file's rank list (+0x18), which the load's last step (0x708EB0 ->
    // 0x70B150) fills with the entries whose attribute lacks 0x2000: a variant group's items carry
    // 0x2000 (and the group's rank plus one), so a rank finds the group, not an item of the one
    // before it
    for (const Entry& entry : entries)
        if (!(entry.attribute & kEntryAttributeVariantItem) && entry.rank == rank) return &entry;

    return nullptr;
}

const TextFile::Entry* TextFile::byId(u32 id) const {
    for (const Entry& entry : entries)
        if (entry.id == id) return &entry;
    return nullptr;
}

TextFile parseTextFile(const LyN::Resource::Resource& resource) {
    resource.expectTag("TXD_");
    const auto data = resource.data();
    TextFile file;
    if (data.empty()) return file;  // 0x709F50: no data, no entries

    const u32 version = resource.version();
    if (version < kTextFileVersion) throw Gear::LoadError(Gear::format(".txd: version %u", version));
    LyN::Resource::Reader reader(data);  // (a short file: core::LoadError)
    const u32 count = reader.readU32();  // itemCount

    for (u32 i = 0; i < count; i++) {
        // 0x70A190
        TextFile::Entry entry;
        entry.id = reader.readU32();         // mu_Id
        entry.rank = reader.readU32();       // mu_Rank
        entry.attribute = reader.readU32();  // mu_Attribute
        reader.readU8();                     // mu_Category
        const u32 enabled = reader.readU8();
        const u32 disabled = reader.readU8();
        const u32 linked = reader.readU8();
        const u32 variants = reader.readU8();

        reader.readF32();                                             // mf_Period
        for (u32& lineKey : entry.lines) lineKey = reader.readU32();  // mat_TextEntries[0..3].h_Key
        entry.lineKey = entry.lines[0];

        reader.skip(kRefIdBytes * size_t(enabled + disabled + linked));                 // their u_RefIds
        for (u32 v = 0; v < variants; v++) entry.variants.push_back(reader.readU32());  // mat_VariantsItems
        reader.skip(kOasisLabelBytes);
        reader.skip(kOasisIdsBytes);
        entry.user0 = reader.readU16();  // mu16_User0
        entry.user1 = reader.readU16();  // mu16_User1

        // the reflection chunk (0x705AD0 -> 0x6201A0): the DLL registers rabbids::TXDLine, so
        // every entry has one
        reader.skip(kChunkIdBytes);  // _chunkHeader.m_id
        const u32 size = reader.readU32();
        if (size & kChunkChildCountFlag) reader.readU32();  // m_nbChild
        reader.skip(size & kChunkSizeMask);
        file.entries.push_back(entry);
    }

    file.trailingBytes = reader.remaining();
    return file;
}

// ---- Line (.oli) and its reader ----

Line parseLine(const LyN::Resource::Resource& resource) {
    resource.expectTag("OLI_");

    // The whole stream: the header's data size is short for 240 files, whose languages 26 to 31 follow it
    const auto data = resource.stream();
    const u8* bytes = data.data();
    Line out;
    size_t position = resource.version() == 1 ? kLineHeaderBytesV1 : kLineHeaderBytes;

    // a string: its u32 byte length, then that many bytes of UTF-16
    auto readString = [&](std::string& to) {
        if (position + kLengthPrefixBytes > data.size()) return false;
        const u32 byteLength = Gear::readU32(bytes + position);
        if (position + kLengthPrefixBytes + byteLength > data.size()) return false;
        to = utf8(bytes + position + kLengthPrefixBytes, byteLength);
        position += kLengthPrefixBytes + byteLength;

        return true;
    };

    std::string label;
    if (!readString(label) || position + kAfterLabelBytes > data.size()) throw Gear::LoadError(".oli: too short");
    const u32 attributes = bytes[position + 1];  // after the zero byte
    position += kAfterLabelBytes;
    for (u32 a = 0; a < attributes; a++) {
        Line::Attribute attribute;
        if (!readString(attribute.name) || !readString(attribute.value)) throw Gear::LoadError(".oli: short attribute");
        out.attributes.push_back(std::move(attribute));
    }

    // (32 languages in every shipped file; what follows them, a reference table or spare bytes, isn't one)
    while (out.languages.size() < kLineLanguageCount && position + kLengthPrefixBytes <= data.size()) {
        const u32 byteLength = Gear::readU32(bytes + position);
        if (byteLength == 0 || position + kLengthPrefixBytes + byteLength + kLanguageTrailerBytes > data.size()) break;
        Line::Language language;
        language.text = utf8(bytes + position + kLengthPrefixBytes, byteLength);
        language.voice = Gear::readU32(bytes + position + kLengthPrefixBytes + byteLength);
        out.languages.push_back(std::move(language));
        position += kLengthPrefixBytes + byteLength + kLanguageTrailerBytes;
    }

    if (out.languages.empty()) throw Gear::LoadError(".oli: no string");
    return out;
}

}  // namespace LyN::Texts
