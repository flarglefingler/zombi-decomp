#include "Particles/ParticleVolume.h"

#include <bit>
#include <memory>

#include "Gear/Logging/Log.h"
#include "Particles/ParticleDefinitions.h"

// The particle system's volume: itemBox makes the item's box from its emitters (0x538730), boxVolume and initialVolume
// make the volume object the box is handed to (0xB6FBC0, 0xB6EF90), particleVolumeData reads a .par and its .pam files
// and runs itemBox on them. Specified in docs/formats/vfx.md, The volume.
// Was: ParticleVolume.h / ParticleVolume.cpp (the files keep their names). Not merged with ParticleModifier:
// ParticleSystem.h includes ParticleVolume.h, and ParticleModifier.h includes ParticleSystem.h.
// Built with -ffp-contract=off (the box is made as the exe's SSE code computes it): no function here is cut.

namespace LyN::Particles {

namespace {

// 0x538730's constants: 3.402822e+38, the box's start (0x7F7FFFF8) and its negative
constexpr u32 kHugeBits = 0x7F7FFFF8u;
const f32 kHuge = std::bit_cast<f32>(kHugeBits);

constexpr int kBoxCornerCount = 8;  // the eight corners of an emitter's .pam box (0x538730)

// The element's matrix (Mat4::m, row-major rows of four): the three axis rows, then the translation row.
constexpr int kMatrixRowStride = 4;
constexpr int kMatrixTranslationX = 12;
constexpr int kMatrixTranslationY = 13;
constexpr int kMatrixTranslationZ = 14;

// Our own coded log line (the 9xxx range is ours: docs/after-finishing, the coded lines): a .pam that can't be read.
constexpr int kLogUnreadablePam = 9003;

}  // namespace

ParticleBox itemBox(size_t slotCount, const std::vector<VolumeEmitter>& emitters) {
    ParticleBox box;
    if (slotCount == 0) {  // +0x160 == 0: 0xB770C0's unit box
        box.lo = {-1, -1, -1};
        box.hi = {1, 1, 1};
        return box;
    }

    f32 boxLo[3] = {kHuge, kHuge, kHuge};
    f32 boxHi[3] = {-kHuge, -kHuge, -kHuge};
    for (const VolumeEmitter& emitter : emitters) {
        const f32 x0 = emitter.lo.x;
        const f32 y0 = emitter.lo.y;
        const f32 z0 = emitter.lo.z;
        const f32 x1 = emitter.hi.x;
        const f32 y1 = emitter.hi.y;
        const f32 z1 = emitter.hi.z;

        // the eight corners (the exe's array: (x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (x1, y0, z0), then the same
        // four at z1)
        const f32 corners[kBoxCornerCount][3] = {{x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0},
                                                 {x0, y0, z1}, {x0, y1, z1}, {x1, y1, z1}, {x1, y0, z1}};
        f32 emitterLo[3] = {kHuge, kHuge, kHuge};
        f32 emitterHi[3] = {-kHuge, -kHuge, -kHuge};
        const f32 translation[3] = {emitter.translation.x, emitter.translation.y, emitter.translation.z};

        for (const auto& corner : corners) {
            for (int j = 0; j < 3; j++) {
                // x * row0[j] + y * row1[j] + z * row2[j], then the element's translation
                f32 point = corner[0] * emitter.rows[0][j];
                point = point + corner[1] * emitter.rows[1][j];
                point = point + corner[2] * emitter.rows[2][j];
                point = point + translation[j];
                if (point - emitterLo[j] < 0.0f) emitterLo[j] = point;
                if (emitterHi[j] - point < 0.0f) emitterHi[j] = point;
            }
        }

        for (int j = 0; j < 3; j++) {
            if (emitterLo[j] - boxLo[j] < 0.0f) boxLo[j] = emitterLo[j];
            if (boxHi[j] - emitterHi[j] < 0.0f) boxHi[j] = emitterHi[j];
        }
    }

    box.lo = {boxLo[0], boxLo[1], boxLo[2]};
    box.hi = {boxHi[0], boxHi[1], boxHi[2]};
    return box;
}

LyN::K3D::ObjectVolume boxVolume(const ParticleBox& box) {
    // 0xB6FBC0: the centre is (min + max) * 0.5 (0xD2509C), the half-size the max less the centre
    LyN::K3D::ObjectVolume volume;
    volume.kind = LyN::K3D::ObjectVolume::Kind::Box;
    const f32 centre[3] = {(box.lo.x + box.hi.x) * 0.5f, (box.lo.y + box.hi.y) * 0.5f, (box.lo.z + box.hi.z) * 0.5f};
    volume.center = {centre[0], centre[1], centre[2]};
    volume.half = {box.hi.x - centre[0], box.hi.y - centre[1], box.hi.z - centre[2]};

    return volume;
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

    for (const ParticleElement& element : def.elements) {
        if (!element.pamKey) continue;  // the sub-system's +0x10 is null: no entry in the item's list (0x7598A0)
        auto pamBytes = library.read(element.pamKey);
        if (!pamBytes) continue;
        try {
            const EmitterDef pam = parseEmitter(LyN::Resource::Resource(std::move(*pamBytes)));
            VolumeEmitter volumeEmitter;
            for (int a = 0; a < 3; a++) {
                for (int c = 0; c < 3; c++) volumeEmitter.rows[a][c] = element.local.m[a * kMatrixRowStride + c];
            }

            volumeEmitter.translation = {element.local.m[kMatrixTranslationX], element.local.m[kMatrixTranslationY],
                                         element.local.m[kMatrixTranslationZ]};
            volumeEmitter.lo = {pam.boundsMin[0], pam.boundsMin[1], pam.boundsMin[2]};
            volumeEmitter.hi = {pam.boundsMax[0], pam.boundsMax[1], pam.boundsMax[2]};
            emitters.push_back(volumeEmitter);
        } catch (const std::exception& exception) {
            Gear::logCoded("PAR", Gear::Severity::Warning, kLogUnreadablePam,
                           "particle volume $k%08X: emitter $k%08X (%s): %s", parKey, element.pamKey,
                           library.nameOf(element.pamKey).c_str(), exception.what());
        }
    }

    data.emitters = emitters.size();
    data.box = itemBox(def.slotCount, emitters);
    return data;
}

}  // namespace LyN::Particles
