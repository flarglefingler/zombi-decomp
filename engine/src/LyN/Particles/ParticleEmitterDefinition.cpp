#include "Particles/ParticleEmitterDefinition.h"

#include <algorithm>

namespace LyN::Particles {

f32 BakedCurve::eval(f32 t) const {
    // Inlined everywhere in the update: x = t * scale + offset, at most 1, wrapped when looping.
    f32 x = t * scale + offset;
    if (x > 1.0f) x = 1.0f;
    if (loop >= 0) x -= f32(int(x));
    const f32 k = 7.0f * x;
    const int i = std::clamp(int(k), 0, 7);  // the game doesn't clamp: x stays in 0..1 for the shipped curves

    return (samples[i + 1] - samples[i]) * (k - f32(i)) + samples[i];
}

namespace {

void readVec3(LyN::Resource::Reader& r, f32 out[3]) {
    for (int i = 0; i < 3; i++) out[i] = r.readF32();
}

// FUN_00548600: the old shape type as (shape, sub-mode).
void shapeOf(u8 old, int& shape, int& mode) {
    static const int kShape[12] = {0, 1, 1, 1, 1, 2, 2, 2, 3, 5, 6, 4};
    static const int kMode[12] = {0, 1, 2, 3, 0, 1, 2, 3, 0, 0, 0, 0};
    shape = old < 12 ? kShape[old] : 0;
    mode = old < 12 ? kMode[old] : 0;
}

}  // namespace

// FUN_00545BD0, inner versions up to 19 (every shipped file is 19).
EmitterDef parseEmitter(const LyN::Resource::Resource& resource) {
    resource.expectTag("PAM_");
    LyN::Resource::Reader r(resource.data());
    EmitterDef e;
    const u32 v = e.version = r.readU32();

    e.parFlags = r.readU32();
    readVec3(r, e.boundsMin);
    readVec3(r, e.boundsMax);
    readVec3(r, e.boundsCenter);
    r.skip(4);
    r.readU32();  // legacy burst count (below version 12)
    e.nbPerSec = r.readF32();
    e.simTimeInit = r.readF32();
    e.genOnceValue = r.readU32();
    e.emitterLifeTime = r.readF32();
    if (v == 11) r.readU8();
    if (v >= 12) {
        e.emissionMode = r.readU8();
        e.burstCount = r.readU16();
        e.perBurst = r.readU16();
        e.burstInterval = std::max(r.readF32(), 1e-9f);
        r.readF32();  // +0x1DC
    } else {
        r.skip(4);
    }

    if (v > 2) e.delay = r.readF32();
    if (v > 3) {
        if (v < 13) r.skip(4);
        e.uvAnimRate = r.readF32();
    }

    e.speedMin = r.readF32();
    e.speedMax = r.readF32();
    e.speedAngle1 = r.readF32();
    e.speedAngle2 = r.readF32();
    e.angleMin = r.readF32();
    e.angleMax = r.readF32();
    if (v >= 4)
        for (f32& f : e.angleOther) f = r.readF32();
    e.angleInitMin = r.readF32();
    e.angleInitMax = r.readF32();

    if (v > 8) {
        e.physAxial[0] = r.readF32();
        e.physAxial[1] = r.readF32();
        e.physRadial[0] = r.readF32();
        e.physRadial[1] = r.readF32();
        e.physTangential[0] = r.readF32();
        e.physTangential[1] = r.readF32();
        readVec3(r, e.axialAcc);
        readVec3(r, e.deltaAxialAcc);
        e.radialAcc[0] = r.readF32();
        e.radialAcc[1] = r.readF32();
        e.gravity[0] = r.readF32();
        e.gravity[1] = r.readF32();
        r.readF32();  // +0x194
        r.readF32();  // +0x54
    }

    e.radiusMin = r.readF32();
    readVec3(r, e.accMin);
    readVec3(r, e.accMax);
    e.mulSizeX = r.readF32();
    e.mulSizeY = r.readF32();
    e.oldShape = r.readU8();
    shapeOf(e.oldShape, e.shape, e.shapeMode);
    e.speedType = r.readU8();
    e.orientation = r.readU8();
    if (v > 16) e.positionCurve = r.readU32();
    if (v >= 5) {
        e.renderType = r.readU8();
        r.readU32();                // +0x14
        if (v > 18) r.readU32();    // +0x3C
    }

    if (v >= 2) r.readU8();         // +0x164
    e.rotateOffset = r.readF32();
    if (v < 2) {
        r.skip(8);
    } else {
        readVec3(r, e.localPivot);
    }

    e.objtFactor = r.readF32();
    if (v > 5) r.skip(12);          // mf32_LODDistanceMin, Max, mu32_LODpercent
    r.skip(12);                     // mu32_MetaDef, MetaLevel, MetaPersp
    r.skip(4 + 4 + 4 + 2 + 2 + 12); // TrailMode, NumOlds, OldTimer, +0x190, TrailColorMode, Fixed/TgtFixed/TgtBeg
    if (v >= 2) r.skip(8);          // TrailTileLength, TrailColor
    r.readU32();                    // generation mesh (.geo, shape 6)
    r.readU32();                    // GenGeomType
    e.materialKey = r.readU32();
    if (v < 18) {
        e.meshes.push_back(r.readU32());
    } else {
        const u8 n = r.readU8();
        for (u8 i = 0; i < n; i++) e.meshes.push_back(r.readU32());
    }

    for (u32& k : e.curveKeys) k = r.readU32();
    for (u32& m : e.transferMode) m = r.readU32();
    e.inTransfer = r.readU32();
    for (u32& m : e.transferModifierId) m = r.readU32();
    auto bytes4 = [](u32 v, u8 out[4]) {
        for (int k = 0; k < 4; k++) out[k] = u8(v >> (8 * k));
    };

    if (v != 0) bytes4(r.readU32(), e.transferTarget);
    if (v > 13) {
        e.transferCapacity = r.readU32();
        for (u32& k : e.transferRateCurve) k = r.readU32();
        for (f32& f : e.transferRate) f = r.readF32();
        bytes4(r.readU32(), e.transferRandom);
        if (v > 14) bytes4(r.readU32(), e.transferCount);
    }

    switch (e.shape) {
        case 0:
            readVec3(r, e.shapeCenter);
            break;
        case 1:  // getShapeBox(): t_Min, t_Max, t_Center
            readVec3(r, e.boxMin);
            readVec3(r, e.boxMax);
            readVec3(r, e.shapeCenter);
            r.skip(4);

            break;
        case 2:
        case 3:
        case 4:  // getShapeSphere(): radius, t_Center
            e.radius = r.readF32();
            readVec3(r, e.shapeCenter);
            r.skip(4);
            break;
        case 5:  // getShapeCylinder(): radius, height, t_Center
            e.radius = r.readF32();
            e.height = r.readF32();
            readVec3(r, e.shapeCenter);
            r.skip(4);

            break;
        default:
            break;
    }

    for (Constraint& c : e.constraints) {
        c.type = r.readU32();
        for (f32& p : c.params) p = r.readF32();
    }

    if (v > 9) {  // collision response
        r.skip(4 * 4);              // +0x280, +0x10C, +0x118, +0x110: no reader
        e.contactMode = r.readU8();
        readVec3(r, e.contactLimitSpeed);
        e.contactLimitAngular = r.readF32();
        readVec3(r, e.contactFriction);
        e.contactFrictionAngular = r.readF32();
        e.contactDeflection = r.readF32();
    }

    if (v > 6) r.skip(16);          // texture key, +0x08, +0x10, +0x0C
    if (v > 7) r.skip(4 + 4 + 1 + 1 + 2 + 2);
    const u32 phaseCount = r.readU32();
    if (phaseCount > 64) throw Gear::LoadError(Gear::format("%u phases", phaseCount));
    for (u32 i = 0; i < phaseCount; i++) {
        PhaseDef ph;
        ph.subMaterial = r.readU16();
        ph.flags = r.readU16();
        ph.timeMin = r.readF32();
        ph.timeMax = r.readF32();
        for (int j = 0; j < 8; j++) {
            ph.colorMin[j] = r.readU32();
            ph.colorMax[j] = r.readU32();
        }

        ph.curveKeys[kPhaseColor] = r.readU32();
        ph.curveKeys[kPhaseAlpha] = r.readU32();
        ph.sizeMin[0] = r.readF32();
        ph.sizeMin[1] = r.readF32();
        ph.sizeMax[0] = r.readF32();
        ph.sizeMax[1] = r.readF32();
        if (v >= 4) {
            ph.sizeMin[2] = r.readF32();
            ph.sizeMax[2] = r.readF32();
        }

        ph.curveKeys[kPhaseColorProgress] = r.readU32();  // +0x64
        ph.curveKeys[kPhaseAlphaProgress] = r.readU32();  // +0x74
        ph.curveKeys[kPhaseSizeProgress] = r.readU32();   // +0x6C
        ph.curveKeys[kPhaseSizeX] = r.readU32();          // +0x8C
        ph.curveKeys[kPhaseSizeY] = r.readU32();          // +0x94
        if (v > 4) ph.curveKeys[kPhaseSizeZ] = r.readU32();  // +0x9C
        for (int s = kPhaseSpeed; s < kPhaseCurveCount; s++) ph.curveKeys[s] = r.readU32();  // +0xA4..+0x10C
        if (v < 14) r.skip(16);
        ph.uvMode = r.readU16();
        ph.uvDivX = r.readU16();
        ph.uvDivY = r.readU16();
        ph.uvFirstX = r.readU16();
        ph.uvFirstY = r.readU16();
        ph.uvLastX = r.readU16();
        ph.uvLastY = r.readU16();
        ph.uvFlags = r.readU16();
        ph.speedRotateAxis = r.readU16();
        ph.speedUpRotateAxis = r.readU16();
        e.phases.push_back(ph);
    }

    if (v > 15) {
        e.posOffsetCount = r.readU8();
        if (e.posOffsetCount >= 2) {
            for (u8 i = 0; i < e.posOffsetCount; i++) {
                QuadPoint q;
                readVec3(r, q.offset);
                q.angle = r.readF32();
                q.sizeMul[0] = r.readF32();
                q.sizeMul[1] = r.readF32();
                q.flags = r.readU32();
                e.quadPoints.push_back(q);
            }
        }
    }

    e.trailingBytes = r.remaining();
    return e;
}

}  // namespace LyN::Particles
