#include "K3D/GpuSprite/ShapeSpriteGen.h"

#include <algorithm>
#include <bit>

#include "Gear/Math/Random.h"
#include "K3D/GpuSprite/SpritePack.h"
#include "K3D/Scene.h"
#include "Camera/View.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "World/Objects.h"

// The shape sprite generator (the rain's surface splashes), in three parts (the header's order is file, generator,
// modifier; here the generator comes first so that the compiled code stays identical to the merged unit's):
//   the generator                   (K3D_ShapeSpriteGen: reset, commands, and the per-update spawn of sprites 0xC16A30)
//   the .ssg file's parser          (0xC15DF0 and the readers it calls: subsystems 0xC15F50, parts 0xC15A50)
//   the modifier                    (class 0x56: makes the generator, MDF_Geti / Seti / Getf / Setf, the update list)
// Was: shape_sprite_gen.cpp, shape_sprite_gen_file.cpp, shape_sprite_gen_modifier.cpp (each part keeps its comments,
// addresses and markers).
// Specified in docs/formats/gpu_sprite.md and docs/gameplay/weather.md.

namespace LyN::K3D {

namespace {

using Subsystem = ShapeSpriteGenFile::Subsystem;

// The modifier header the .ssg starts with (0x6ECC80)
constexpr u32 kModifierMagic = 0xC0DEC0DE;             // the header's magic
constexpr u16 kModifierVersion = 4;                    // mu16_MDF_Version
constexpr size_t kModifierHeaderRest = 4 + 2 + 2 + 4;  // mu32_Flags, u16Type, mu16_ID and the prefab reference
constexpr size_t kVisualItemBlockSize = 14;            // the visual item's block after it ([I] untraced, skipped)

// The class data's versions that added fields (0xC15F50)
constexpr u32 kVersionFlagsAndRanges = 2;  // flags, position offsets, initial speeds, life, scale, colour
constexpr u32 kVersionAhead = 3;           // ahead, fade
constexpr u32 kVersionSubsystemList = 4;   // the subsystem count (one subsystem below it)
constexpr u32 kVersionInnerRadius = 5;     // innerRadius
constexpr u32 kVersionOnAtReset = 6;       // flag 8 comes from the file (below it the loader adds it)
constexpr u32 kVersionId = 7;              // id

// The generator's limits
constexpr u32 kOutCapacity = 1000;  // 0xC16A30's buffer of points per subsystem (+0xE0 = 0x3E8)
constexpr u32 kBatch = 100;         // the sprites built and handed on at a time
constexpr f32 kMaxDt = 0.05f;       // DAT_00C69AC0
const f32 kRand17Scale = std::bit_cast<f32>(0x37000040u);  // DAT_00C6CE10, 1 / 131072

// The colour's layout (D3DCOLOR)
constexpr u32 kAlphaShift = 24;        // the alpha is the top byte
constexpr u32 kColorRgbMask = 0xFFFFFF;  // the other three bytes

// The matrices' shape: three axes of three components, rows of four in a 4x4
constexpr int kAxisCount = 3;
constexpr int kMatrix3Count = 9;
constexpr int kMatrix4Stride = 4;

// The render command list's messages to the generator (0xC16270): the parameter that goes with (index << 24)
constexpr u32 kCommandRate = 3;         // the rate (0xC14F40, +0xC)
constexpr u32 kCommandRateFactor = 5;   // the rate as a factor of the file's (+0xC = v * +8)
constexpr u32 kCommandOn = 0x1A;        // flag 0x10 (0xC16220)

// The MDF keys' parameters (the low 16 bits of the key; the subsystem index is the rest, from bit 16)
constexpr u64 kMdfParameterMask = 0xFFFF;
constexpr u32 kMdfIndexShift = 16;
constexpr u32 kMdfSetiOn = 2;          // MDF_Seti (0x835000): on or off
constexpr u32 kMdfSetfRate = 1;        // MDF_Setf (0x834F70): the rate
constexpr u32 kMdfSetfRateFactor = 6;  // MDF_Setf: a factor of the file's rate
constexpr u32 kMdfGetiOn = 2;          // MDF_Geti (0x834ED0): whether the subsystem is on
constexpr u32 kMdfGetiCount = 3;       // MDF_Geti: how many subsystems
constexpr u32 kMdfGetiId = 4;          // MDF_Geti: its ID
constexpr u32 kMdfGetfRate = 1;        // MDF_Getf (0x834E60): its rate
constexpr u32 kMdfGetfBaseRate = 5;    // MDF_Getf: its file's rate

// The views the generators take (0x477FC0)
constexpr size_t kMaxViews = 4;               // the four viewports at most
constexpr u32 kViewSkippedFlag = 0x80;        // a viewport with this flag is not taken
constexpr u32 kViewToTextureFlags = 0x1800;   // a render view drawn to a texture (view flags 0xC1) is not taken

// The generator item's viewport mask (+0x1C): 0xFFFF from its constructor (0x4D06D0), which no
// command of the class changes (its vt+0x5C, the viewport visibility, is 0xBC68D0's nothing)
constexpr u32 kViewportMask = 0xFFFF;

// A step of the engine's 17-bit generator (DAT_00D91CC0) and its value
u32 lcg() { return Gear::rand17().step(); }

// A point through a matrix the way the generator does it, the game's row-vector form (rows: the
// axes, then the translation; ours are its columns): ((x R0 + y R1) + z R2) + T
Gear::Vec3 rowTransform(const Gear::Mat4& matrix, Gear::Vec3 point) {
    return {((point.x * matrix.m[0] + point.y * matrix.m[4]) + point.z * matrix.m[8]) + matrix.m[12],
            ((point.x * matrix.m[1] + point.y * matrix.m[5]) + point.z * matrix.m[9]) + matrix.m[13],
            ((point.x * matrix.m[2] + point.y * matrix.m[6]) + point.z * matrix.m[10]) + matrix.m[14]};
}

// 0x4B0A90: the inverse of an object matrix (its 3x3 by cofactors, identity when singular; the
// translation through it, negated)
Gear::Mat4 inverseAffine(const Gear::Mat4& world) {
    // The game's rows r_i = (w.m[i*4], w.m[i*4+1], w.m[i*4+2]); p = param_2 in 0x4B0A90
    // (here w is `world` and p is `source`)
    const f32* source = world.m;
    f32 cofactor00 = source[5] * source[10] - source[9] * source[6];  // local_14
    f32 cofactor10 = source[6] * source[8] - source[4] * source[10];  // local_58
    f32 cofactor20 = source[9] * source[4] - source[5] * source[8];   // local_18
    const f32 determinant = source[0] * cofactor00 + source[1] * cofactor10 + source[2] * cofactor20;
    f32 inverse3x3[kMatrix3Count];

    if (determinant == 0.0f) {
        inverse3x3[0] = 1;
        inverse3x3[1] = 0;
        inverse3x3[2] = 0;
        inverse3x3[3] = 0;
        inverse3x3[4] = 1;
        inverse3x3[5] = 0;
        inverse3x3[6] = 0;
        inverse3x3[7] = 0;
        inverse3x3[8] = 1;
    } else {
        const f32 reciprocal = 1.0f / determinant;
        inverse3x3[0] = cofactor00 * reciprocal;
        inverse3x3[1] = (source[2] * source[9] - source[1] * source[10]) * reciprocal;
        inverse3x3[2] = (source[1] * source[6] - source[2] * source[5]) * reciprocal;
        inverse3x3[3] = cofactor10 * reciprocal;
        inverse3x3[4] = (source[0] * source[10] - source[2] * source[8]) * reciprocal;
        inverse3x3[5] = (source[2] * source[4] - source[0] * source[6]) * reciprocal;
        inverse3x3[6] = cofactor20 * reciprocal;
        inverse3x3[7] = (source[1] * source[8] - source[0] * source[9]) * reciprocal;
        inverse3x3[8] = (source[0] * source[5] - source[1] * source[4]) * reciprocal;
    }

    Gear::Mat4 inverse;
    for (int i = 0; i < kAxisCount; i++) {
        for (int j = 0; j < kAxisCount; j++) {
            inverse.m[i * kMatrix4Stride + j] = inverse3x3[i * kAxisCount + j];
        }
    }

    const f32 tx = -source[12];
    const f32 ty = -source[13];
    const f32 tz = -source[14];

    inverse.m[12] = ty * inverse3x3[3] + tx * inverse3x3[0] + inverse3x3[6] * tz;
    inverse.m[13] = ty * inverse3x3[4] + tx * inverse3x3[1] + inverse3x3[7] * tz;
    inverse.m[14] = ty * inverse3x3[5] + tx * inverse3x3[2] + inverse3x3[8] * tz;

    return inverse;
}

// 0xC16810: whether the box is within `radius` of one of the points
bool boxNear(Gear::Vec3 boxMin, Gear::Vec3 boxMax, const std::vector<Gear::Vec3>& points, f32 radius) {
    for (const Gear::Vec3& point : points) {
        f32 distanceSquared = boxMin.x - point.x;
        distanceSquared = distanceSquared <= 0.0f ? 0.0f : distanceSquared * distanceSquared;

        if (const f32 gap = boxMin.y - point.y; 0.0f < gap) {
            distanceSquared = distanceSquared + gap * gap;
        }

        if (const f32 gap = boxMin.z - point.z; 0.0f < gap) {
            distanceSquared = distanceSquared + gap * gap;
        }

        if (const f32 gap = point.x - boxMax.x; 0.0f < gap) {
            distanceSquared = distanceSquared + gap * gap;
        }

        if (const f32 gap = point.y - boxMax.y; 0.0f < gap) {
            distanceSquared = distanceSquared + gap * gap;
        }

        if (const f32 gap = point.z - boxMax.z; 0.0f < gap) {
            distanceSquared = distanceSquared + gap * gap;
        }

        if (distanceSquared < radius * radius) return true;
    }

    return false;
}

f32 pointDistanceSquared(Gear::Vec3 from, Gear::Vec3 to) {
    const f32 dx = from.x - to.x;
    const f32 dy = from.y - to.y;
    const f32 dz = from.z - to.z;

    return (dy * dy + dx * dx) + dz * dz;
}

// 0xC153A0's parameters (the block 0xC16A30 builds at ebp-0xE8)
struct Spawn {
    std::vector<Gear::Vec3>* out;
    const std::vector<Gear::Vec3>* cameras;  // local space
    const std::vector<Gear::Vec3>* ahead;    // local space
    f32 rate, radius, innerRadius, dt;
};

// 0xC168F0: within the radius of a point ahead of a camera, and (with an inner radius) not within
// the inner radius of that camera
bool accept(Gear::Vec3 point, const Spawn& spawn) {
    const f32 inner = spawn.innerRadius;
    const f32 radiusSquared = spawn.radius * spawn.radius;
    if (inner == 0.0f) {
        for (const Gear::Vec3& aheadPoint : *spawn.ahead)
            if (pointDistanceSquared(point, aheadPoint) < radiusSquared) return true;

        return false;
    }

    for (size_t j = 0; j < spawn.cameras->size(); j++) {
        if (inner * inner <= pointDistanceSquared(point, (*spawn.cameras)[j]) &&
            pointDistanceSquared(point, (*spawn.ahead)[j]) < radiusSquared)
            return true;
    }

    return false;
}

// 0xC15420: a part's spawns this update, rate x area x dt of them (the fraction by chance), each at
// a point chosen by area on its triangles, kept when accept() takes it
void spawnOnPart(const ShapeSpriteGenFile::Part& part, const Spawn& spawn) {
    if (part.triangles.empty()) return;

    const f32 expected = (spawn.rate * part.area) * spawn.dt;
    const u32 chance = lcg();

    // The count truncated (fistp under round-toward-zero), the fraction against the draw
    const i32 whole = i32(expected);
    u32 count = u32(whole);
    if (f32(i32(chance)) * kRand17Scale < expected - f32(whole)) count++;

    const auto& triangles = part.triangles;
    const u32 last = u32(triangles.size());
    for (u32 k = 0; k < count; k++) {
        if (spawn.out->size() >= kOutCapacity) return;

        // The triangle chosen by area: a draw along the part's total area, found by binary search
        const f32 areaDraw = (f32(i32(lcg())) * part.area) * kRand17Scale;
        const ShapeSpriteGenFile::Triangle* triangle = &triangles[0];
        if (triangles[0].area <= areaDraw) {
            if (areaDraw < triangles[last - 1].start) {
                u32 high = last - 1, low = 0, middle = high >> 1;
                triangle = &triangles[middle];
                if (high != 0) {
                    do {
                        if (triangles[middle].start <= areaDraw) {
                            if (areaDraw <= triangles[middle].area + triangles[middle].start) break;
                            low = middle + 1;
                        } else {
                            high = middle - 1;
                        }

                        middle = (high + low) >> 1;
                        triangle = &triangles[middle];
                    } while (low < high);
                }
            } else {
                triangle = &triangles[last - 1];
            }
        }

        // A point inside the triangle, from two draws: the larger and the smaller weigh its corners
        const f32 drawA = f32(i32(lcg())) * kRand17Scale;
        const f32 drawB = f32(i32(lcg())) * kRand17Scale;
        const f32 big = drawA < drawB ? drawB : drawA;
        const f32 small = drawA < drawB ? drawA : drawB;
        const f32 weightA = 1.0f - big;
        const f32 weightB = big - small;
        const Gear::Vec3 point{(triangle->c.x * small + weightB * triangle->b.x) + triangle->a.x * weightA,
                               (triangle->c.y * small + triangle->b.y * weightB) + triangle->a.y * weightA,
                               (triangle->c.z * small + triangle->b.z * weightB) + triangle->a.z * weightA};

        if (accept(point, spawn)) spawn.out->push_back(point);
    }
}

// 0xC17360: the colour with its alpha faded by the distance to the nearest camera: whole within
// `nearDist`, (1 - (d - near) / (far - near))^2 out to `farDist`, none beyond
u32 fadedColor(u32 color, Gear::Vec3 point, const std::vector<Gear::Vec3>& cameras, f32 farDist, f32 nearDist) {
    f32 visibility = 0.0f;
    for (const Gear::Vec3& camera : cameras) {
        const f32 dy = point.y - camera.y;
        const f32 dx = point.x - camera.x;
        const f32 dz = point.z - camera.z;
        const f32 distance = std::sqrt((dy * dy + dx * dx) + dz * dz);

        if (nearDist > distance) {
            visibility = 1.0f;
            break;
        }

        if (farDist >= distance) {
            f32 falloff = 1.0f - (distance - nearDist) / (farDist - nearDist);
            falloff = falloff * falloff;
            if (visibility - falloff < 0.0f) visibility = falloff;
        }
    }

    const f32 alpha = f32(f64(color >> kAlphaShift)) * visibility;

    return (u32(i32(alpha)) << kAlphaShift) | (color & kColorRgbMask);
}

}  // namespace

// The generator

ShapeSpriteGen::ShapeSpriteGen(std::shared_ptr<const ShapeSpriteGenFile> file, Assets& assets)
    : file_(std::move(file)), assets_(assets) {
    for (const ShapeSpriteGenFile::Subsystem& subsystem : file_->subsystems) {
        State state;
        state.flags = subsystem.flags;
        state.rate = subsystem.rate;
        state.materialIndex = subsystem.materialIndex;
        states_.push_back(state);
    }
}

void ShapeSpriteGen::reset() {
    // 0xC152E0: +0xC = +8; flag 0x10 = flag 8
    for (size_t i = 0; i < states_.size(); i++) {
        State& state = states_[i];
        state.rate = file_->subsystems[i].rate;
        state.flags = (state.flags & Subsystem::kFlagOnAtReset) ? (state.flags | Subsystem::kFlagOn)
                                                                : (state.flags & ~Subsystem::kFlagOn);
    }
}

void ShapeSpriteGen::command(u32 parameter, u32 index, u32 bits) {
    // 0xC16270 (sets): a subsystem's parameter when it exists
    if (index >= states_.size()) return;

    State& state = states_[index];
    switch (parameter) {
        case kCommandRate:
            state.rate = std::bit_cast<f32>(bits);
            break;  // 0xC14F40, +0xC
        case kCommandRateFactor:
            state.rate = std::bit_cast<f32>(bits) * file_->subsystems[index].rate;
            break;  // +0xC = v * +8
        case kCommandOn:
            state.flags = bits ? (state.flags | Subsystem::kFlagOn) : (state.flags & ~Subsystem::kFlagOn);
            break;  // 0xC16220
        default:
            break;  // [the editor's parameters, which no native posts]
    }
}

bool ShapeSpriteGen::on(u32 index) const { return index < states_.size() && ((states_[index].flags >> 4) & 1); }
f32 ShapeSpriteGen::rate(u32 index) const { return index < states_.size() ? states_[index].rate : 0.0f; }
f32 ShapeSpriteGen::baseRate(u32 index) const { return index < states_.size() ? file_->subsystems[index].rate : 0.0f; }
u32 ShapeSpriteGen::id(u32 index) const { return index < states_.size() ? file_->subsystems[index].id : 0; }

const MaterialLayer* ShapeSpriteGen::material(u32 index, u32* mtaKey) const {
    // 0xC15740: the .mat's entry at the subsystem's index (none past its end), its first layer,
    // when that layer's class name is "GPUSprite" (_stricmp)
    auto list = file_->materialListKey ? assets_.materialList(file_->materialListKey) : nullptr;
    const u32 entry = states_[index].materialIndex;
    if (!list || entry >= list->size()) return nullptr;

    const u32 key = (*list)[entry];
    auto mta = key ? assets_.material(key) : nullptr;
    if (!mta || mta->layers.empty()) return nullptr;

    const MaterialLayer& layer = mta->layers[0];
    if (!layer.isClass("GPUSprite")) return nullptr;
    if (mtaKey) *mtaKey = key;

    return &layer;
}

void ShapeSpriteGen::update(const Gear::Mat4& world, u32 viewportMask, const std::vector<View>& views, f32 dt,
                            SpritePackManager& packs) {
    // 0xC16A30
    if (file_->version == 0) return;  // no shape (+0x2C)
    if (0.0f <= dt - kMaxDt) dt = kMaxDt;
    const Gear::Mat4 worldInverse = inverseAffine(world);  // 0x4B0A90
    if (views.empty()) return;

    // (kept between calls, with their storage: a call makes no list of its own)
    thread_local std::vector<Gear::Vec3> points, cameras, ahead;
    points.reserve(kOutCapacity);
    for (u32 i = 0; i < states_.size(); i++) {
        u32 mtaKey = 0;
        const MaterialLayer* layer = material(i, &mtaKey);
        if (!layer) continue;

        State& state = states_[i];
        if (!(state.flags & Subsystem::kFlagOn)) continue;

        const ShapeSpriteGenFile::Subsystem& subsystem = file_->subsystems[i];
        const MaterialLayer::GpuSprite& gpuSprite = layer->gpuSprite;

        // Each camera, and the point `ahead` along its sight, in the shape's space
        cameras.clear();
        ahead.clear();
        for (const View& view : views) {
            const Gear::Vec3 aheadPoint{view.eye.x + view.sight.x * subsystem.ahead,
                                        view.eye.y + view.sight.y * subsystem.ahead,
                                        view.eye.z + view.sight.z * subsystem.ahead};

            cameras.push_back(rowTransform(worldInverse, view.eye));
            ahead.push_back(rowTransform(worldInverse, aheadPoint));
        }

        // 0xC153A0: the points, from the parts whose box is near (when the shape's is)
        points.clear();
        const Spawn spawn{&points, &cameras, &ahead, state.rate, subsystem.radius, subsystem.innerRadius, dt};
        const ShapeSpriteGenFile& shape = *file_;
        if (boxNear(shape.min, shape.max, ahead, subsystem.radius))
            for (const ShapeSpriteGenFile::Part& part : shape.parts)
                if (boxNear(part.min, part.max, ahead, subsystem.radius)) spawnOnPart(part, spawn);

        const u32 count = u32(points.size());
        state.spawnedPerSecond = i32(f32(f64(count)) / dt);  // +0x68, truncated
        if (count == 0) continue;

        const bool subSprite = (gpuSprite.flags & GpuSpriteFlags::kSubSprite) &&
                               (i32(gpuSprite.subSprites[0]) > 1 || i32(gpuSprite.subSprites[1]) > 1);
        const f32 farDist = subsystem.ahead + subsystem.radius;
        const f32 nearDist = farDist - subsystem.fade * farDist;
        const f32 scale = Gear::Rand16x4::scale();
        const f32 spread[kAxisCount] = {(subsystem.positionOffsetMax.x - subsystem.positionOffsetMin.x) * scale,
                                        (subsystem.positionOffsetMax.y - subsystem.positionOffsetMin.y) * scale,
                                        (subsystem.positionOffsetMax.z - subsystem.positionOffsetMin.z) * scale};
        const f32 speedSpread[kAxisCount] = {(subsystem.initSpeedMax.x - subsystem.initSpeedMin.x) * scale,
                                             (subsystem.initSpeedMax.y - subsystem.initSpeedMin.y) * scale,
                                             (subsystem.initSpeedMax.z - subsystem.initSpeedMin.z) * scale};
        Gear::Rand16x4& lanes = Gear::rand16x4();
        Gear::RandomTable& table = Gear::randomTable();
        SpriteRecord batch[kBatch];

        for (u32 done = 0; done < count;) {
            const u32 batchCount = std::min(count - done, kBatch);
            for (u32 k = 0; k < batchCount; k++) {
                const Gear::Vec3 point = points[done + k];
                SpriteRecord& record = batch[k];
                record = SpriteRecord{};

                // The world position: ((x R0 + T) + y R1) + z R2, plus a random offset
                lanes.step();
                const f32 x = (point.x * world.m[0] + world.m[12]) + point.y * world.m[4] + point.z * world.m[8];
                const f32 y = (point.x * world.m[1] + world.m[13]) + point.y * world.m[5] + point.z * world.m[9];
                const f32 z = (point.x * world.m[2] + world.m[14]) + point.y * world.m[6] + point.z * world.m[10];

                record.position[0] = x + (f32(i32(lanes.state[0])) * spread[0] + subsystem.positionOffsetMin.x);
                record.position[1] = y + (f32(i32(lanes.state[1])) * spread[1] + subsystem.positionOffsetMin.y);
                record.position[2] = z + (f32(i32(lanes.state[2])) * spread[2] + subsystem.positionOffsetMin.z);
                lanes.step();
                record.speed[0] = f32(i32(lanes.state[0])) * speedSpread[0] + subsystem.initSpeedMin.x;
                record.speed[1] = f32(i32(lanes.state[1])) * speedSpread[1] + subsystem.initSpeedMin.y;
                record.speed[2] = f32(i32(lanes.state[2])) * speedSpread[2] + subsystem.initSpeedMin.z;

                // The life, scaled by the material's lifetime (the pack stores 1 / it)
                record.life =
                    ((subsystem.lifeMax - subsystem.lifeMin) * table.next() + subsystem.lifeMin) * gpuSprite.lifetime;
                record.symmetry[0] = (state.flags & Subsystem::kFlagRandomFlipX) && (lcg() & 1) ? -1 : 1;
                record.symmetry[1] = (state.flags & Subsystem::kFlagRandomFlipY) && (lcg() & 1) ? -1 : 1;
                record.scale[0] =
                    (subsystem.scaleMax[0] - subsystem.scaleMin[0]) * table.next() + subsystem.scaleMin[0];
                record.scale[1] =
                    (subsystem.scaleMax[1] - subsystem.scaleMin[1]) * table.next() + subsystem.scaleMin[1];
                record.color = fadedColor(subsystem.color, point, cameras, farDist, nearDist);
                record.rotation = (state.flags & Subsystem::kFlagRandomRotation)
                                      ? (f32(i32(lcg())) * kRand17Scale) * 2.0f - 1.0f
                                      : 0.0f;
                record.phase = (state.flags & Subsystem::kFlagRandomPhase) ? f32(i32(lcg())) * kRand17Scale : 0.0f;
                if (subSprite) {
                    const u32 col = lcg();
                    const u32 row = lcg();
                    record.subSprite[0] = u16(col % gpuSprite.subSprites[0]);
                    record.subSprite[1] = u16(row % gpuSprite.subSprites[1]);
                }

                // The item's first two rows, for the planar extrusions
                for (int axis = 0; axis < kAxisCount; axis++) {
                    record.direction1[axis] = world.m[axis];
                    record.direction2[axis] = world.m[4 + axis];
                }
            }

            packs.submit(batch, batchCount, mtaKey, gpuSprite, viewportMask);  // 0x498F30
            done += batchCount;
        }
    }
}

// The .ssg file's parser: the readers of its pieces, then the loader

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& reader) {
    Gear::Vec3 vector;
    vector.x = reader.readF32();
    vector.y = reader.readF32();
    vector.z = reader.readF32();

    return vector;
}

// 0xC15F50: one subsystem, over the defaults of 0xC150B0
Subsystem readSubsystem(LyN::Resource::Reader& reader, u32 version) {
    Subsystem subsystem;
    subsystem.materialIndex = reader.readU8();  // +4
    if (version != 0) {
        subsystem.rate = reader.readF32();    // +8 (and +0xC, the current rate)
        subsystem.radius = reader.readF32();  // +0x10
        if (version >= kVersionAhead) {
            subsystem.ahead = reader.readF32();  // +0x18
            subsystem.fade = reader.readF32();   // +0x1C
        }

        if (version >= kVersionFlagsAndRanges) {
            subsystem.flags = reader.readU32();               // +0
            subsystem.positionOffsetMin = readVec3(reader);   // "m_positionOffsetMin"
            subsystem.positionOffsetMax = readVec3(reader);   // "m_positionOffsetMax"
            subsystem.initSpeedMin = readVec3(reader);        // "m_initSpeedMin"
            subsystem.initSpeedMax = readVec3(reader);        // "m_initSpeedMax"
            subsystem.lifeMin = reader.readF32();             // +0x60
            subsystem.lifeMax = reader.readF32();             // +0x64
            subsystem.scaleMin[0] = reader.readF32();         // "m_scaleMin"
            subsystem.scaleMin[1] = reader.readF32();
            subsystem.scaleMax[0] = reader.readF32();         // "m_scaleMax"
            subsystem.scaleMax[1] = reader.readF32();
            subsystem.color = reader.readU32();               // +0x6C
        }

        if (version >= kVersionInnerRadius) subsystem.innerRadius = reader.readF32();  // +0x14
        if (version >= kVersionId) subsystem.id = reader.readU32();                    // +0x70
    }

    if (version < kVersionOnAtReset) subsystem.flags |= Subsystem::kFlagOnAtReset;

    return subsystem;
}

// 0xC15A50: a part's triangles, its area and its box
ShapeSpriteGenFile::Part readPart(LyN::Resource::Reader& reader) {
    ShapeSpriteGenFile::Part part;
    part.triangles.resize(reader.readU32());
    for (ShapeSpriteGenFile::Triangle& triangle : part.triangles) {
        triangle.a = readVec3(reader);
        triangle.b = readVec3(reader);
        triangle.c = readVec3(reader);
        triangle.area = reader.readF32();   // +0x24
        triangle.start = reader.readF32();  // +0x28
    }

    part.area = reader.readF32();  // +0xC
    part.min = readVec3(reader);   // +0x1C
    part.max = readVec3(reader);   // +0x28

    return part;
}

}  // namespace

ShapeSpriteGenFile parseShapeSpriteGen(const LyN::Resource::Resource& resource) {
    resource.expectTag("SSG");
    LyN::Resource::Reader reader(resource.data());

    // The modifier header (0x6ECC80): magic 0xC0DEC0DE, mu16_MDF_Version 4, mu32_Flags,
    // u16Type 0x56, mu16_ID and the prefab reference
    if (reader.readU32() != kModifierMagic) throw Gear::LoadError("SSG: no modifier header");
    if (reader.readU16() != kModifierVersion) throw Gear::LoadError("SSG: modifier header version");
    reader.skip(kModifierHeaderRest);

    // The visual item's block (u32 0x014E4235, u32 0xFFFF, u16 0x0103, u32 0 in every shipped
    // file; [I] its reader isn't traced, nothing here uses it)
    reader.skip(kVisualItemBlockSize);

    // 0xC15DF0
    ShapeSpriteGenFile file;
    file.version = reader.readU32();
    const size_t materialAt = reader.pos();
    file.materialListKey = resource.keyAt(materialAt, reader.readU32());  // 0xC16600, +0x14
    const u32 count = file.version < kVersionSubsystemList ? 1 : reader.readU32();
    for (u32 i = 0; i < count; i++) file.subsystems.push_back(readSubsystem(reader, file.version));
    if (file.version != 0) {
        const size_t referenceAt = reader.pos();
        file.shapeKey = resource.keyAt(referenceAt, reader.readU32());

        // 0xC15830: the parts, then the shape's box
        file.parts.resize(reader.readU32());
        for (ShapeSpriteGenFile::Part& part : file.parts) part = readPart(reader);
        file.min = readVec3(reader);  // +0x18
        file.max = readVec3(reader);  // +0x24
    }

    if (reader.remaining()) throw Gear::LoadError(Gear::format("SSG: %zu trailing bytes", reader.remaining()));

    return file;
}

std::vector<ShapeSpriteGen::View> generatorViews() {
    std::vector<ShapeSpriteGen::View> views;
    for (size_t i = 0; i < LyN::Camera::kViewCount && views.size() < kMaxViews; i++) {
        const LyN::Camera::View* view = LyN::Camera::view(i);
        if (!view || (view->flags & kViewSkippedFlag) || (view->flags & kViewToTextureFlags)) continue;

        // The camera object's matrix (our columns X, Y, Z, T): the render view's third row is its
        // Y, the sight, the fourth its translation
        const Gear::Mat4& matrix = view->matrix;
        views.push_back({{matrix.m[12], matrix.m[13], matrix.m[14]}, {matrix.m[4], matrix.m[5], matrix.m[6]}});
    }

    return views;
}

// The modifier

ShapeSpriteGenModifier::ShapeSpriteGenModifier(u32 fileKey, u32 objectKey, u32 headerFlags,
                                               std::shared_ptr<const ShapeSpriteGenFile> file)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), headerFlags_(headerFlags), file_(std::move(file)) {}

ShapeSpriteGenModifier::~ShapeSpriteGenModifier() {
    if (commands_ && generator_) commands_->forget(generator_.get());
}

std::unique_ptr<ShapeSpriteGenModifier> ShapeSpriteGenModifier::load(const LyN::BigFile::Library& library, u32 key,
                                                                     u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));

    const LyN::Resource::Resource resource(std::move(*bytes));
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(resource);

    return std::make_unique<ShapeSpriteGenModifier>(
        key, objectKey, header.flags, std::make_shared<const ShapeSpriteGenFile>(parseShapeSpriteGen(resource)));
}

std::unique_ptr<LyN::Objects::Modifier> ShapeSpriteGenModifier::copy() const {
    auto clone = std::make_unique<ShapeSpriteGenModifier>(fileKey(), objectKey(), headerFlags_, file_);
    clone->setId(id());

    return clone;
}

ShapeSpriteGen* ShapeSpriteGenModifier::generatorMake() const {
    // 0x76FFB0: the item (0x4D0790) and its K3D_ShapeSpriteGen (0xC15020) with the file's data
    if (!generator_ && owner()) generator_ = std::make_unique<ShapeSpriteGen>(file_, owner()->world().assets());

    return generator_.get();
}

void ShapeSpriteGenModifier::init() {
    // 0x76FE90
    appliedSet((headerFlags_ & kHeaderApply) != 0);    // 0x63EBC0: +0xC bit 2 from the header's bit 0
    renderedSet((headerFlags_ & kHeaderRender) != 0);  // and bit 8 from its bit 2
    const LyN::Objects::GameObject* object = owner();
    ShapeSpriteGen* spriteGenerator = generatorMake();
    if (!object || !spriteGenerator) return;

    registered_ = (object->control & LyN::Objects::GameObject::kControlApplied) && applied();
    spriteGenerator->reset();  // the item's visual's vt+0xC (0xC152E0)
}

void ShapeSpriteGenModifier::renderUpdate(f32 dt) {
    if (!registered_ || !generator_) return;

    LyN::Objects::GameObject* object = owner();
    generator_->update(object->matrix, kViewportMask, generatorViews(), dt, object->world().spritePacks());
}

void ShapeSpriteGenModifier::post(u32 parameter, u32 index, u32 bits) {
    // The render command list's message 0x100C01 to the visual (0xB60BA0), run at the render's
    // next start (0xB60CF0 -> vt+4, 0xC16270)
    ShapeSpriteGen* spriteGenerator = generatorMake();
    if (!spriteGenerator) return;

    commands_ = &owner()->world().matAnimCommands();
    commands_->postWords(
        spriteGenerator,
        [](void* target, u32 commandParameter, u32 commandIndex, u32 commandBits) {
            static_cast<ShapeSpriteGen*>(target)->command(commandParameter, commandIndex, commandBits);
        },
        spriteGenerator, parameter, index, bits);
}

void ShapeSpriteGenModifier::seti(u64 key, i64 value) {
    // 0x835000
    if ((key & kMdfParameterMask) == kMdfSetiOn)
        post(kCommandOn, u32(key >> kMdfIndexShift), value != 0 ? 1u : 0u);  // 0xC16680
}

void ShapeSpriteGenModifier::setf(u64 key, f32 value) {
    // 0x834F70
    const u32 parameter = u32(key & kMdfParameterMask);
    if (parameter == kMdfSetfRate)
        post(kCommandRate, u32(key >> kMdfIndexShift), std::bit_cast<u32>(value));  // 0xC166D0
    else if (parameter == kMdfSetfRateFactor)
        post(kCommandRateFactor, u32(key >> kMdfIndexShift), std::bit_cast<u32>(value));  // 0xC16730
}

i64 ShapeSpriteGenModifier::geti(u64 key) const {
    // 0x834ED0 (the item made first, 0x770060)
    const ShapeSpriteGen* spriteGenerator = generatorMake();
    if (!spriteGenerator) return 0;

    const u32 index = u32(key >> kMdfIndexShift);
    switch (key & kMdfParameterMask) {
        case kMdfGetiOn:
            return spriteGenerator->on(index) ? 1 : 0;  // 0xC15700
        case kMdfGetiCount:
            return spriteGenerator->subsystemCount();  // +0x34
        case kMdfGetiId:
            return spriteGenerator->id(index);  // 0xC15810
        default:
            return 0;
    }
}

f32 ShapeSpriteGenModifier::getf(u64 key) const {
    // 0x834E60 (the item made first)
    const ShapeSpriteGen* spriteGenerator = generatorMake();
    if (!spriteGenerator) return 0.0f;

    const u32 index = u32(key >> kMdfIndexShift);
    switch (key & kMdfParameterMask) {
        case kMdfGetfRate:
            return spriteGenerator->rate(index);  // 0xC157D0
        case kMdfGetfBaseRate:
            return spriteGenerator->baseRate(index);  // 0xC157F0
        default:
            return 0.0f;
    }
}

}  // namespace LyN::K3D
