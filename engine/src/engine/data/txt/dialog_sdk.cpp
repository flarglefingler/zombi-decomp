#include "txt/dialog_sdk.h"

#include "core/log.h"
#include "txt/modifier.h"

namespace txt {

const TextFile* DialogSdk::file(u32 key) {
    if (auto it = files_.find(key); it != files_.end()) return it->second.get();
    std::unique_ptr<TextFile> f;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw core::LoadError("not in the archives");
        f = std::make_unique<TextFile>(parseTextFile(res::Resource(std::move(*bytes))));
    } catch (const std::exception& e) {
        LOG_WARN("text file %08X (%s): %s", key, library_.nameOf(key).c_str(), e.what());
    }
    return files_.emplace(key, std::move(f)).first->second.get();
}

const std::string* DialogSdk::line(u32 key) {
    if (auto it = lines_.find(key); it != lines_.end()) return it->second.get();
    std::unique_ptr<std::string> l;
    try {
        auto bytes = library_.read(key);
        if (!bytes) throw core::LoadError("not in the archives");
        l = std::make_unique<std::string>(parseLine(res::Resource(std::move(*bytes))).front());
    } catch (const std::exception& e) {
        LOG_WARN("line %08X (%s): %s", key, library_.nameOf(key).c_str(), e.what());
    }
    return lines_.emplace(key, std::move(l)).first->second.get();
}

const TextFile::Entry* DialogSdk::entry(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // 0x6E2680: the modifier's file of that rank; 0x6E2950: its entry with that rank field (0x709750);
    // `sub` (unsigned) below its variants' count (+0x30): that variant (+0x1C), else the entry itself.
    // [I] A variant is the entry of its id in the same file (the exe holds it as an entry already)
    const Modifier* m = obj::modifierOf<Modifier>(txt, kComponent);
    if (!m || txtRank < 0 || size_t(txtRank) >= m->files().size()) return nullptr;
    const TextFile* f = file(m->files()[size_t(txtRank)]);
    const TextFile::Entry* e = f ? f->byRank(u32(txdRank)) : nullptr;
    if (e && u32(sub) < e->variants.size()) return f->byId(e->variants[u32(sub)]);
    return e;
}

const char* DialogSdk::zd_LineGet(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // then 0x6E2430: the line's string
    const TextFile::Entry* e = entry(txt, txtRank, txdRank, sub);
    const std::string* s = e ? line(e->lineKey) : nullptr;
    return s ? s->c_str() : nullptr;
}

u32 DialogSdk::zd_EntryUser0Get(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub) {
    // then 0x6E27E0: the entry found by its id (0x709E40) and its +0x3C. [I] The entry found by
    // rank is the one its id names (the ids are unique in each file)
    const TextFile::Entry* e = entry(txt, txtRank, txdRank, sub);
    return e ? e->user0 : 0xFFFFFFFFu;
}

}  // namespace txt
