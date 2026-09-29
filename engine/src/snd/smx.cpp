#include "snd/smx.h"

#include <cstring>

#include "core/bytes.h"

namespace snd {

namespace {

// Name slots are indexed by group id, not by definition index.
void setName(SceneMix& mix, u32 id, std::string name) {
    for (SceneMix::Group& g : mix.groups) {
        if (g.defined && g.id == id) g.name = name;
    }
}

// The group names (tag 10: u_GroupNb, u_Size, then that many fixed-size names). Tags such as
// 3 (aux effect presets) have class-specific payloads the walk doesn't size, so when the walk
// stops early the name table is found by its header instead. Names are only for logs.
void readNames(std::span<const u8> data, size_t from, SceneMix& mix) {
    for (size_t p = from; p + 12 <= data.size(); p += 4) {
        if (core::readU32(&data[p]) != 10) continue;
        const u32 count = core::readU32(&data[p + 4]);
        const u32 size = core::readU32(&data[p + 8]);
        if (count == 0 || count > 256 || size == 0 || size > 0x400 || p + 12 + size_t(count) * size > data.size()) continue;
        for (u32 i = 0; i < count; i++) {
            const char* s = reinterpret_cast<const char*>(&data[p + 12 + size_t(i) * size]);
            setName(mix, i, std::string(s, strnlen(s, size)));
        }
        return;
    }
}

}  // namespace

SceneMix parseSceneMix(const res::Resource& resource) {
    resource.expectTag("SMX_");
    res::Reader r(resource.data());
    SceneMix mix;
    const u16 count = r.readU16();
    mix.version = r.readU16();
    mix.groups.resize(count);
    if (mix.version >= 0x100C) throw core::LoadError(core::format("scene mix version %#x not supported", mix.version));
    auto group = [&](u32 index) -> SceneMix::Group& {
        if (index >= mix.groups.size()) throw core::LoadError(core::format("scene mix group %u out of range", index));
        return mix.groups[index];
    };
    bool walking = true;
    while (walking && r.remaining() >= 4) {
        const u32 tag = r.readU32();
        switch (tag) {
            case 0: {  // old group definition
                SceneMix::Group& g = group(r.readU32());
                g.defined = true;
                g.id = r.readU32();
                g.output = r.readU32();
                g.level = Millibel(r.readU32());
                r.skip(4);  // mi_InsertCount (reset to 0)
                break;
            }
            case 8: {  // group definition (0x5F7000)
                SceneMix::Group& g = group(r.readU32());
                const u32 version = r.readU32();
                g.defined = true;
                g.id = r.readU32();
                g.output = r.readU32();
                g.level = Millibel(r.readU32());
                if (r.readU32() != 0) {  // inserts: class-specific payloads
                    walking = false;
                    break;
                }
                for (int aux = 0; aux < 4; aux++) {
                    if (r.readU32() != 0) walking = false;  // an aux send (0x5F6EA0)
                }
                if (walking && version != 0) r.skip(4);
                break;
            }
            case 4:
            case 5:
                r.skip(4);  // curve key
                if (mix.version > 0x1001) r.skip(4);  // mf_InTime / mf_OutTime
                break;
            case 6: r.skip(4); break;  // mu_Priority
            case 7: r.skip(4); break;  // curve key
            case 9: r.skip(4); break;  // mf_Time
            case 10: {                 // group names
                const u32 n = r.readU32();
                const u32 size = r.readU32();
                for (u32 i = 0; i < n; i++) {
                    const char* s = reinterpret_cast<const char*>(r.take(size));
                    setName(mix, i, std::string(s, strnlen(s, size)));
                }
                break;
            }
            case 11: r.skip(size_t(r.readU32()) * 4); break;
            case 12: r.skip(2); break;
            case 13: r.skip(8); break;  // mf_Near, mf_Far
            case 14: r.skip(size_t(r.readU32()) * 4); break;
            case 15:
            case 16:
            case 18:
            case 20: r.skip(4); break;
            case 17: r.skip(size_t(r.readU32()) * 8); break;  // mix files: key + u32
            case 0xFFFFFFFF: return mix;
            default:  // 1, 3, 19: payloads sized by their class
                walking = false;
                break;
        }
    }
    readNames(resource.data(), r.pos(), mix);
    return mix;
}

const SceneMix::Group* SceneMix::find(u32 id) const {
    for (const Group& g : groups) {
        if (g.defined && g.id == id) return &g;
    }
    return nullptr;
}

Millibel SceneMix::chainLevel(u32 id) const {
    i64 sum = 0;
    for (int depth = 0; depth < 16; depth++) {  // the tree is shallow; guards against cycles
        const Group* g = find(id);
        if (!g) break;
        sum += g->level;
        if (g->output >= 0x80000000u || g->output == g->id) break;
        id = g->output;
    }
    return clampMb(sum);
}

}  // namespace snd
