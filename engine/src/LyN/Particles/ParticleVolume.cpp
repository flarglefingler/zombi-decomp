#include "Particles/ParticleVolume.h"

#include <bit>
#include <memory>

#include "Gear/Logging/Log.h"
#include "Particles/ParticleEmitterDefinition.h"
#include "Particles/ParticleSystemDefinition.h"

namespace LyN::Particles {

namespace {

// 0x538730's constants: 3.402822e+38, the box's start (0x7F7FFFF8) and its negative
const f32 kHuge = std::bit_cast<f32>(0x7F7FFFF8u);

}  // namespace

ParticleBox itemBox(size_t slotCount, const std::vector<VolumeEmitter>& emitters) {
    ParticleBox box;
    if (slotCount == 0) {  // +0x160 == 0: 0xB770C0's unit box
        box.lo = {-1, -1, -1};
        box.hi = {1, 1, 1};
        return box;
    }

    f32 lo[3] = {kHuge, kHuge, kHuge};
    f32 hi[3] = {-kHuge, -kHuge, -kHuge};
    for (const VolumeEmitter& e : emitters) {
        const f32 x0 = e.lo.x, y0 = e.lo.y, z0 = e.lo.z, x1 = e.hi.x, y1 = e.hi.y, z1 = e.hi.z;

        // the eight corners (the exe's array: (x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (x1, y0, z0), then the same
        // four at z1)
        const f32 corners[8][3] = {{x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0},
                                   {x0, y0, z1}, {x0, y1, z1}, {x1, y1, z1}, {x1, y0, z1}};
        f32 elo[3] = {kHuge, kHuge, kHuge};
        f32 ehi[3] = {-kHuge, -kHuge, -kHuge};
        const f32 translation[3] = {e.translation.x, e.translation.y, e.translation.z};

        for (const auto& c : corners) {
            for (int j = 0; j < 3; j++) {
                // x * row0[j] + y * row1[j] + z * row2[j], then the element's translation
                f32 p = c[0] * e.rows[0][j];
                p = p + c[1] * e.rows[1][j];
                p = p + c[2] * e.rows[2][j];
                p = p + translation[j];
                if (p - elo[j] < 0.0f) elo[j] = p;
                if (ehi[j] - p < 0.0f) ehi[j] = p;
            }
        }

        for (int j = 0; j < 3; j++) {
            if (elo[j] - lo[j] < 0.0f) lo[j] = elo[j];
            if (hi[j] - ehi[j] < 0.0f) hi[j] = ehi[j];
        }
    }

    box.lo = {lo[0], lo[1], lo[2]};
    box.hi = {hi[0], hi[1], hi[2]};
    return box;
}

LyN::K3D::ObjectVolume boxVolume(const ParticleBox& box) {
    // 0xB6FBC0: the centre is (min + max) * 0.5 (0xD2509C), the half-size the max less the centre
    LyN::K3D::ObjectVolume v;
    v.kind = LyN::K3D::ObjectVolume::Kind::Box;
    const f32 c[3] = {(box.lo.x + box.hi.x) * 0.5f, (box.lo.y + box.hi.y) * 0.5f, (box.lo.z + box.hi.z) * 0.5f};
    v.center = {c[0], c[1], c[2]};
    v.half = {box.hi.x - c[0], box.hi.y - c[1], box.hi.z - c[2]};

    return v;
}

LyN::K3D::ObjectVolume initialVolume() { return LyN::K3D::volumeObjectAsMade(); }

ParticleVolumeData particleVolumeData(const LyN::BigFile::Library& library, u32 parKey) {
    auto bytes = library.read(parKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", parKey));
    const ParticleSystemDef def = parseParticleSystem(LyN::Resource::Resource(std::move(*bytes)));
    ParticleVolumeData data;
    data.modifierFlags = def.modifierFlags;
    data.slots = def.slotCount;
    std::vector<VolumeEmitter> emitters;

    for (const ParticleElement& el : def.elements) {
        if (!el.pamKey) continue;  // the sub-system's +0x10 is null: no entry in the item's list (0x7598A0)
        auto pamBytes = library.read(el.pamKey);
        if (!pamBytes) continue;
        try {
            const EmitterDef pam = parseEmitter(LyN::Resource::Resource(std::move(*pamBytes)));
            VolumeEmitter e;
            for (int a = 0; a < 3; a++)
                for (int c = 0; c < 3; c++) e.rows[a][c] = el.local.m[a * 4 + c];
            e.translation = {el.local.m[12], el.local.m[13], el.local.m[14]};
            e.lo = {pam.boundsMin[0], pam.boundsMin[1], pam.boundsMin[2]};
            e.hi = {pam.boundsMax[0], pam.boundsMax[1], pam.boundsMax[2]};
            emitters.push_back(e);
        } catch (const std::exception& ex) {
            Gear::logCoded("PAR", Gear::Severity::Warning, 9003, "particle volume $k%08X: emitter $k%08X (%s): %s",
                           parKey, el.pamKey, library.nameOf(el.pamKey).c_str(), ex.what());
        }
    }

    data.emitters = emitters.size();
    data.box = itemBox(def.slotCount, emitters);
    return data;
}

}  // namespace LyN::Particles
