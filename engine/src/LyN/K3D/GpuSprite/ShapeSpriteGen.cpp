#include "K3D/GpuSprite/ShapeSpriteGen.h"

#include <algorithm>
#include <bit>

#include "Gear/Math/Random.h"
#include "K3D/GpuSprite/SpritePack.h"
#include "K3D/Scene.h"
#include "Camera/View.h"
#include "Objects/GameObject.h"
#include "Objects/modifier_header.h"
#include "World/Objects.h"

// ShapeSpriteGen (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   shape_sprite_gen.cpp               (no class of its own)
//   shape_sprite_gen_file.cpp          (no class of its own)
//   shape_sprite_gen_modifier.cpp      (no class of its own)

namespace LyN::K3D {

namespace {

constexpr u32 kOutCapacity = 1000;  // 0xC16A30's buffer of points per subsystem (+0xE0 = 0x3E8)
constexpr u32 kBatch = 100;         // the sprites built and handed on at a time
constexpr f32 kMaxDt = 0.05f;       // DAT_00C69AC0
const f32 kRand17Scale = std::bit_cast<f32>(0x37000040u);  // DAT_00C6CE10, 1 / 131072

// A step of the engine's 17-bit generator (DAT_00D91CC0) and its value
u32 lcg() { return Gear::rand17().step(); }

// A point through a matrix the way the generator does it, the game's row-vector form (rows: the
// axes, then the translation; ours are its columns): ((x R0 + y R1) + z R2) + T
Gear::Vec3 rowTransform(const Gear::Mat4& m, Gear::Vec3 p) {
    return {((p.x * m.m[0] + p.y * m.m[4]) + p.z * m.m[8]) + m.m[12],
            ((p.x * m.m[1] + p.y * m.m[5]) + p.z * m.m[9]) + m.m[13],
            ((p.x * m.m[2] + p.y * m.m[6]) + p.z * m.m[10]) + m.m[14]};
}

// 0x4B0A90: the inverse of an object matrix (its 3x3 by cofactors, identity when singular; the
// translation through it, negated)
Gear::Mat4 inverseAffine(const Gear::Mat4& w) {
    // The game's rows r_i = (w.m[i*4], w.m[i*4+1], w.m[i*4+2]); p = param_2 in 0x4B0A90
    const f32* p = w.m;
    f32 c00 = p[5] * p[10] - p[9] * p[6];   // local_14
    f32 c10 = p[6] * p[8] - p[4] * p[10];   // local_58
    f32 c20 = p[9] * p[4] - p[5] * p[8];    // local_18
    const f32 det = p[0] * c00 + p[1] * c10 + p[2] * c20;
    f32 r[9];

    if (det == 0.0f) {
        r[0] = 1, r[1] = 0, r[2] = 0, r[3] = 0, r[4] = 1, r[5] = 0, r[6] = 0, r[7] = 0, r[8] = 1;
    } else {
        const f32 k = 1.0f / det;
        r[0] = c00 * k;
        r[1] = (p[2] * p[9] - p[1] * p[10]) * k;
        r[2] = (p[1] * p[6] - p[2] * p[5]) * k;
        r[3] = c10 * k;
        r[4] = (p[0] * p[10] - p[2] * p[8]) * k;
        r[5] = (p[2] * p[4] - p[0] * p[6]) * k;
        r[6] = c20 * k;
        r[7] = (p[1] * p[8] - p[0] * p[9]) * k;
        r[8] = (p[0] * p[5] - p[1] * p[4]) * k;
    }

    Gear::Mat4 out;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) out.m[i * 4 + j] = r[i * 3 + j];
    const f32 tx = -p[12], ty = -p[13], tz = -p[14];
    out.m[12] = ty * r[3] + tx * r[0] + r[6] * tz;
    out.m[13] = ty * r[4] + tx * r[1] + r[7] * tz;
    out.m[14] = ty * r[5] + tx * r[2] + r[8] * tz;

    return out;
}

// 0xC16810: whether the box is within `radius` of one of the points
bool boxNear(Gear::Vec3 lo, Gear::Vec3 hi, const std::vector<Gear::Vec3>& points, f32 radius) {
    for (const Gear::Vec3& p : points) {
        f32 d = lo.x - p.x;
        d = d <= 0.0f ? 0.0f : d * d;
        if (const f32 e = lo.y - p.y; 0.0f < e) d = d + e * e;
        if (const f32 e = lo.z - p.z; 0.0f < e) d = d + e * e;
        if (const f32 e = p.x - hi.x; 0.0f < e) d = d + e * e;
        if (const f32 e = p.y - hi.y; 0.0f < e) d = d + e * e;
        if (const f32 e = p.z - hi.z; 0.0f < e) d = d + e * e;
        if (d < radius * radius) return true;
    }

    return false;
}

f32 dist2(Gear::Vec3 a, Gear::Vec3 b) {
    const f32 dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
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
bool accept(Gear::Vec3 p, const Spawn& s) {
    const f32 inner = s.innerRadius;
    const f32 r2 = s.radius * s.radius;
    if (inner == 0.0f) {
        for (const Gear::Vec3& a : *s.ahead)
            if (dist2(p, a) < r2) return true;
        return false;
    }

    for (size_t j = 0; j < s.cameras->size(); j++)
        if (inner * inner <= dist2(p, (*s.cameras)[j]) && dist2(p, (*s.ahead)[j]) < r2) return true;
    return false;
}

// 0xC15420: a part's spawns this update, rate x area x dt of them (the fraction by chance), each at
// a point chosen by area on its triangles, kept when accept() takes it
void spawnOnPart(const ShapeSpriteGenFile::Part& part, const Spawn& s) {
    if (part.triangles.empty()) return;
    const f32 n = (s.rate * part.area) * s.dt;
    const u32 chance = lcg();

    // The count truncated (fistp under round-toward-zero), the fraction against the draw
    const i32 whole = i32(n);
    u32 count = u32(whole);
    if (f32(i32(chance)) * kRand17Scale < n - f32(whole)) count++;
    const auto& tris = part.triangles;
    const u32 last = u32(tris.size());
    for (u32 k = 0; k < count; k++) {
        if (s.out->size() >= kOutCapacity) return;
        const f32 t = (f32(i32(lcg())) * part.area) * kRand17Scale;
        const ShapeSpriteGenFile::Triangle* tri = &tris[0];
        if (tris[0].area <= t) {
            if (t < tris[last - 1].start) {
                u32 hi = last - 1, lo = 0, mid = hi >> 1;
                tri = &tris[mid];
                if (hi != 0) {
                    do {
                        if (tris[mid].start <= t) {
                            if (t <= tris[mid].area + tris[mid].start) break;
                            lo = mid + 1;
                        } else {
                            hi = mid - 1;
                        }

                        mid = (hi + lo) >> 1;
                        tri = &tris[mid];
                    } while (lo < hi);
                }
            } else {
                tri = &tris[last - 1];
            }
        }

        const f32 a = f32(i32(lcg())) * kRand17Scale;
        const f32 b = f32(i32(lcg())) * kRand17Scale;
        const f32 big = a < b ? b : a, small = a < b ? a : b;
        const f32 wa = 1.0f - big, wb = big - small;
        const Gear::Vec3 p{(tri->c.x * small + wb * tri->b.x) + tri->a.x * wa,
                           (tri->c.y * small + tri->b.y * wb) + tri->a.y * wa,
                           (tri->c.z * small + tri->b.z * wb) + tri->a.z * wa};

        if (accept(p, s)) s.out->push_back(p);
    }
}

// 0xC17360: the colour with its alpha faded by the distance to the nearest camera: whole within
// `nearDist`, (1 - (d - near) / (far - near))^2 out to `farDist`, none beyond
u32 fadedColor(u32 color, Gear::Vec3 p, const std::vector<Gear::Vec3>& cameras, f32 farDist, f32 nearDist) {
    f32 f = 0.0f;
    for (const Gear::Vec3& c : cameras) {
        const f32 dy = p.y - c.y, dx = p.x - c.x, dz = p.z - c.z;
        const f32 d = std::sqrt((dy * dy + dx * dx) + dz * dz);
        if (nearDist > d) {
            f = 1.0f;
            break;
        }

        if (farDist >= d) {
            f32 t = 1.0f - (d - nearDist) / (farDist - nearDist);
            t = t * t;
            if (f - t < 0.0f) f = t;
        }
    }

    const f32 alpha = f32(f64(color >> 24)) * f;
    return (u32(i32(alpha)) << 24) | (color & 0xFFFFFF);
}

}  // namespace

ShapeSpriteGen::ShapeSpriteGen(std::shared_ptr<const ShapeSpriteGenFile> file, Assets& assets)
    : file_(std::move(file)), assets_(assets) {
    for (const ShapeSpriteGenFile::Subsystem& s : file_->subsystems) {
        State st;
        st.flags = s.flags;
        st.rate = s.rate;
        st.materialIndex = s.materialIndex;
        states_.push_back(st);
    }
}

void ShapeSpriteGen::reset() {
    // 0xC152E0: +0xC = +8; flag 0x10 = flag 8
    for (size_t i = 0; i < states_.size(); i++) {
        State& s = states_[i];
        s.rate = file_->subsystems[i].rate;
        s.flags = (s.flags & 8) ? (s.flags | 0x10) : (s.flags & ~0x10u);
    }
}

void ShapeSpriteGen::command(u32 parameter, u32 index, u32 bits) {
    // 0xC16270 (sets): a subsystem's parameter when it exists
    if (index >= states_.size()) return;
    State& s = states_[index];
    switch (parameter) {
        case 3:
            s.rate = std::bit_cast<f32>(bits);
            break;                                    // 0xC14F40, +0xC
        case 5:
            s.rate = std::bit_cast<f32>(bits) * file_->subsystems[index].rate;
            break;   // +0xC = v * +8
        case 0x1A:
            s.flags = bits ? (s.flags | 0x10) : (s.flags & ~0x10u);
            break;          // 0xC16220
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
    const Gear::Mat4 inv = inverseAffine(world);  // 0x4B0A90
    if (views.empty()) return;

    // (kept between calls, with their storage: a call makes no list of its own)
    thread_local std::vector<Gear::Vec3> points, cameras, ahead;
    points.reserve(kOutCapacity);
    for (u32 i = 0; i < states_.size(); i++) {
        u32 mtaKey = 0;
        const MaterialLayer* layer = material(i, &mtaKey);
        if (!layer) continue;
        State& st = states_[i];
        if (!(st.flags & 0x10)) continue;
        const ShapeSpriteGenFile::Subsystem& sub = file_->subsystems[i];
        const MaterialLayer::GpuSprite& mat = layer->gpuSprite;

        // Each camera, and the point `ahead` along its sight, in the shape's space
        cameras.clear();
        ahead.clear();
        for (const View& v : views) {
            const Gear::Vec3 a{v.eye.x + v.sight.x * sub.ahead, v.eye.y + v.sight.y * sub.ahead,
                               v.eye.z + v.sight.z * sub.ahead};
            cameras.push_back(rowTransform(inv, v.eye));
            ahead.push_back(rowTransform(inv, a));
        }

        // 0xC153A0: the points, from the parts whose box is near (when the shape's is)
        points.clear();
        const Spawn spawn{&points, &cameras, &ahead, st.rate, sub.radius, sub.innerRadius, dt};
        const ShapeSpriteGenFile& f = *file_;
        if (boxNear(f.min, f.max, ahead, sub.radius))
            for (const ShapeSpriteGenFile::Part& part : f.parts)
                if (boxNear(part.min, part.max, ahead, sub.radius)) spawnOnPart(part, spawn);
        const u32 count = u32(points.size());
        st.spawnedPerSecond = i32(f32(f64(count)) / dt);  // +0x68, truncated
        if (count == 0) continue;
        const bool subSprite =
            (mat.flags & GpuSpriteFlags::kSubSprite) && (i32(mat.subSprites[0]) > 1 || i32(mat.subSprites[1]) > 1);
        const f32 farDist = sub.ahead + sub.radius;
        const f32 nearDist = farDist - sub.fade * farDist;
        const f32 scale = Gear::Rand16x4::scale();
        const f32 spread[3] = {(sub.positionOffsetMax.x - sub.positionOffsetMin.x) * scale,
                               (sub.positionOffsetMax.y - sub.positionOffsetMin.y) * scale,
                               (sub.positionOffsetMax.z - sub.positionOffsetMin.z) * scale};
        const f32 speedSpread[3] = {(sub.initSpeedMax.x - sub.initSpeedMin.x) * scale,
                                    (sub.initSpeedMax.y - sub.initSpeedMin.y) * scale,
                                    (sub.initSpeedMax.z - sub.initSpeedMin.z) * scale};
        Gear::Rand16x4& lanes = Gear::rand16x4();
        Gear::RandomTable& table = Gear::randomTable();
        SpriteRecord batch[kBatch];

        for (u32 done = 0; done < count;) {
            const u32 n = std::min(count - done, kBatch);
            for (u32 k = 0; k < n; k++) {
                const Gear::Vec3 p = points[done + k];
                SpriteRecord& r = batch[k];
                r = SpriteRecord{};

                // The world position: ((x R0 + T) + y R1) + z R2, plus a random offset
                lanes.step();
                const f32 x = (p.x * world.m[0] + world.m[12]) + p.y * world.m[4] + p.z * world.m[8];
                const f32 y = (p.x * world.m[1] + world.m[13]) + p.y * world.m[5] + p.z * world.m[9];
                const f32 z = (p.x * world.m[2] + world.m[14]) + p.y * world.m[6] + p.z * world.m[10];

                r.position[0] = x + (f32(i32(lanes.state[0])) * spread[0] + sub.positionOffsetMin.x);
                r.position[1] = y + (f32(i32(lanes.state[1])) * spread[1] + sub.positionOffsetMin.y);
                r.position[2] = z + (f32(i32(lanes.state[2])) * spread[2] + sub.positionOffsetMin.z);
                lanes.step();
                r.speed[0] = f32(i32(lanes.state[0])) * speedSpread[0] + sub.initSpeedMin.x;
                r.speed[1] = f32(i32(lanes.state[1])) * speedSpread[1] + sub.initSpeedMin.y;
                r.speed[2] = f32(i32(lanes.state[2])) * speedSpread[2] + sub.initSpeedMin.z;

                // The life, scaled by the material's lifetime (the pack stores 1 / it)
                r.life = ((sub.lifeMax - sub.lifeMin) * table.next() + sub.lifeMin) * mat.lifetime;
                r.symmetry[0] = (st.flags & 1) && (lcg() & 1) ? -1 : 1;
                r.symmetry[1] = (st.flags & 2) && (lcg() & 1) ? -1 : 1;
                r.scale[0] = (sub.scaleMax[0] - sub.scaleMin[0]) * table.next() + sub.scaleMin[0];
                r.scale[1] = (sub.scaleMax[1] - sub.scaleMin[1]) * table.next() + sub.scaleMin[1];
                r.color = fadedColor(sub.color, p, cameras, farDist, nearDist);
                r.rotation = (st.flags & 3) ? (f32(i32(lcg())) * kRand17Scale) * 2.0f - 1.0f : 0.0f;
                r.phase = (st.flags & 4) ? f32(i32(lcg())) * kRand17Scale : 0.0f;
                if (subSprite) {
                    const u32 col = lcg();
                    const u32 row = lcg();
                    r.subSprite[0] = u16(col % mat.subSprites[0]);
                    r.subSprite[1] = u16(row % mat.subSprites[1]);
                }

                // The item's first two rows, for the planar extrusions
                for (int c = 0; c < 3; c++) {
                    r.direction1[c] = world.m[c];
                    r.direction2[c] = world.m[4 + c];
                }
            }

            packs.submit(batch, n, mtaKey, mat, viewportMask);  // 0x498F30
            done += n;
        }
    }
}

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& r) {
    Gear::Vec3 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();

    return v;
}

// 0xC15F50: one subsystem, over the defaults of 0xC150B0
ShapeSpriteGenFile::Subsystem readSubsystem(LyN::Resource::Reader& r, u32 version) {
    ShapeSpriteGenFile::Subsystem s;
    s.materialIndex = r.readU8();  // +4
    if (version != 0) {
        s.rate = r.readF32();    // +8 (and +0xC, the current rate)
        s.radius = r.readF32();  // +0x10
        if (version > 2) {
            s.ahead = r.readF32();  // +0x18
            s.fade = r.readF32();   // +0x1C
        }

        if (version > 1) {
            s.flags = r.readU32();                 // +0
            s.positionOffsetMin = readVec3(r);     // "m_positionOffsetMin"
            s.positionOffsetMax = readVec3(r);     // "m_positionOffsetMax"
            s.initSpeedMin = readVec3(r);          // "m_initSpeedMin"
            s.initSpeedMax = readVec3(r);          // "m_initSpeedMax"
            s.lifeMin = r.readF32();               // +0x60
            s.lifeMax = r.readF32();               // +0x64
            s.scaleMin[0] = r.readF32();           // "m_scaleMin"
            s.scaleMin[1] = r.readF32();
            s.scaleMax[0] = r.readF32();           // "m_scaleMax"
            s.scaleMax[1] = r.readF32();
            s.color = r.readU32();                 // +0x6C
        }

        if (version > 4) s.innerRadius = r.readF32();  // +0x14
        if (version > 6) s.id = r.readU32();           // +0x70
    }

    if (version < 6) s.flags |= 8;
    return s;
}

// 0xC15A50: a part's triangles, its area and its box
ShapeSpriteGenFile::Part readPart(LyN::Resource::Reader& r) {
    ShapeSpriteGenFile::Part p;
    p.triangles.resize(r.readU32());
    for (ShapeSpriteGenFile::Triangle& t : p.triangles) {
        t.a = readVec3(r);
        t.b = readVec3(r);
        t.c = readVec3(r);
        t.area = r.readF32();   // +0x24
        t.start = r.readF32();  // +0x28
    }

    p.area = r.readF32();  // +0xC
    p.min = readVec3(r);   // +0x1C
    p.max = readVec3(r);   // +0x28
    return p;
}

}  // namespace

ShapeSpriteGenFile parseShapeSpriteGen(const LyN::Resource::Resource& resource) {
    resource.expectTag("SSG");
    LyN::Resource::Reader r(resource.data());

    // The modifier header (0x6ECC80): magic 0xC0DEC0DE, mu16_MDF_Version 4, mu32_Flags,
    // u16Type 0x56, mu16_ID and the prefab reference
    if (r.readU32() != 0xC0DEC0DEu) throw Gear::LoadError("SSG: no modifier header");
    if (r.readU16() != 4) throw Gear::LoadError("SSG: modifier header version");
    r.skip(4 + 2 + 2 + 4);

    // The visual item's block (u32 0x014E4235, u32 0xFFFF, u16 0x0103, u32 0 in every shipped
    // file; [I] its reader isn't traced, nothing here uses it)
    r.skip(14);

    // 0xC15DF0
    ShapeSpriteGenFile f;
    f.version = r.readU32();
    const size_t materialAt = r.pos();
    f.materialListKey = resource.keyAt(materialAt, r.readU32());  // 0xC16600, +0x14
    const u32 count = f.version < 4 ? 1 : r.readU32();
    for (u32 i = 0; i < count; i++) f.subsystems.push_back(readSubsystem(r, f.version));
    if (f.version != 0) {
        f.shapeKey = resource.keyAt(r.pos(), r.readU32());

        // 0xC15830: the parts, then the shape's box
        f.parts.resize(r.readU32());
        for (ShapeSpriteGenFile::Part& p : f.parts) p = readPart(r);
        f.min = readVec3(r);  // +0x18
        f.max = readVec3(r);  // +0x24
    }

    if (r.remaining()) throw Gear::LoadError(Gear::format("SSG: %zu trailing bytes", r.remaining()));
    return f;
}

namespace {
// The generator item's viewport mask (+0x1C): 0xFFFF from its constructor (0x4D06D0), which no
// command of the class changes (its vt+0x5C, the viewport visibility, is 0xBC68D0's nothing)
constexpr u32 kViewportMask = 0xFFFF;
}  // namespace

std::vector<ShapeSpriteGen::View> generatorViews() {
    std::vector<ShapeSpriteGen::View> views;
    for (size_t i = 0; i < LyN::Camera::kViewCount && views.size() < 4; i++) {
        const LyN::Camera::View* v = LyN::Camera::view(i);
        if (!v || (v->flags & 0x80) || (v->flags & 0x1800)) continue;

        // The camera object's matrix (our columns X, Y, Z, T): the render view's third row is its
        // Y, the sight, the fourth its translation
        const Gear::Mat4& m = v->matrix;
        views.push_back({{m.m[12], m.m[13], m.m[14]}, {m.m[4], m.m[5], m.m[6]}});
    }

    return views;
}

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
    const LyN::Resource::Resource r(std::move(*bytes));
    const LyN::Objects::ModifierHeader header = LyN::Objects::readModifierHeader(r);

    return std::make_unique<ShapeSpriteGenModifier>(key, objectKey, header.flags,
                                                    std::make_shared<const ShapeSpriteGenFile>(parseShapeSpriteGen(r)));
}

std::unique_ptr<LyN::Objects::Modifier> ShapeSpriteGenModifier::copy() const {
    auto m = std::make_unique<ShapeSpriteGenModifier>(fileKey(), objectKey(), headerFlags_, file_);
    m->setId(id());
    return m;
}

ShapeSpriteGen* ShapeSpriteGenModifier::generatorMake() const {
    // 0x76FFB0: the item (0x4D0790) and its K3D_ShapeSpriteGen (0xC15020) with the file's data
    if (!generator_ && owner()) generator_ = std::make_unique<ShapeSpriteGen>(file_, owner()->world().assets());
    return generator_.get();
}

void ShapeSpriteGenModifier::init() {
    // 0x76FE90
    appliedSet((headerFlags_ & 1) != 0);   // 0x63EBC0: +0xC bit 2 from the header's bit 0
    renderedSet((headerFlags_ & 4) != 0);  // and bit 8 from its bit 2
    const LyN::Objects::GameObject* o = owner();
    ShapeSpriteGen* g = generatorMake();
    if (!o || !g) return;
    registered_ = (o->control & LyN::Objects::GameObject::kControlApplied) && applied();
    g->reset();  // the item's visual's vt+0xC (0xC152E0)
}

void ShapeSpriteGenModifier::renderUpdate(f32 dt) {
    if (!registered_ || !generator_) return;
    LyN::Objects::GameObject* o = owner();
    generator_->update(o->matrix, kViewportMask, generatorViews(), dt, o->world().spritePacks());
}

void ShapeSpriteGenModifier::post(u32 parameter, u32 index, u32 bits) {
    // The render command list's message 0x100C01 to the visual (0xB60BA0), run at the render's
    // next start (0xB60CF0 -> vt+4, 0xC16270)
    ShapeSpriteGen* g = generatorMake();
    if (!g) return;
    commands_ = &owner()->world().matAnimCommands();
    commands_->postWords(
        g, [](void* generator, u32 p, u32 i, u32 b) { static_cast<ShapeSpriteGen*>(generator)->command(p, i, b); }, g,
        parameter, index, bits);
}

void ShapeSpriteGenModifier::seti(u64 key, i64 value) {
    // 0x835000
    if ((key & 0xFFFF) == 2) post(0x1A, u32(key >> 16), value != 0 ? 1u : 0u);  // 0xC16680
}

void ShapeSpriteGenModifier::setf(u64 key, f32 value) {
    // 0x834F70
    const u32 param = u32(key & 0xFFFF);
    if (param == 1)
        post(3, u32(key >> 16), std::bit_cast<u32>(value));       // 0xC166D0
    else if (param == 6)
        post(5, u32(key >> 16), std::bit_cast<u32>(value));  // 0xC16730
}

i64 ShapeSpriteGenModifier::geti(u64 key) const {
    // 0x834ED0 (the item made first, 0x770060)
    const ShapeSpriteGen* g = generatorMake();
    if (!g) return 0;
    const u32 index = u32(key >> 16);
    switch (key & 0xFFFF) {
        case 2:
            return g->on(index) ? 1 : 0;  // 0xC15700
        case 3:
            return g->subsystemCount();   // +0x34
        case 4:
            return g->id(index);          // 0xC15810
        default:
            return 0;
    }
}

f32 ShapeSpriteGenModifier::getf(u64 key) const {
    // 0x834E60 (the item made first)
    const ShapeSpriteGen* g = generatorMake();
    if (!g) return 0.0f;
    const u32 index = u32(key >> 16);
    switch (key & 0xFFFF) {
        case 1:
            return g->rate(index);      // 0xC157D0
        case 5:
            return g->baseRate(index);  // 0xC157F0
        default:
            return 0.0f;
    }
}

}  // namespace LyN::K3D
