#include "FIRe/manager_file.h"

#include "Resource/ResourceContainer.h"

namespace LyN::FIRe {

ManagerFile parseManager(const LyN::Resource::Resource& resource) {
    resource.expectTag("FIR");
    const auto data = resource.data();
    LyN::Resource::Reader r(data);
    if (r.readU32() != 0xC0DEC0DE) throw Gear::LoadError(".fir: no modifier header");
    r.skip(14);
    r.readU8();  // 1
    const u32 movieCount = r.readU32();
    r.readU32();  // 0
    const u32 playerCount = r.readU32();
    ManagerFile m;
    for (u32 i = 0; i < movieCount; i++) {
        ManagerFile::MovieEntry e;
        const size_t at = r.pos();
        e.key = resource.keyAt(at, r.readU32());
        e.flags = r.readU32();
        if (e.flags & 0x20) e.value = r.readU32();
        m.movies.push_back(e);
    }

    for (u32 i = 0; i < playerCount; i++) {
        ManagerFile::PlayerEntry p;
        p.name = r.readString();
        p.a = r.readU32();
        p.b = r.readU32();
        const size_t at = r.pos();
        p.movieKey = resource.keyAt(at, r.readU32());
        p.screen = r.readU16();
        m.players.push_back(std::move(p));
    }

    if (r.readU32() != 0 || r.remaining() != 0) throw Gear::LoadError(".fir: doesn't end where expected");
    return m;
}

}  // namespace LyN::FIRe
