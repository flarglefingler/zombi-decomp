#include "snd/slib/smx.h"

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

// An aux send (0x5F6EA0): u32 version, u32 flags, i32 level, [version < 2] u32, curve key,
// [version < 2] u32.
void skipAuxSend(res::Reader& r) {
    const u32 version = r.readU32();
    r.skip(8);
    if (version < 2) r.skip(4);
    r.skip(4);
    if (version < 2) r.skip(4);
}

// A group definition (0x5F7000). False when an insert's payload can't be sized.
bool readGroup(res::Reader& r, SceneMix::Group& g) {
    const u32 version = r.readU32();
    g.defined = true;
    g.id = r.readU32();
    g.output = r.readU32();
    g.level = Millibel(r.readU32());
    const u32 inserts = r.readU32();  // mi_InsertCount
    for (u32 i = 0; i < inserts; i++) {
        SceneMix::GroupInsert in;
        in.type = r.readU32();
        auto words = [&](u32 n) {
            for (u32 k = 0; k < n; k++) in.data.push_back(r.readU32());
        };
        switch (in.type) {  // factory 0x5F24D0; an unknown type creates nothing and reads nothing
            case 0:  // 0x5FE6E0
                in.version = r.readU32();
                if (in.version) words(6);
                break;
            case 1:  // 0x5FE650: the value is read either way; version 0 resets it to 5000
                in.version = r.readU32();
                words(1);
                if (!in.version) in.data[0] = 5000;
                break;
            case 2:  // 0x5FE520
                in.version = r.readU32();
                if (in.version) words(4);
                break;
            case 3:  // 0x5FE870: version 0 loads a nested object of its own class
                in.version = r.readU32();
                if (!in.version) return false;
                break;
            default:
                continue;
        }
        g.inserts.push_back(std::move(in));
    }
    for (int aux = 0; aux < 4; aux++) {
        if (r.readU32() != 0) {
            skipAuxSend(r);
            g.auxSends++;
        }
    }
    if (version != 0) g.flags = r.readU32();
    return true;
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
    auto key = [&] {  // curve references go through the reference table (0x5E62B0)
        const size_t at = r.pos();
        return resource.keyAt(at, r.readU32());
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
            case 1:  // an aux send of a group: u, v, then the send
                r.skip(8);
                if (mix.version < 0x1001) r.skip(8);
                else skipAuxSend(r);
                break;
            case 4:
                mix.fadeInCurve = key();
                if (mix.version > 0x1001) mix.inTime = r.readF32();
                break;
            case 5:
                mix.fadeOutCurve = key();
                if (mix.version > 0x1001) mix.outTime = r.readF32();
                break;
            case 6: mix.priority = r.readU32(); break;
            case 7: mix.blendCurve = key(); break;
            case 8:  // group definition
                if (!readGroup(r, group(r.readU32()))) walking = false;
                break;
            case 9: mix.time = r.readF32(); break;
            case 10: {  // group names
                const u32 n = r.readU32();
                const u32 size = r.readU32();
                for (u32 i = 0; i < n; i++) {
                    const char* s = reinterpret_cast<const char*>(r.take(size));
                    setName(mix, i, std::string(s, strnlen(s, size)));
                }
                break;
            }
            case 11: r.skip(size_t(r.readU32()) * 4); break;
            case 12: mix.flags = r.readU16() & 0x3F9C; break;
            case 13:
                mix.nearFar = true;
                mix.near = r.readF32();
                mix.far = r.readF32();
                break;
            case 14:
                mix.excludedFiles = r.readU32();
                r.skip(size_t(mix.excludedFiles) * 4);
                break;
            case 15:
            case 16: r.skip(4); break;  // i32_Trash, b_Trash
            case 17:
                mix.mixFiles = r.readU32();
                r.skip(size_t(mix.mixFiles) * 8);  // key + u32 each
                break;
            case 18: mix.overriding = r.readU32(); break;
            case 20: mix.autoDucking = r.readU32(); break;
            case 0xFFFFFFFF:
                mix.complete = true;
                return mix;
            default:  // 3 (aux effect presets), 19: payloads sized by their class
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
