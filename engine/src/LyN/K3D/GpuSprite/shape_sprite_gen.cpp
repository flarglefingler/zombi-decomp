#include "K3D/GpuSprite/shape_sprite_gen.h"

#include <algorithm>
#include <bit>

#include "Gear/Math/Random.h"
#include "K3D/GpuSprite/sprite_pack_manager.h"
#include "K3D/Scene.h"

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

}  // namespace LyN::K3D
