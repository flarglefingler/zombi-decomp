#include "Texts/DialogSDK.h"

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Resources/Set.h"
#include "Texts/TextModifier.h"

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

}  // namespace LyN::Texts
