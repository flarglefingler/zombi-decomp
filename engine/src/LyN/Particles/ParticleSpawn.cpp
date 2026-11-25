#include <algorithm>
#include <bit>
#include <cmath>

#include "Camera/View.h"
#include "Gear/Math/Random.h"
#include "Gear/Math/SineTable.h"
#include "Math/Matrices.h"
#include "Particles/ParticleSimulation.h"

// ParticleSpawn: the spawn of one particle (FUN_004E12A0 and what it calls: 0x4E60A0 the lifetime and the palette,
// 0x4E5B30 the start state, 0x4E4B10 the velocity, 0x4E4700 an angle's sine and cosine), written in the exe's order so
// that every number is drawn from the shared source the exe draws it from, at the place it draws it:
//   - the 17-bit generator (DAT_00D91CC0, Gear::rand17): the lifetime, the mesh pick, the random tile of a UV sheet and
//     the one number that picks a box's slab or face, `lcgValue`;
//   - the four-lane generator (DAT_00D91CB0, Gear::rand16x4): the eight palette colours of a random-colour emitter;
//   - the table of 2,048 floats (DAT_00DB9360 at the shared cursor DAT_00DBB360, Gear::randomTable): everything else,
//     `tableDraw`, `rangeDraw` (0x4C8FC0).
// Angles are rounded to the sine table's 1,024 steps (Gear/Math/SineTable.h). A spawn is therefore not reproducible
// on its own: its numbers depend on every draw made before it, by the sounds, the sprites and the other particles.
// Was: ParticleSimulation.cpp (the spawn, with a generator of its own for each emitter and std::cos and std::sin).
// Specified by docs/formats/vfx.md (Spawn, The spawn's flags, speed types and orientations).

namespace LyN::Particles {
namespace {

constexpr f32 kTwoPi = 6.2831855f;
constexpr f32 kPi = kTwoPi * 0.5f;
constexpr f32 kQuarterTurn = kTwoPi * 0.25f;
constexpr f32 kFourPi = 12.566371f;  // 0x41490FDB: the circle shapes draw their angle over two turns (the table wraps)

constexpr f32 kRandomScale = 7.629453e-06f;  // 0x4E60A0, 0x4E1160: the 17-bit value to [0, 1]

// A colour is 4 bytes (R, G, B, A, the alpha in the top byte)
constexpr int kBitsPerByte = 8;
constexpr int kColorChannels = 4;
constexpr u32 kByteMask = 0xFF;
constexpr int kMaxChannel = 255;
constexpr f32 kMaxChannelFloat = 255.0f;
constexpr int kAlphaShift = 24;
constexpr u32 kRgbMask = 0xFFFFFF;

// 0xB60620, the colour blend of the start colour: `t` at most 0.02 is the first colour and at least 0.98 the second;
// between, the float t + 32768 + 16384 has t in its mantissa's low bits, seven of which (0x80 down to 0x02) each pick
// the second colour or the first for the byte-wise sum of that colour shifted right by 1 to 7 (a colour blended in 128ths)
constexpr f32 kBlendNearMin = 0.02f;
constexpr f32 kBlendNearMax = 0.98f;
constexpr f32 kBlendBiasHigh = 32768.0f;
constexpr f32 kBlendBiasLow = 16384.0f;
constexpr int kBlendPlanes = 7;
constexpr u32 kBlendPlaneBit[kBlendPlanes] = {0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02};
constexpr u32 kBlendPlaneMask[kBlendPlanes] = {0xFEFEFEFE, 0xFCFCFCFC, 0xF8F8F8F8, 0xF0F0F0F0,
                                               0xE0E0E0E0, 0xC0C0C0C0, 0x80808080};

// The palette of a particle: 8 colours, the four-lane generator stepped twice (four colours a step)
constexpr int kPaletteSize = 8;
constexpr int kPaletteLanes = 4;

constexpr int kAxisCount = 3;
constexpr int kMatrixTranslation = 12;  // the translation of the emitter's matrix (indices 12 to 14)

constexpr f32 kMinLifetime = 1e-4f;  // [I] a particle lives at least this long (the exe divides by the drawn life)
constexpr f32 kCentreMinOffset = 0.0001f;  // 0x4E3470: a shape centre beyond this on an axis is carried by the matrix
constexpr f32 kSignedRange = 2.0f;  // a draw of [0, 1] to [-1, 1] is times 2 less 1

// EmitterDef::shape (0x548600): 0 point, 1 box, 2 disc, 3 sphere, 4 hemisphere, 5 cylinder, 6 mesh points
constexpr int kShapeBox = 1;
constexpr int kShapeDisc = 2;
constexpr int kShapeSphere = 3;
constexpr int kShapeHemisphere = 4;
constexpr int kShapeCylinder = 5;
constexpr int kShapeModeDiscXZ = 2;
constexpr int kShapeModeDiscXY = 3;

// EmitterDef::speedType (+0x58): see 0x4E4B10
constexpr int kSpeedAlongX = 0;
constexpr int kSpeedAlongY = 1;
constexpr int kSpeedAlongZ = 2;
constexpr int kSpeedAlongMinusX = 3;
constexpr int kSpeedAlongMinusY = 4;
constexpr int kSpeedAlongMinusZ = 5;
constexpr int kSpeedRandom = 6;
constexpr int kSpeedRadialOut = 7;
constexpr int kSpeedRecordNormal = 9;
constexpr int kSpeedRecordVelocity = 10;
constexpr int kSpeedRadialIn = 0xD;
constexpr int kSpeedPhysical = 0xE;
constexpr int kSpeedTowardsCamera = 0xF;

constexpr int kOrientationRandomAxes = 0x10;
constexpr int kRenderTypeMesh = 2;
constexpr int kRenderTypeLastSized = 3;  // 2 and 3 draw the size's z as well

// PhaseDef::uvMode: 0 the whole texture, 1 the range's first tile, 2 a random tile (0x4E5B30)
constexpr int kUvTileRange = 1;
constexpr int kUvRandomTile = 2;
constexpr int kUvRandomMirrorU = 1;
constexpr int kUvRandomMirrorV = 2;
constexpr int kUvAlwaysMirrorU = 4;
constexpr int kUvAlwaysMirrorV = 8;
constexpr f32 kMirrorHalf = 0.5f;

constexpr f32 kInheritMinStep = 0.001f;  // 0x4E4B10: the velocity of PARFlags 0x40000 needs a step above this
constexpr f32 kEulerPoleThreshold =
    1.0f - 0.001f;  // 0xB62440: the third element's size within which the angles are plain

// FUN_00B62440 on the emitter's rotation block (+0x254: the unit axes as rows): the angles about x, y and z that a
// mesh particle starts with besides its own. Within 0.999 of the pole (the matrix's third element, the x axis's z) x is
// the atan2 of the y axis's z and the z axis's z, y the arcsine's negative and z the atan2 of the x axis's y and x;
// beyond it x is the atan2 of the z axis's negated y and the y axis's y, y a quarter turn by the element's sign and z 0.
Gear::Vec3 emitterEulerAngles(Gear::Vec3 axisX, Gear::Vec3 axisY, Gear::Vec3 axisZ) {
    // (the exe's atan2 takes and gives doubles, its asin is the float one)
    if (std::fabs(axisX.z) <= kEulerPoleThreshold) {
        return {f32(std::atan2(double(axisY.z), double(axisZ.z))), -std::asin(axisX.z),
                f32(std::atan2(double(axisX.y), double(axisX.x)))};
    }

    return {f32(std::atan2(double(-axisZ.y), double(axisY.y))), axisX.z * kQuarterTurn, 0.0f};
}

// The 17-bit generator stepped, as 0x4E12A0 reads it: (s >> 8) ^ s, as the integer the box's bits and the picks take
u32 lcgValue() { return Gear::rand17().step(); }

// 0xB60620: the start colour between a .pam's two colours
u32 blendColor(u32 first, u32 second, f32 t) {
    if (!(t < kBlendNearMax)) return second;
    if (!(kBlendNearMin < t)) return first;

    const u32 bits = std::bit_cast<u32>(t + kBlendBiasHigh + kBlendBiasLow);
    u32 sum = 0;
    for (int plane = 0; plane < kBlendPlanes; plane++) {
        const u32 chosen = (bits & kBlendPlaneBit[plane]) ? second : first;
        sum += (chosen & kBlendPlaneMask[plane]) >> (plane + 1);
    }

    return sum;
}

// The palette's blend (0x4E60A0, inline): each byte (to - from) * t + from cut to an integer and kept in 0 to 255
u32 paletteColor(u32 from, u32 to, f32 t) {
    u32 out = 0;
    for (int k = 0; k < kColorChannels; k++) {
        const f32 channelFrom = f32((from >> (kBitsPerByte * k)) & kByteMask);
        const f32 channelTo = f32((to >> (kBitsPerByte * k)) & kByteMask);
        const int channel = int((channelTo - channelFrom) * t + channelFrom);

        out |= u32(std::clamp(channel, 0, kMaxChannel)) << (kBitsPerByte * k);
    }

    return out;
}

// 0x4E3470: the shape's centre in the world, which the radial speed types go from (the point, box, disc, sphere and
// hemisphere carry theirs through the matrix when it is more than 1e-4 away on an axis, the others have the position)
Gear::Vec3 shapeCentre(const EmitterDef& def, const Gear::Mat4& matrix, Gear::Vec3 position) {
    if (def.shape > kShapeHemisphere) return position;

    const bool offCentre = std::fabs(def.shapeCenter[0]) > kCentreMinOffset ||
                           std::fabs(def.shapeCenter[1]) > kCentreMinOffset ||
                           std::fabs(def.shapeCenter[2]) > kCentreMinOffset;

    return offCentre ? matrix.transformPoint({def.shapeCenter[0], def.shapeCenter[1], def.shapeCenter[2]}) : position;
}

// The position on a box (0x4E12A0, case 1) in the shape's own space, from the bits of the one 17-bit draw `bits`
// and the table draws each branch makes. `center`, `low` and `high` are the box's centre, minimum and maximum.
// Without PARFlags 0x10000 the points fill the box's slabs between its faces and the same box scaled by RadiusMin
// (the whole box at 0): a slab on z (bit 0 set), one on x (bits 0 and 1 clear) or on y (bit 1), each drawn over the
// other two axes' whole range. The z and y slabs add the centre's x to their own axis (which already holds the
// centre), where the x face adds its own: the exe's own mistake (known-bugs.md #267), reproduced; no shipped box has a
// centre x other than 0 (the census), where it makes no difference.
// With the flag the points are on a face. A plane (shape mode 1 to 3) fixes the axis through the centre.
Gear::Vec3 boxPoint(const EmitterDef& def, u32 bits) {
    const f32 centreX = def.shapeCenter[0];
    const f32 centreY = def.shapeCenter[1];
    const f32 centreZ = def.shapeCenter[2];
    const f32 minX = def.boxMin[0], minY = def.boxMin[1], minZ = def.boxMin[2];
    const f32 maxX = def.boxMax[0], maxY = def.boxMax[1], maxZ = def.boxMax[2];
    const f32 scale = def.radiusMin;  // +0xC0: the hollow's size
    const bool surface = (def.parFlags & ParFlags::kSurface) != 0;
    f32 x, y, z;

    switch (def.shapeMode) {
        case 0:
            if (!surface) {
                const f32 innerMinY = minY * scale, innerMinZ = minZ * scale;
                const f32 innerMaxY = maxY * scale, innerMaxZ = maxZ * scale;

                if (bits & 1) {  // a slab on z: above the hollow or below it
                    const f32 above = rangeDraw(innerMaxZ + centreZ, maxZ + centreZ);
                    const f32 below = rangeDraw(centreZ + innerMinZ, centreZ + minZ);
                    x = rangeDraw(minX + centreX, maxX + centreX);
                    y = rangeDraw(centreY + minY, maxY + centreY);
                    z = (bits & 2) == 0 ? centreX + above : centreX + below;
                } else if ((bits & 2) == 0) {  // a slab on x: a face, the other two axes whole
                    x = ((bits & 8) == 0 ? maxX : minX) + centreX;
                    y = rangeDraw(centreY + minY, maxY + centreY);
                    z = rangeDraw(centreZ + minZ, maxZ + centreZ);
                } else {  // a slab on y
                    const f32 above = rangeDraw(innerMaxY + centreY, maxY + centreY);
                    const f32 below = rangeDraw(centreY + innerMinY, centreY + minY);
                    x = rangeDraw(minX + centreX, maxX + centreX);
                    y = (bits & 4) == 0 ? above + centreX : below + centreX;
                    z = rangeDraw(centreZ + minZ, maxZ + centreZ);
                }
            } else if (bits & 1) {  // a face of z
                x = rangeDraw(minX + centreX, maxX + centreX);
                y = rangeDraw(centreY + minY, maxY + centreY);
                z = (bits & 2) == 0 ? centreZ + maxZ : centreZ + minZ;
            } else if (bits & 2) {  // a face of y
                x = rangeDraw(minX + centreX, maxX + centreX);
                y = centreY + ((bits & 4) == 0 ? maxY : minY);
                z = rangeDraw(centreZ + minZ, maxZ + centreZ);
            } else {  // a face of x
                x = ((bits & 8) == 0 ? maxX : minX) + centreX;
                y = rangeDraw(centreY + minY, maxY + centreY);
                z = rangeDraw(centreZ + minZ, maxZ + centreZ);
            }

            break;
        case 1:  // the plane x = the centre's
            x = centreX;
            if (!surface) {
                y = rangeDraw(centreY + minY, maxY + centreY);
                z = rangeDraw(centreZ + minZ, maxZ + centreZ);
            } else if ((bits & 1) == 0) {  // an edge on y
                y = centreY + ((bits & 2) == 0 ? maxY : minY);
                z = rangeDraw(minZ + centreZ, maxZ + centreZ);
            } else {  // an edge on z
                y = rangeDraw(centreY + minY, maxY + centreY);
                z = (bits & 2) == 0 ? centreZ + maxZ : centreZ + minZ;
            }

            break;
        case 2:  // the plane y = the centre's
            y = centreY;
            if (!surface) {
                x = rangeDraw(minX + centreX, maxX + centreX);
                z = rangeDraw(centreZ + minZ, maxZ + centreZ);
            } else if (bits & 1) {  // an edge on x
                x = rangeDraw(minX + centreX, maxX + centreX);
                z = (bits & 2) == 0 ? centreZ + maxZ : centreZ + minZ;
            } else {  // an edge on z
                x = ((bits & 2) == 0 ? maxX : minX) + centreX;
                z = rangeDraw(centreZ + minZ, maxZ + centreZ);
            }

            break;
        default:  // the plane z = the centre's
            z = centreZ;
            if (!surface) {
                x = rangeDraw(minX + centreX, maxX + centreX);
                y = rangeDraw(centreY + minY, maxY + centreY);
            } else if ((bits & 1) == 0) {  // an edge on x
                x = ((bits & 2) == 0 ? maxX : minX) + centreX;
                y = rangeDraw(centreY + minY, maxY + centreY);
            } else {  // an edge on y
                x = rangeDraw(minX + centreX, maxX + centreX);
                y = (bits & 2) == 0 ? centreY + maxY : centreY + minY;
            }

            break;
    }

    return {x, y, z};
}

// The point of a shape in its own space (0x4E12A0's switch on +0x4C), the draws in the exe's order
Gear::Vec3 shapePoint(const EmitterDef& def, u32 bits) {
    const Gear::Vec3 centre{def.shapeCenter[0], def.shapeCenter[1], def.shapeCenter[2]};
    const bool surface = (def.parFlags & ParFlags::kSurface) != 0;
    const Gear::SineTable& sines = Gear::sineTable();
    auto radiusDraw = [&]() { return surface ? def.radius : rangeDraw(def.radiusMin, def.radius); };

    switch (def.shape) {
        case kShapeBox:
            return boxPoint(def, bits);
        case kShapeDisc: {  // a disc in the YZ (mode 1), XZ (2) or XY (3) plane: two turns of angle, then the radius
            const u32 angle = Gear::SineTable::indexOf(rangeDraw(0.0f, kFourPi));
            const f32 radius = radiusDraw();
            const f32 cosine = radius * sines.cosine(angle);
            const f32 sine = radius * sines.sine(angle);

            if (def.shapeMode == kShapeModeDiscXZ)
                return {centre.x + 0 + cosine, centre.y + 0 + 0, centre.z + sine + 0};
            if (def.shapeMode == kShapeModeDiscXY)
                return {centre.x + 0 + cosine, centre.y + sine + 0, centre.z + 0 + 0};

            return {centre.x + 0 + 0, centre.y + 0 + cosine, centre.z + sine + 0};
        }
        case kShapeSphere:
        case kShapeHemisphere: {
            const bool hemisphere = def.shape == kShapeHemisphere;
            const u32 azimuth = Gear::SineTable::indexOf(tableDraw() * (hemisphere ? kPi : kTwoPi));
            const u32 elevation = Gear::SineTable::indexOf(hemisphere ? rangeDraw(kQuarterTurn, -kQuarterTurn)
                                                                      : rangeDraw(-kQuarterTurn, kQuarterTurn));
            const f32 radius = radiusDraw();
            const f32 cosAzimuth = radius * sines.cosine(azimuth) * sines.cosine(elevation);
            const f32 sinAzimuth = radius * sines.sine(azimuth) * sines.cosine(elevation);
            const f32 up = sines.sine(elevation) * radius;

            // the sphere's z is the elevation's; the hemisphere's y is, and its z is the azimuth's sine
            if (hemisphere) return {centre.x + 0 + cosAzimuth, centre.y + up + 0, centre.z + 0 + sinAzimuth + 0};

            return {centre.x + 0 + cosAzimuth, centre.y + 0 + sinAzimuth, centre.z + up + 0 + 0};
        }
        case kShapeCylinder: {  // about z, the height centred on the centre
            const u32 angle = Gear::SineTable::indexOf(rangeDraw(0.0f, kFourPi));
            const f32 radius = radiusDraw();
            const f32 cosine = radius * sines.cosine(angle);
            const f32 sine = radius * sines.sine(angle);
            const f32 height = rangeDraw(def.height * -0.5f, def.height * 0.5f);

            return {centre.x + sine * 0 + cosine, centre.y + sine + cosine * 0,
                    height + (centre.z + sine * 0 + cosine * 0)};
        }
        default:  // the point, and the mesh points (shape 6, in no shipped emitter): the centre
            return centre;
    }
}

}  // namespace

// FUN_004E12A0: n new particles; with a record, one particle from a parent's transfer. Per particle, in the exe's
// order: the mesh pick, the lifetime and the palette (0x4E60A0), the start state (0x4E5B30: colour, size, UV), the
// position, PARFlags 0x40000's shift, orientation 0x10's two vectors, the velocity (0x4E4B10), the angular speed, the
// start angles, the acceleration; each with the draws it makes.
void spawn(const ParticleSystem& sys, Emitter& emitter, u32 count, f32 dt, const TransferRecord* record) {
    const EmitterDef& def = *emitter.def;
    const PhaseDef& phase = def.phases[0];
    const f32 emitterTime = emitter.invEmitterLife * emitter.age;
    const Gear::SineTable& sines = Gear::sineTable();

    auto emitterCurve = [&](int curveSlot, f32 fallback) {
        return emitter.curves[curveSlot] ? emitter.curves[curveSlot]->evaluate(emitterTime) : fallback;
    };

    // ParFlags::kAtParent: the emitter's position (gen+0x294) is the parent's for this spawn
    Gear::Mat4 matrix = emitter.matrix;
    if (record && (def.parFlags & ParFlags::kAtParent)) {
        matrix.m[kMatrixTranslation] = record->parent.pos.x;
        matrix.m[kMatrixTranslation + 1] = record->parent.pos.y;
        matrix.m[kMatrixTranslation + 2] = record->parent.pos.z;
    }

    const Gear::Vec3 emitterPos{matrix.m[kMatrixTranslation], matrix.m[kMatrixTranslation + 1],
                                matrix.m[kMatrixTranslation + 2]};
    const Gear::Vec3 axisX = emitter.axes[0];
    const Gear::Vec3 axisY = emitter.axes[1];
    const Gear::Vec3 axisZ = emitter.axes[2];
    const bool randomColors = (def.parFlags & ParFlags::kRandomColor) != 0;

    for (u32 k = 0; k < count; k++) {
        Particle particle;
        emitter.spawned++;

        // which of the emitter's meshes: one 17-bit draw, whole (0x4E12A0 at its start)
        if (!def.meshes.empty()) {
            particle.mesh = u8(lcgValue() % u32(def.meshes.size()));
        }

        // 0x4E60A0: the lifetime, from the 17-bit generator: the range, or the phase's distribution curve over it
        const f32 lifeDraw = f32(lcgValue());
        f32 life;
        if (phase.curves[kPhaseLifetime].valid) {
            life = phase.curves[kPhaseLifetime].eval(lifeDraw * kRandomScale) * (phase.timeMax - phase.timeMin) +
                   phase.timeMin;
        } else {
            life = lifeDraw * (phase.timeMax - phase.timeMin) * kRandomScale + phase.timeMin;
        }

        life = std::max(life, kMinLifetime);
        particle.remaining = life;
        particle.invLife = 1.0f / life;

        // the palette: random colours take the four-lane generator twice, four colours a step
        if (randomColors) {
            Gear::Rand16x4& lanes = Gear::rand16x4();
            f32 draws[2 * kPaletteLanes];
            for (int step = 0; step < 2; step++) {
                lanes.step();
                for (int lane = 0; lane < kPaletteLanes; lane++) {
                    draws[step * kPaletteLanes + lane] = f32(i32(lanes.state[lane])) * Gear::Rand16x4::scale();
                }
            }

            for (int j = 0; j < kPaletteSize; j++) {
                particle.palette[j] = paletteColor(phase.colorMin[j], phase.colorMax[j], draws[j]);
            }
        } else {
            for (int j = 0; j < kPaletteSize; j++) {
                particle.palette[j] = phase.colorMin[j];
            }
        }

        // 0x4E5B30: the start colour (a random one is the blend of the first two colours), its alpha by the curve
        u32 color = randomColors ? blendColor(phase.colorMin[0], phase.colorMax[0], tableDraw()) : phase.colorMin[0];
        if (emitter.curves[kCurveAlpha]) {
            const f32 alpha =
                std::clamp(f32(color >> kAlphaShift) * emitterCurve(kCurveAlpha, 1), 0.0f, kMaxChannelFloat);
            color = (color & kRgbMask) | (u32(alpha) << kAlphaShift);
        }

        particle.startColor = color;

        // the size: x, then y (the square flag copies x), then z for the render types 2 and 3
        particle.startSize[0] = rangeDraw(phase.sizeMin[0], phase.sizeMax[0]);
        if (def.parFlags & ParFlags::kSquare) {
            particle.startSize[1] = particle.startSize[0];
        } else if (def.renderType == kRenderTypeMesh || def.renderType == kRenderTypeLastSized) {
            particle.startSize[1] = rangeDraw(phase.sizeMin[1], phase.sizeMax[1]);
            particle.startSize[2] = rangeDraw(phase.sizeMin[2], phase.sizeMax[2]);
        } else {
            particle.startSize[1] = rangeDraw(phase.sizeMin[1], phase.sizeMax[1]);
        }

        particle.startSize[0] *= emitterCurve(kCurveSizeX, 1);
        particle.startSize[1] *= emitterCurve(kCurveSizeY, 1);

        // the texture tile: the whole texture, the range's first tile or a random one (the 17-bit generator)
        const u32 columns = std::max<u32>(phase.uvDivX, 1);
        const u32 rows = std::max<u32>(phase.uvDivY, 1);
        f32 uv[4] = {0, 0, 1, 1};  // u0, v0, u1, v1 (v counts up from the bottom)

        if (phase.uvMode == kUvTileRange) {
            const f32 columnSize = 1.0f / f32(columns);
            const f32 rowSize = 1.0f / f32(rows);
            const f32 top = rowSize * f32(phase.uvFirstY);

            uv[0] = columnSize * f32(phase.uvFirstX);
            uv[2] = 1.0f / f32(columns) + uv[0];
            uv[3] = 1.0f - top;
            uv[1] = 1.0f - (1.0f / f32(rows) + top);
        } else if (phase.uvMode == kUvRandomTile) {
            const u32 tile = lcgValue() % (rows * columns);
            const f32 rowSize = 1.0f / f32(rows);
            const f32 top = f32(tile / columns) * rowSize;

            uv[0] = f32(tile % columns) * (1.0f / f32(columns));
            uv[2] = uv[0] + 1.0f / f32(columns);
            uv[3] = 1.0f - top;
            uv[1] = 1.0f - (top + rowSize);
        }

        // the mirrors read the next two table entries whatever the flags are (0x4E5B30: they are looked at and the
        // cursor moves on by two): U by the first, V by the second
        Gear::RandomTable& table = Gear::randomTable();
        const f32 mirrorU = table.values[table.cursor & 0x7FF];
        const f32 mirrorV = table.values[(table.cursor + 1) & 0x7FF];
        table.cursor += 2;

        if (((phase.uvFlags & kUvRandomMirrorU) && mirrorU < kMirrorHalf) || (phase.uvFlags & kUvAlwaysMirrorU)) {
            std::swap(uv[0], uv[2]);
        }

        if (((phase.uvFlags & kUvRandomMirrorV) && mirrorV < kMirrorHalf) || (phase.uvFlags & kUvAlwaysMirrorV)) {
            std::swap(uv[1], uv[3]);
        }

        std::copy(uv, uv + 4, particle.uv);
        std::copy(particle.startSize, particle.startSize + kAxisCount, particle.size);
        particle.color = particle.startColor;

        // 0x4E12A0: a .pam with a position ring (+0x54, on a shape that is not the point) keeps its first spawn
        // positions and, once the ring is full, replays them in turn without drawing the shape. Otherwise the position
        // on the shape in the emitter's space (one 17-bit draw first, whatever the shape: its bits choose a box's slab
        // or face), scaled by the position curve, then through the emitter's matrix
        const u32 ringSize = def.positionRingSize;
        const bool ringed = ringSize != 0 && def.shape != 0;
        if (ringed && emitter.positionRing.size() != ringSize) emitter.positionRing.resize(ringSize);

        if (ringed && emitter.positionRingFull) {
            particle.pos = emitter.positionRing[emitter.positionRingCursor];
        } else {
            const u32 bits = lcgValue();
            Gear::Vec3 local = shapePoint(def, bits);
            if (emitter.positionCurve) {
                const f32 scale = emitter.positionCurve->evaluate(emitterTime);
                local = {local.x * scale, local.y * scale, local.z * scale};
            }

            particle.pos = matrix.transformPoint(local);
        }

        // 0x4E12A0 (at 0x4E280D): PARFlags 0x40000 puts the particle back along the item's movement since its last
        // step (the previous position less the current), scaled by OBJTFactor; [I] the item's +0x80 is its position
        // (docs/deviations.md T371)
        if (def.parFlags & ParFlags::kInheritVelocity) {
            particle.pos = particle.pos + (sys.previousPosition - sys.position) * def.objtFactor;
        }

        // orientation 0x10: two random unit vectors, the up (+0x64) then the normal (+0x58), each from three draws
        // (x from the third, z from the first)
        if (def.orientation == kOrientationRandomAxes) {
            const f32 firstUp = tableDraw();
            const f32 secondUp = tableDraw();
            const f32 thirdUp = tableDraw();
            particle.fixedUp = normalizeOrZero(
                {thirdUp * kSignedRange - 1.0f, secondUp * kSignedRange - 1.0f, firstUp * kSignedRange - 1.0f});

            const f32 firstNormal = tableDraw();
            const f32 secondNormal = tableDraw();
            const f32 thirdNormal = tableDraw();
            particle.fixedNormal =
                normalizeOrZero({thirdNormal * kSignedRange - 1.0f, secondNormal * kSignedRange - 1.0f,
                                 firstNormal * kSignedRange - 1.0f});
        }

        // the ring takes the position (after the shift and the vectors above) while it is not full, and moves on
        if (ringed) {
            if (!emitter.positionRingFull) emitter.positionRing[emitter.positionRingCursor] = particle.pos;

            emitter.positionRingCursor++;
            if (emitter.positionRingCursor == ringSize) emitter.positionRingFull = true;

            emitter.positionRingCursor %= ringSize;
        }

        // 0x4E4B10: the velocity by speed type. A particle from a transfer of speed type 9 or 10 does not come
        // here: it takes its parent's (the exe's types 9 and 10 skip the function, and its boost and shift with it)
        const bool fromRecord =
            record && (def.speedType == kSpeedRecordNormal || def.speedType == kSpeedRecordVelocity);
        if (fromRecord) {
            if (def.speedType == kSpeedRecordVelocity) {
                particle.vel = record->parent.vel;
            } else {
                particle.vel = normalizeOrZero(record->normal) * Gear::length(record->parent.vel);
            }
        } else {
            switch (def.speedType) {
                case kSpeedAlongX:
                case kSpeedAlongY:
                case kSpeedAlongZ:
                case kSpeedAlongMinusX:
                case kSpeedAlongMinusY:
                case kSpeedAlongMinusZ:
                case kSpeedTowardsCamera: {
                    // FUN_004E6DC0: the main axis and the two across it (for 0xF, 0x4E4B10's own case: the direction
                    // to the nearest view's eye from the particle (0x478020 at the emitter's position; docs/deviations.md
                    // T370), a horizontal axis across it, (d.y, -d.x, 0) normalised, and the cross of the two)
                    Gear::Vec3 main;
                    Gear::Vec3 across1;
                    Gear::Vec3 across2;

                    switch (def.speedType) {
                        case kSpeedAlongX:
                            main = axisX;
                            across1 = axisY;
                            across2 = axisZ;
                            break;
                        case kSpeedAlongY:
                            main = axisY;
                            across1 = axisX;
                            across2 = axisZ;
                            break;
                        case kSpeedAlongZ:
                            main = axisZ;
                            across1 = axisX;
                            across2 = axisY;
                            break;
                        case kSpeedAlongMinusX:
                            main = axisX * -1.0f;
                            across1 = axisY;
                            across2 = axisZ * -1.0f;
                            break;
                        case kSpeedAlongMinusY:
                            main = axisY * -1.0f;
                            across1 = axisX;
                            across2 = axisZ * -1.0f;
                            break;
                        case kSpeedTowardsCamera:
                            main = normalizeOrZero(LyN::Camera::nearestViewPosition(emitterPos) - particle.pos);
                            across1 = normalizeOrZero({main.y, -main.x, 0});
                            across2 = Gear::cross(across1, main);
                            break;
                        default:
                            main = axisZ * -1.0f;
                            across1 = axisX;
                            across2 = axisY * -1.0f;
                            break;
                    }

                    // the spawn direction curves add to the main axis (the second is read again for z, the third not
                    // at all: known-bugs.md #266)
                    const bool hasDirectionX = emitter.curves[kCurveSpawnDirX] != nullptr;
                    const bool hasDirectionY = emitter.curves[kCurveSpawnDirY] != nullptr;
                    if (hasDirectionX) {
                        main.x += emitterCurve(kCurveSpawnDirX, 0);
                    }

                    if (hasDirectionY) {
                        main.y += emitterCurve(kCurveSpawnDirY, 0);
                        main.z += emitterCurve(kCurveSpawnDirY, 0);
                    }

                    if (hasDirectionX || hasDirectionY) {
                        main = normalizeOrZero(main);
                    }

                    // the speed, then the cone's two angles, each a table draw; the angles are rounded to the sine
                    // table's steps
                    const f32 cone = emitterCurve(kCurveCone, 1);
                    const f32 speed = rangeDraw(def.speedMin, def.speedMax);
                    if (def.speedAngle1 == 0 && def.speedAngle2 == 0) {
                        particle.vel = main * speed;
                    } else {
                        const f32 angle1 = rangeDraw(-def.speedAngle1, def.speedAngle1) * cone * Gear::kSineTableScale;
                        const f32 angle2 = rangeDraw(-def.speedAngle2, def.speedAngle2) * cone * Gear::kSineTableScale;
                        const u32 index1 = Gear::SineTable::indexOfSteps(angle1);
                        const u32 index2 = Gear::SineTable::indexOfSteps(angle2);
                        const f32 alongMain = sines.cosine(index1) * speed * sines.cosine(index2);
                        const f32 alongFirst = sines.sine(index1) * speed * sines.cosine(index2);
                        const f32 alongSecond = sines.sine(index2) * speed;

                        particle.vel = main * alongMain;
                        particle.vel = particle.vel + across1 * alongFirst;
                        particle.vel = particle.vel + across2 * alongSecond;
                    }

                    break;
                }
                case kSpeedRandom: {  // a random direction: three draws, the speed's
                    const f32 x = tableDraw() * kSignedRange - 1.0f;
                    const f32 y = tableDraw() * kSignedRange - 1.0f;
                    const f32 z = tableDraw() * kSignedRange - 1.0f;
                    const f32 speed = rangeDraw(def.speedMin, def.speedMax);

                    particle.vel = normalizeOrZero({x, y, z}) * speed;
                    break;
                }
                case kSpeedRadialOut:
                case kSpeedRadialIn: {  // radial, out (7) or in (0xD), from the shape's centre; the speed's draw only
                    // for a particle not at the centre
                    const Gear::Vec3 offset = particle.pos - shapeCentre(def, matrix, emitterPos);
                    const f32 distance = Gear::length(offset);
                    if (distance != 0) {
                        f32 factor = rangeDraw(def.speedMin, def.speedMax) / distance;
                        if (def.speedType == kSpeedRadialIn) factor = -factor;

                        particle.vel = offset * factor;
                    } else {
                        particle.vel = offset;
                    }

                    break;
                }
                case kSpeedPhysical: {  // along the emitter's z row, around it and away from the shape's centre
                    particle.radial = normalizeOrZero(particle.pos - shapeCentre(def, matrix, emitterPos));
                    const Gear::Vec3 axial{matrix.m[8], matrix.m[9], matrix.m[10]};
                    auto spread = [](f32 mean, f32 delta) {
                        const f32 low = mean - delta;
                        return rangeDraw(low, (delta + mean));
                    };

                    particle.vel = axial * spread(def.physAxial[0], def.physAxial[1]);
                    const f32 tangential = spread(def.physTangential[0], def.physTangential[1]);
                    particle.vel = particle.vel + Gear::cross(axial, particle.radial) * tangential;
                    particle.vel = particle.vel + particle.radial * spread(def.physRadial[0], def.physRadial[1]);

                    break;
                }
                default:  // mesh normals (8) and the cones about a record (0xB, 0xC): in no shipped emitter
                    break;
            }

            // 0x4E4B10 (at 0x4E5697): the item's movement over the step, scaled by OBJTFactor, joins the velocity
            // before the speed boost takes its copy of it
            if ((def.parFlags & ParFlags::kInheritVelocity) && kInheritMinStep < dt) {
                particle.vel = particle.vel + (sys.position - sys.previousPosition) * (def.objtFactor / dt);
            }

            particle.velStart = particle.vel;
            if (emitter.curves[kCurveSpeedBoost]) {
                particle.boostPrev = emitter.curves[kCurveSpeedBoost]->evaluate(dt);
                particle.vel = particle.vel * particle.boostPrev;
            }
        }

        particle.dir = normalizeOrZero(particle.vel);

        // the angular speed: the three angles' speeds (x, then y and z for the mesh particles), three draws whatever
        // the render type; with PARFlags 0x8000 one draw whose sign follows the particle's direction against the view's
        // right (and with 0x20000 its UV is mirrored in V). A transferred particle with 0x80 keeps its parent's.
        // [I] the vector the exe tests against is the first row of the matrix at the display object's +0x4C
        // (DAT_00D94460, 0x4772B0 hands it to the view), taken as the window view's right (docs/deviations.md T372)
        if (record && (def.parFlags & ParFlags::kParentAngularSpeed)) {
            particle.angularSpeed = record->parent.angularSpeed;
        } else if (!(def.parFlags & ParFlags::kSignByFacing)) {
            particle.angularSpeed = rangeDraw(def.angleMin, def.angleMax);
            particle.tumbleSpeed[0] = rangeDraw(def.angleOther[0], def.angleOther[1]);
            particle.tumbleSpeed[1] = rangeDraw(def.angleOther[2], def.angleOther[3]);
        } else {
            particle.angularSpeed = rangeDraw(def.angleMin, def.angleMax);
            Gear::Vec3 viewRight;
            LyN::Camera::CAM_ViewHorizonGet(i64(LyN::Camera::windowView()), &viewRight);
            if (Gear::dot(particle.vel, viewRight) < 0) {
                particle.angularSpeed = -particle.angularSpeed;
                if (def.parFlags & ParFlags::kSwapUvMirrored) {
                    std::swap(particle.uv[1], particle.uv[3]);
                }
            }
        }

        // The start angles: a mesh particle's three are the .pam's range plus the angles of the emitter's axes
        // (0xB62440, of the rotation block at +0x254), one draw each, x then y then z; the others' one
        if (def.renderType == kRenderTypeMesh) {
            const Gear::Vec3 euler = emitterEulerAngles(axisX, axisY, axisZ);
            particle.angle = rangeDraw(def.angleInitMin, def.angleInitMax) + euler.x;
            particle.tumble[0] = rangeDraw(def.angleInitMin, def.angleInitMax) + euler.y;
            particle.tumble[1] = rangeDraw(def.angleInitMin, def.angleInitMax) + euler.z;
        } else {
            particle.angle = rangeDraw(def.angleInitMin, def.angleInitMax);
        }

        if (emitter.curves[kCurveAngularSpeed]) {
            // the three angles (+0x1C, +0xD0, +0xD4) all take it
            const f32 turn = emitter.curves[kCurveAngularSpeed]->evaluate(dt) * particle.angularSpeed * dt;
            particle.angle += turn;
            particle.tumble[0] += turn;
            particle.tumble[1] += turn;
        }

        // the acceleration: a physical emitter's own (three draws about its axial acceleration, then the radial one),
        // a transferred particle with PARFlags 0x100 keeps its parent's (no draw), the others the .pam's box
        if (def.speedType == kSpeedPhysical) {
            auto spread = [](f32 mean, f32 delta) { return rangeDraw(mean - delta, (delta + mean)); };

            particle.acc = {spread(def.axialAcc[0], def.deltaAxialAcc[0]), 0, 0};
            particle.acc.y = spread(def.axialAcc[1], def.deltaAxialAcc[1]);
            particle.acc.z = spread(def.axialAcc[2], def.deltaAxialAcc[2]);
            particle.acc = particle.acc + particle.radial * spread(def.radialAcc[0], def.radialAcc[1]);
        } else if (record && (def.parFlags & ParFlags::kParentAcceleration)) {
            particle.acc = record->parent.acc;
        } else {
            particle.acc.x = rangeDraw(def.accMin[0], def.accMax[0]);
            particle.acc.y = rangeDraw(def.accMin[1], def.accMax[1]);
            particle.acc.z = rangeDraw(def.accMin[2], def.accMax[2]);
        }

        // (the curve multiplies a parent's acceleration too: the exe scales whatever the three branches left)
        particle.acc = particle.acc * emitterCurve(kCurveAccelSpawn, 1);

        // 0x4E12A0, element +0x524 & 0x200: the quad builder applies the live
        // emitter matrix at draw time. Position, velocity and direction are stored local.
        if (emitter.element.flags & ElementFlags::kEmitterSpace) {
            const Gear::Mat4 inverse = LyN::Math::invertAffine(emitter.matrix);
            particle.pos = inverse.transformPoint(particle.pos);
            particle.vel = transformVector(inverse, particle.vel);
            particle.dir = transformVector(inverse, particle.dir);
        }

        emitter.particles.push_back(particle);
    }
}

}  // namespace LyN::Particles
