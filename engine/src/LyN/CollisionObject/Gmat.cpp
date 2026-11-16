#include "CollisionObject/Gmat.h"

namespace LyN::CollisionObject {

const GameMaterial& defaultMaterial() {
    static const GameMaterial m;  // DAT_00D33B78: ffffffff, then zeros, slide 1.0 at +0x24, bounce 0
    return m;
}

GameMaterialList parseGameMaterialList(const LyN::Resource::Resource& resource) {
    if (resource.tag() != "GML_" && resource.tag() != "GMS_") {
        throw Gear::LoadError(Gear::format("expected a game material list, got %s", resource.tag().c_str()));
    }

    const u32 v = resource.version();
    LyN::Resource::Reader r(resource.data());
    GameMaterialList list;

    list.materials.resize(r.readU32());  // m_gameMaterialsCount
    if (v < 2) r.skip(4);
    for (GameMaterial& m : list.materials) {
        m.id = r.readU32();
        m.slide = r.readF32();
        m.bounce = r.readF32();
        if (v < 2) r.skip(8);
        m.soundId = r.readU32();
        m.param1 = r.readU32();
        m.param2 = r.readU32();
        m.crossable = r.readU32();
        if (v < 2) {
            r.skip(8);
            m.friction = r.readF32();
            m.restitution = r.readF32();
            r.skip(4 + 4 + 12);
            m.queriesFlags = r.readU32();
            r.skip(8);
        } else {
            m.friction = r.readF32();
            m.restitution = r.readF32();
            m.queriesFlags = r.readU32();
        }

        m.name = r.readFixedString(0x40);
        r.skip(4 + 4);  // m_editorFlags, m_color
        if (v == 0) {
            m.slide = 1.0f;
            m.bounce = 0;
        }
    }

    return list;
}

const GameMaterial& findMaterial(const GameMaterialList* list, u32 id) {
    if (!list || list->materials.empty() || id == 0xFFFFFFFF) return defaultMaterial();
    const std::vector<GameMaterial>& m = list->materials;
    ptrdiff_t lo = 0, hi = ptrdiff_t(m.size()) - 1;  // entry indices (the exe walks pointers)
    size_t n = m.size();

    for (int guard = 0; guard < 64; guard++) {
        for (;;) {
            if (hi < lo) return defaultMaterial();
            size_t half = n >> 1;
            if (half == 0) break;
            const ptrdiff_t mid = lo + ptrdiff_t((n & 1) ? half : half - 1);
            if (m[size_t(mid)].id == id) return m[size_t(mid)];
            if (id < m[size_t(mid)].id) {
                hi = mid - 1;
                if (!(n & 1)) half--;
                n = half;
            } else {
                lo = mid + 1;
                n = half;
            }
        }

        if (n != 0) break;
    }

    if (lo < 0 || lo >= ptrdiff_t(m.size())) return defaultMaterial();
    return m[size_t(lo)].id == id ? m[size_t(lo)] : defaultMaterial();
}

}  // namespace LyN::CollisionObject
