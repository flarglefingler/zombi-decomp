#include "Particles/ParticleDefinitions.h"

#include <algorithm>

// The readers of the particle files: parseEmitter reads a .pam (an emitter), parseParticleSystem a .par (a system of
// emitter elements), and BakedCurve::eval samples a phase curve baked from a .crv.
// Was: ParticleEmitterDefinition.cpp (the .pam emitters), ParticleSystemDefinition.cpp (the .par systems).
// Specified in docs/formats/vfx.md.

namespace LyN::Particles {

namespace {

// The baked curve (0x4E4A40): 8 samples, 7 intervals between them.
constexpr f32 kBakedIntervalCount = 7.0f;  // x in 0..1 becomes a position in 0..7
constexpr int kBakedLastInterval = 7;      // the last interval's first sample (the game doesn't clamp: see eval)

}  // namespace

f32 BakedCurve::eval(f32 t) const {
    // Inlined everywhere in the update: x = t * scale + offset, at most 1, wrapped when looping.
    f32 x = t * scale + offset;
    if (x > 1.0f) x = 1.0f;
    if (loop >= 0) x -= f32(int(x));
    const f32 position = kBakedIntervalCount * x;
    const int i = std::clamp(int(position), 0,
                             kBakedLastInterval);  // the game doesn't clamp: x stays in 0..1 for the shipped curves

    return (samples[i + 1] - samples[i]) * (position - f32(i)) + samples[i];
}

namespace {

// The .pam's inner versions at which a field appears (FUN_00545BD0; every shipped file is 19). The comparison next to
// each use (>, >=, <, ==) is the loader's own: the constant is the version it names.
constexpr u32 kPamVersionLegacyByte = 11;           // == it: a byte follows the emitter's life time
constexpr u32 kPamVersionBurst = 12;  // from it: the emission mode, burst counts and interval are stored
constexpr u32 kPamVersionDelayAbove = 2;  // above it: the delay is stored
constexpr u32 kPamVersionUvAnimAbove = 3;  // above it: the UV animation rate is stored
constexpr u32 kPamVersionUvAnimPaddingBelow = 13;  // below it: a word precedes the UV animation rate
constexpr u32 kPamVersionAngleOther = 4;  // from it: the mesh particles' y and z angular speeds
constexpr u32 kPamVersionPhysicsAbove = 8;  // above it: the axial / radial / tangential block
constexpr u32 kPamVersionPositionCurveAbove = 16;  // above it: the position curve key
constexpr u32 kPamVersionRenderType = 5;  // from it: the render type and a word
constexpr u32 kPamVersionRenderExtraAbove = 18;  // above it: one more word after the render type's
constexpr u32 kPamVersionPivot = 2;  // from it: a byte (+0x164), the local pivot, the trail tile fields
constexpr u32 kPamVersionLodAbove = 5;  // above it: the LOD distances and percent
constexpr u32 kPamVersionMeshList = 18;  // from it: a counted mesh list, before it a single mesh key
constexpr u32 kPamVersionTransferRateAbove = 13;  // above it: the transfer capacity, rate curves, rates and flags
constexpr u32 kPamVersionTransferCountAbove = 14;  // above it: the records per contact or death
constexpr u32 kPamVersionContactAbove = 9;  // above it: the collision response
constexpr u32 kPamVersionTextureKeyAbove = 6;  // above it: the texture key and three words
constexpr u32 kPamVersionTrailTailAbove = 7;  // above it: a 14-byte block before the phases
constexpr u32 kPamVersionPhaseSizeZ = 4;  // from it: a phase's size Z min and max
constexpr u32 kPamVersionPhaseSizeZCurveAbove = 4;  // above it: a phase's size Z curve key
constexpr u32 kPamVersionPhasePaddingBelow = 14;  // below it: 16 bytes before a phase's UV fields
constexpr u32 kPamVersionQuadPointsAbove = 15;  // above it: the multi-point quads

// Bytes the loader reads and drops (fields the reimplementation has no use for), or reads and does not keep.
constexpr size_t kSkipAfterBounds = 4;  // [I] a word between the bounds and the legacy burst count
constexpr size_t kSkipBurstTail = 4;  // before version 12: the place of the +0x1DC float
constexpr size_t kSkipUvAnimPadding = 4;  // a word before the UV animation rate (below version 13)
constexpr size_t kSkipLod = 12;  // mf32_LODDistanceMin, Max, mu32_LODpercent
constexpr size_t kSkipMeta = 12;  // mu32_MetaDef, MetaLevel, MetaPersp
constexpr size_t kSkipTrail =
    4 + 4 + 4 + 2 + 2 + 12;  // TrailMode, NumOlds, OldTimer, +0x190, TrailColorMode, Fixed/TgtFixed/TgtBeg
constexpr size_t kSkipTrailTile = 8;  // TrailTileLength, TrailColor
constexpr size_t kSkipPivotLegacy = 8;  // before version 2: the pivot's place
constexpr size_t kSkipShapeTail = 4;  // [I] a word after the box, sphere, disc and cylinder shape fields
constexpr size_t kSkipCollision = 4 * 4;  // +0x280, +0x10C, +0x118, +0x110: no reader
constexpr size_t kSkipTexture = 16;  // texture key, +0x08, +0x10, +0x0C
constexpr size_t kSkipTrailTail = 4 + 4 + 1 + 1 + 2 + 2;  // [I] the block before the phases
constexpr size_t kSkipPhasePadding = 16;  // before version 14: four words before a phase's UV fields

// Limits of our own (a parser guard; no shipped file comes near them).
constexpr u32 kMaxPhaseCount = 64;  // [I] more phases is taken as a corrupt file

// The shapes FUN_00548600 maps the old shape type to (EmitterDef::shape).
constexpr int kShapePoint = 0;
constexpr int kShapeBox = 1;
constexpr int kShapeDisc = 2;
constexpr int kShapeSphere = 3;
constexpr int kShapeHemisphere = 4;
constexpr int kShapeCylinder = 5;

// A packed word of four bytes (the transfer targets, flags and counts).
constexpr int kPackedByteCount = 4;
constexpr int kBitsPerByte = 8;

constexpr int kVec3Size = 3;  // the components of a vector

void readVec3(LyN::Resource::Reader& reader, f32 out[3]) {
    for (int i = 0; i < kVec3Size; i++) out[i] = reader.readF32();
}

// FUN_00548600: the old shape type as (shape, sub-mode).
constexpr int kOldShapeCount = 12;  // the old shape types the table knows; any other is a point

void shapeOf(u8 oldShape, int& shape, int& mode) {
    // old shape type:               0  1  2  3  4  5  6  7  8  9  10 11
    static const int kShape[kOldShapeCount] = {0, 1, 1, 1, 1, 2, 2, 2, 3, 5, 6, 4};
    static const int kMode[kOldShapeCount] = {0, 1, 2, 3, 0, 1, 2, 3, 0, 0, 0, 0};
    shape = oldShape < kOldShapeCount ? kShape[oldShape] : 0;
    mode = oldShape < kOldShapeCount ? kMode[oldShape] : 0;
}

}  // namespace

// FUN_00545BD0, inner versions up to 19 (every shipped file is 19). Long on purpose: it is the loader's one routine,
// field by field in the file's order.
EmitterDef parseEmitter(const LyN::Resource::Resource& resource) {
    resource.expectTag("PAM_");
    LyN::Resource::Reader reader(resource.data());
    EmitterDef emitter;
    const u32 version = emitter.version = reader.readU32();

    emitter.parFlags = reader.readU32();
    readVec3(reader, emitter.boundsMin);
    readVec3(reader, emitter.boundsMax);
    readVec3(reader, emitter.boundsCenter);
    reader.skip(kSkipAfterBounds);
    reader.readU32();  // legacy burst count (below version 12)
    emitter.nbPerSec = reader.readF32();
    emitter.simTimeInit = reader.readF32();
    emitter.genOnceValue = reader.readU32();
    emitter.emitterLifeTime = reader.readF32();
    if (version == kPamVersionLegacyByte) reader.readU8();
    if (version >= kPamVersionBurst) {
        emitter.emissionMode = reader.readU8();
        emitter.burstCount = reader.readU16();
        emitter.perBurst = reader.readU16();
        emitter.burstInterval = std::max(reader.readF32(), kMinBurstInterval);
        reader.readF32();  // +0x1DC
    } else {
        reader.skip(kSkipBurstTail);
    }

    if (version > kPamVersionDelayAbove) emitter.delay = reader.readF32();
    if (version > kPamVersionUvAnimAbove) {
        if (version < kPamVersionUvAnimPaddingBelow) reader.skip(kSkipUvAnimPadding);
        emitter.uvAnimRate = reader.readF32();
    }

    emitter.speedMin = reader.readF32();
    emitter.speedMax = reader.readF32();
    emitter.speedAngle1 = reader.readF32();
    emitter.speedAngle2 = reader.readF32();
    emitter.angleMin = reader.readF32();
    emitter.angleMax = reader.readF32();
    if (version >= kPamVersionAngleOther) {
        for (f32& angle : emitter.angleOther) angle = reader.readF32();
    }

    emitter.angleInitMin = reader.readF32();
    emitter.angleInitMax = reader.readF32();

    if (version > kPamVersionPhysicsAbove) {
        emitter.physAxial[0] = reader.readF32();
        emitter.physAxial[1] = reader.readF32();
        emitter.physRadial[0] = reader.readF32();
        emitter.physRadial[1] = reader.readF32();
        emitter.physTangential[0] = reader.readF32();
        emitter.physTangential[1] = reader.readF32();
        readVec3(reader, emitter.axialAcc);
        readVec3(reader, emitter.deltaAxialAcc);
        emitter.radialAcc[0] = reader.readF32();
        emitter.radialAcc[1] = reader.readF32();
        emitter.gravity[0] = reader.readF32();
        emitter.gravity[1] = reader.readF32();
        reader.readF32();  // +0x194
        emitter.positionRingSize = reader.readU32();  // +0x54
    }

    emitter.radiusMin = reader.readF32();
    readVec3(reader, emitter.accMin);
    readVec3(reader, emitter.accMax);
    emitter.mulSizeX = reader.readF32();
    emitter.mulSizeY = reader.readF32();
    emitter.oldShape = reader.readU8();
    shapeOf(emitter.oldShape, emitter.shape, emitter.shapeMode);
    emitter.speedType = reader.readU8();
    emitter.orientation = reader.readU8();
    if (version > kPamVersionPositionCurveAbove) emitter.positionCurve = reader.readU32();
    if (version >= kPamVersionRenderType) {
        emitter.renderType = reader.readU8();
        reader.readU32();  // +0x14
        if (version > kPamVersionRenderExtraAbove) reader.readU32();  // +0x3C
    }

    if (version >= kPamVersionPivot) reader.readU8();  // +0x164
    emitter.rotateOffset = reader.readF32();
    if (version < kPamVersionPivot) {
        reader.skip(kSkipPivotLegacy);
    } else {
        readVec3(reader, emitter.localPivot);
    }

    emitter.objtFactor = reader.readF32();
    if (version > kPamVersionLodAbove) reader.skip(kSkipLod);  // mf32_LODDistanceMin, Max, mu32_LODpercent
    reader.skip(kSkipMeta);  // mu32_MetaDef, MetaLevel, MetaPersp
    reader.skip(kSkipTrail);  // TrailMode, NumOlds, OldTimer, +0x190, TrailColorMode, Fixed/TgtFixed/TgtBeg
    if (version >= kPamVersionPivot) reader.skip(kSkipTrailTile);  // TrailTileLength, TrailColor
    reader.readU32();  // generation mesh (.geo, shape 6)
    reader.readU32();  // GenGeomType
    emitter.materialKey = reader.readU32();
    if (version < kPamVersionMeshList) {
        emitter.meshes.push_back(reader.readU32());
    } else {
        const u8 meshCount = reader.readU8();
        for (u8 i = 0; i < meshCount; i++) emitter.meshes.push_back(reader.readU32());
    }

    for (u32& curveKey : emitter.curveKeys) curveKey = reader.readU32();
    for (u32& mode : emitter.transferMode) mode = reader.readU32();
    emitter.inTransfer = reader.readU32();
    for (u32& modifierId : emitter.transferModifierId) modifierId = reader.readU32();

    // A packed word of four bytes, the first in the low bits.
    auto unpackBytes = [](u32 packed, u8 out[4]) {
        for (int k = 0; k < kPackedByteCount; k++) out[k] = u8(packed >> (kBitsPerByte * k));
    };

    if (version != 0) unpackBytes(reader.readU32(), emitter.transferTarget);
    if (version > kPamVersionTransferRateAbove) {
        emitter.transferCapacity = reader.readU32();
        for (u32& rateCurve : emitter.transferRateCurve) rateCurve = reader.readU32();
        for (f32& rate : emitter.transferRate) rate = reader.readF32();
        unpackBytes(reader.readU32(), emitter.transferRandom);
        if (version > kPamVersionTransferCountAbove) unpackBytes(reader.readU32(), emitter.transferCount);
    }

    switch (emitter.shape) {
        case kShapePoint:
            readVec3(reader, emitter.shapeCenter);
            break;
        case kShapeBox:  // getShapeBox(): t_Min, t_Max, t_Center
            readVec3(reader, emitter.boxMin);
            readVec3(reader, emitter.boxMax);
            readVec3(reader, emitter.shapeCenter);
            reader.skip(kSkipShapeTail);

            break;
        case kShapeDisc:
        case kShapeSphere:
        case kShapeHemisphere:  // getShapeSphere(): radius, t_Center
            emitter.radius = reader.readF32();
            readVec3(reader, emitter.shapeCenter);
            reader.skip(kSkipShapeTail);
            break;
        case kShapeCylinder:  // getShapeCylinder(): radius, height, t_Center
            emitter.radius = reader.readF32();
            emitter.height = reader.readF32();
            readVec3(reader, emitter.shapeCenter);
            reader.skip(kSkipShapeTail);

            break;
        default:
            break;
    }

    for (Constraint& constraint : emitter.constraints) {
        constraint.type = reader.readU32();
        for (f32& param : constraint.params) param = reader.readF32();
    }

    if (version > kPamVersionContactAbove) {  // collision response
        reader.skip(kSkipCollision);  // +0x280, +0x10C, +0x118, +0x110: no reader
        emitter.contactMode = reader.readU8();
        readVec3(reader, emitter.contactLimitSpeed);
        emitter.contactLimitAngular = reader.readF32();
        readVec3(reader, emitter.contactFriction);
        emitter.contactFrictionAngular = reader.readF32();
        emitter.contactDeflection = reader.readF32();
    }

    if (version > kPamVersionTextureKeyAbove) reader.skip(kSkipTexture);  // texture key, +0x08, +0x10, +0x0C
    if (version > kPamVersionTrailTailAbove) reader.skip(kSkipTrailTail);
    const u32 phaseCount = reader.readU32();
    if (phaseCount > kMaxPhaseCount) throw Gear::LoadError(Gear::format("%u phases", phaseCount));
    for (u32 i = 0; i < phaseCount; i++) {
        PhaseDef phase;
        phase.subMaterial = reader.readU16();
        phase.flags = reader.readU16();
        phase.timeMin = reader.readF32();
        phase.timeMax = reader.readF32();
        for (int j = 0; j < int(kPhasePaletteSize); j++) {
            phase.colorMin[j] = reader.readU32();
            phase.colorMax[j] = reader.readU32();
        }

        phase.curveKeys[kPhaseColor] = reader.readU32();
        phase.curveKeys[kPhaseAlpha] = reader.readU32();
        phase.sizeMin[0] = reader.readF32();
        phase.sizeMin[1] = reader.readF32();
        phase.sizeMax[0] = reader.readF32();
        phase.sizeMax[1] = reader.readF32();
        if (version >= kPamVersionPhaseSizeZ) {
            phase.sizeMin[2] = reader.readF32();
            phase.sizeMax[2] = reader.readF32();
        }

        phase.curveKeys[kPhaseColorProgress] = reader.readU32();  // +0x64
        phase.curveKeys[kPhaseAlphaProgress] = reader.readU32();  // +0x74
        phase.curveKeys[kPhaseSizeProgress] = reader.readU32();  // +0x6C
        phase.curveKeys[kPhaseSizeX] = reader.readU32();  // +0x8C
        phase.curveKeys[kPhaseSizeY] = reader.readU32();  // +0x94
        if (version > kPamVersionPhaseSizeZCurveAbove) phase.curveKeys[kPhaseSizeZ] = reader.readU32();  // +0x9C
        for (int slot = kPhaseSpeed; slot < kPhaseCurveCount; slot++) {
            phase.curveKeys[slot] = reader.readU32();  // +0xA4..+0x10C
        }

        if (version < kPamVersionPhasePaddingBelow) reader.skip(kSkipPhasePadding);
        phase.uvMode = reader.readU16();
        phase.uvDivX = reader.readU16();
        phase.uvDivY = reader.readU16();
        phase.uvFirstX = reader.readU16();
        phase.uvFirstY = reader.readU16();
        phase.uvLastX = reader.readU16();
        phase.uvLastY = reader.readU16();
        phase.uvFlags = reader.readU16();
        phase.speedRotateAxis = reader.readU16();
        phase.speedUpRotateAxis = reader.readU16();
        emitter.phases.push_back(phase);
    }

    if (version > kPamVersionQuadPointsAbove) {
        emitter.posOffsetCount = reader.readU8();
        if (emitter.posOffsetCount >= 2) {
            for (u8 i = 0; i < emitter.posOffsetCount; i++) {
                QuadPoint quadPoint;
                readVec3(reader, quadPoint.offset);
                quadPoint.angle = reader.readF32();
                quadPoint.sizeMul[0] = reader.readF32();
                quadPoint.sizeMul[1] = reader.readF32();
                quadPoint.flags = reader.readU32();
                emitter.quadPoints.push_back(quadPoint);
            }
        }
    }

    emitter.trailingBytes = reader.remaining();
    return emitter;
}

namespace {

// The .par's resource versions (0x7EA4D0; all 763 shipped files are 53).
constexpr u32 kParVersionMin = 51;  // below it the loader isn't mirrored
constexpr u32 kParVersionZList = 52;  // from it: the ZList byte and the draw mask
constexpr u32 kParVersionGlobalColor = 53;  // from it: the global colour and size

// The modifier header (0x6ECC80) and the element (0x7EA170).
constexpr u32 kModifierHeaderMagic = 0xC0DEC0DE;  // the modifier header's first word
constexpr u32 kMaxSubSystems = 128;  // [I] more sub-system slots is taken as a corrupt file
constexpr u32 kElementVersionIdAbove = 1;  // above it: the element's ID byte
constexpr u32 kElementVersionFreqFactorAbove = 3;  // above it: the frequency factor
constexpr u32 kElementVersionFactorsAbove = 5;  // above it: the init, life time, delay, interval, seed, loop factors
constexpr int kMatrixFloatCount = 16;  // a 4 x 4 block of the element's transform

}  // namespace

// 0x7EA4D0 for resource versions >= 51 (all 763 shipped files are 53): the modifier header
// (0x6ECC80), the sub-systems, then the list, draw mask, colour and size.
ParticleSystemDef parseParticleSystem(const LyN::Resource::Resource& resource) {
    resource.expectTag("PAR");
    const u32 resourceVersion = resource.version();
    if (resourceVersion < kParVersionMin) {
        throw Gear::LoadError(Gear::format("particle system version %u not supported", resourceVersion));
    }

    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kModifierHeaderMagic) {
        throw Gear::LoadError("particle system without 0xC0DEC0DE header");
    }

    reader.readU16();  // mu16_MDF_Version
    const u32 modifierFlags = reader.readU32();  // mu32_Flags
    reader.readU16();  // u16Type (10)
    reader.readU16();  // mu16_ID
    reader.readU32();  // reference slot
    ParticleSystemDef def;
    def.modifierFlags = modifierFlags;
    const u32 count = reader.readU32();
    if (count > kMaxSubSystems) throw Gear::LoadError(Gear::format("%u sub-systems", count));

    def.slotCount = count;
    for (u32 i = 0; i < count; i++) {
        if (reader.readU32() == 0) continue;  // subExist

        ParticleElement element;  // 0x7EA170
        element.slot = i;
        element.version = reader.readU32();
        element.flags = reader.readU32();
        if (element.version > kElementVersionIdAbove) element.id = reader.readU8();
        if (element.version != 0) {  // the 0x90-byte transform block
            f32 rows[kMatrixFloatCount], rotation[kMatrixFloatCount];
            for (f32& value : rows) value = reader.readF32();
            for (f32& value : rotation) value = reader.readF32();
            Gear::Vec3 translation{reader.readF32(), reader.readF32(), reader.readF32()};
            reader.readU32();
            element.local = Gear::Mat4::fromRowAxes(rows, translation);
        }

        if (element.version > kElementVersionFreqFactorAbove) element.freqFactor = reader.readF32();
        if (element.version > kElementVersionFactorsAbove) {
            element.freqFactorInit = reader.readF32();
            element.lifeTimeFactor = reader.readF32();
            element.delayFactor = reader.readF32();
            element.intervalFactor = reader.readF32();
            element.randomSeedFactor = reader.readF32();
            element.autoStopLoopFactor = reader.readF32();
        }

        reader.readU32();  // m_ref (unused)
        element.pamKey = reader.readU32();
        def.elements.push_back(element);
    }

    if (resourceVersion >= kParVersionZList) {
        def.zList = reader.readU8();
        def.drawMask = reader.readU32();
    }

    if (resourceVersion >= kParVersionGlobalColor) {
        def.globalColor = reader.readU32();
        def.globalSize = reader.readF32();
    }

    def.trailingBytes = reader.remaining();
    return def;
}

}  // namespace LyN::Particles
