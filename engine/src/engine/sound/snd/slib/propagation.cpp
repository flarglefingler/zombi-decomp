#include "snd/slib/propagation.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "abi/navigation.h"
#include "abi/physics.h"
#include "core/log.h"
#include "snd/slib/volume.h"

namespace snd {
namespace {

u32 word(std::span<const u8> d, size_t at) {
    u32 v = 0;
    std::memcpy(&v, d.data() + at, sizeof v);
    return v;
}
f32 real(std::span<const u8> d, size_t at) {
    f32 v = 0;
    std::memcpy(&v, d.data() + at, sizeof v);
    return v;
}
u32 blend(u32 a, u32 b, f32 t) {
    return u32(std::clamp(roundAway(f32(a) + (f32(b) - f32(a)) * t), 0, 20000));
}

}  // namespace

Propagation::Config Propagation::parse(std::span<const u8> d) {
    // SPO_ v2, loader 0x5F1280. The file is read into the resource at +0x10, then 0x5D0040
    // copies +0x10..+0xA3 into the propagation object +8..+0x9B. Thus object +N is data
    // +(N-4). The loader reads each angle's cutoff before its angle (0x5F1280) and stores
    // them in the opposite order at object +0x6C..+0x80.
    if (d.size() < 0x98 || word(d, 0) != 2) throw core::LoadError("propagation SPO_ v2 expected");
    Config c;
    c.layer = word(d, 4);                     // object +8: sound nav layer 7
    c.probeInterval = real(d, 0x0C);          // +0x10
    c.maxDistance = real(d, 0x10);            // +0x14
    c.blendStart = real(d, 0x14);             // +0x18
    c.sampleSpacing = real(d, 0x18);          // +0x1C
    c.pathWeight = real(d, 0x24);             // +0x28
    c.offset = real(d, 0x28);                 // +0x2C
    c.twoPathRatio = real(d, 0x2C);           // +0x30
    c.turnMin = real(d, 0x30);                // +0x34
    c.turnHard = real(d, 0x34);               // +0x38
    c.turnLimit = word(d, 0x38);              // +0x3C
    c.smoothing = real(d, 0x3C);             // +0x40
    for (u32 i = 0; i < 10; i++) c.linkCutoffs[i] = word(d, 0x40 + i * 4);
    c.angle1 = real(d, 0x6C);                 // loaded object +0x6C
    c.angleCutoff1 = word(d, 0x68);           // loaded object +0x70
    c.angle2 = real(d, 0x74);
    c.angleCutoff2 = word(d, 0x70);
    c.angle3 = real(d, 0x7C);
    c.angleCutoff3 = word(d, 0x78);
    c.noPathCutoff = word(d, 0x80);           // +0x84
    c.keyedGrace = real(d, 0x90);             // +0x94 (5 s)
    c.keyedGraceMax = word(d, 0x94);          // +0x98 (10)
    return c;
}

bool Propagation::rayBlocked(core::Vec3 from, core::Vec3 to) const {
    if (!physics_) return false;
    auto* ray = physics_->zd_RayNew();
    auto* params = physics_->zd_QueryParamsNew();
    const core::Vec3 delta = to - from;
    ray->zd_Set(&from, &delta);
    // 0x5CF860: reset, any-mask 0x10/0, both faces, world 0, context 2, maxHits 1.
    params->zd_Reset();
    params->zd_QueryMaskSet(0x10, 0);
    params->zd_QueryFlagsAdd(0x80);
    ray->zd_Commit();
    params->zd_Commit();
    auto* result = physics_->zd_CastRayWorld(2, physics_->zd_WorldGet(0), ray, 1, params);
    physics_->zd_QueriesRun(2);  // 0x5CD421, after queued propagation rays
    const bool blocked = result && result->zd_CountGet() != 0;  // 0x5CE674: hit count only
    if (std::getenv("ZD_PROP_TRACE")) {
        if (blocked) {
            const physics::zd_CastHit* hit = result->zd_HitGet(0);
            LOG_INFO("prop ray %.3f %.3f %.3f -> %.3f %.3f %.3f hit %.3f %.3f %.3f",
                     from.x, from.y, from.z, to.x, to.y, to.z,
                     hit->position.x, hit->position.y, hit->position.z);
        } else {
            LOG_INFO("prop ray %.3f %.3f %.3f -> %.3f %.3f %.3f clear",
                     from.x, from.y, from.z, to.x, to.y, to.z);
        }
    }
    if (result) physics_->zd_ResultRelease(result);
    physics_->zd_QueryParamsRelease(params);
    physics_->zd_RayRelease(ray);
    return blocked;
}

Propagation::Probe::Path Propagation::findPath(core::Vec3 from, core::Vec3 to, f32 spacing) const {
    Probe::Path out;
    if (!navigation_) return out;
    navigation::zd_Path* path = navigation_->zd_PathNew();
    if (!path) return out;
    // 0x5CF760: both points projected on layer 7 within the config's +0x2C radius, surface
    // 1; path request surface -1, same layer, no partial result (0x5CCB30's defaults).
    navigation::zd_ProjectionRequest projection;
    projection.layer = u8(config_.layer);
    projection.radius = config_.offset;
    core::Vec3 start, dest;
    projection.pos = from;
    const bool startOk = path->zd_Project(&projection, &start);
    projection.pos = to;
    const bool destOk = startOk && path->zd_Project(&projection, &dest);
    if (destOk) {
        navigation::zd_PathRequest request;
        request.start = start;
        request.dest = dest;
        request.surface = u32(-1);
        request.layer = u8(config_.layer);
        request.partial = 0;
        if (path->zd_Compute(&request) == 0 && path->zd_HasPath()) {
            out.valid = true;
            out.length = path->zd_LengthGet();
            navigation::zd_PathPoint point;
            u32 minCutoff = 20000;
            auto linkCutoff = [&](const navigation::zd_PathPoint& p) {
                if (!p.isLink) return;
                navigation::zd_LinkInfo info;
                if (!navigation_->zd_LinkInfoGet(p.linkClientId, &info)) return;
                if (info.type && (info.type & (info.type - 1)) == 0 && info.type <= 512) {
                    u32 i = 0;
                    for (u32 x = info.type; x > 1; x >>= 1) i++;
                    minCutoff = std::min(minCutoff, config_.linkCutoffs[i]); // 0x5CF0D0
                }
            };
            if (path->zd_PointFirst(&point)) {
                linkCutoff(point);
                core::Vec3 previous = point.pos;
                while (path->zd_PointNext(&point)) {
                    linkCutoff(point);
                    if (out.count == 16) break; // 0x5CD990
                    const f32 distance = core::length(point.pos - previous);
                    if (distance > spacing * 2) {
                        out.samples[out.count++] = previous;
                        previous = point.pos;
                    } else {
                        // 0x5CD990 keeps a midpoint when adjacent points are nearer than
                        // twice the sample spacing, thinning the path to at most 16 points.
                        const f32 t = distance > spacing ? (1 - (distance - spacing) / spacing) * 0.5f : 0.5f;
                        previous = previous + (point.pos - previous) * t;
                    }
                }
                if (out.count < 16) out.samples[out.count++] = point.pos;
            }
            out.cutoff = minCutoff;
        }
    }
    path->zd_Release();
    return out;
}

u32 Propagation::pathCutoff(const Probe::Path& path) const {
    if (path.count < 3) return path.cutoff;  // 0x5CE989: no turns to score
    // 0x5CDD10: successive XY turns, angles >= +0x38 or +0x3C turns go to +0x80.
    f32 sum = 0;
    for (u32 i = 2; i < path.count; i++) {
        const core::Vec3 a = path.samples[i - 1] - path.samples[i - 2];
        const core::Vec3 b = path.samples[i] - path.samples[i - 1];
        const f32 lengths = std::sqrt((a.x*a.x + a.y*a.y) * (b.x*b.x + b.y*b.y));
        const f32 cosine = lengths > 0 ? std::clamp((a.x*b.x + a.y*b.y) / lengths, -1.0f, 1.0f) : 1.0f;
        const f32 angle = std::acos(cosine) * (180.0f / 3.14159265358979323846f);
        if (angle >= config_.turnHard || i - 1 >= config_.turnLimit) return std::min(path.cutoff, config_.angleCutoff3);
        if (angle > config_.turnMin) sum += angle;
    }
    if (sum == 0) return path.cutoff;
    u32 cutoff = config_.angleCutoff3;
    if (sum <= config_.angle1) cutoff = blend(20000, config_.angleCutoff1, sum / config_.angle1);
    else if (sum <= config_.angle2)
        cutoff = blend(config_.angleCutoff1, config_.angleCutoff2,
                       (sum - config_.angle1) / (config_.angle2 - config_.angle1));
    else if (sum <= config_.angle3)
        cutoff = blend(config_.angleCutoff2, config_.angleCutoff3,
                       (sum - config_.angle2) / (config_.angle3 - config_.angle2));
    return std::min(path.cutoff, cutoff);
}

void Propagation::step(Probe& p, core::Vec3 listener, core::Vec3 source, f32 dt) const {
    if (!physics_ || !navigation_ || config_.probeInterval <= 0) return;
    // 0x5CE550, one state per update (the exe's states 1, 2, 4, 7 and 6 are ours 1, 2, 3, 4 and 6; its
    // state 5, the path requests, runs in the same update as the state 4 that found the ray blocked)
    switch (p.state) {
        case 1:
            p.timer += dt;
            if (p.timer < config_.probeInterval) break;
            p.timer = 0;
            p.listener = listener;
            p.source = source;
            p.distance = core::length(source - listener);
            if (p.distance < 0.0001f || p.distance >= config_.maxDistance) {
                p.target = 20000;
                p.state = 6;
            } else p.state = 2;
            break;
        case 2:  // the ray is issued (0x5CF860); its result is read on the next update
            p.blocked = rayBlocked(p.listener, p.source);
            p.state = 3;
            break;
        case 3: {  // state 4: the result; clear, the cutoff target is 20 kHz; blocked, the paths are requested at once
            if (!p.blocked) {
                p.target = 20000;
                p.state = 6;
                break;
            }
            const core::Vec3 d = p.source - p.listener;
            const f32 xy = std::hypot(d.x, d.y);
            const f32 offset = p.distance < config_.offset * 2 ? 0 : config_.offset;
            const core::Vec3 side = xy > 0.0001f ? core::Vec3{-d.y / xy * offset, d.x / xy * offset, 0} : core::Vec3{};
            // 0x5CE922: a source nearer than +0x1C uses 10% of its distance for
            // path-point thinning (the multiplier at DAT_00D25090 is 0.1f).
            const f32 spacing = p.distance < config_.sampleSpacing ? p.distance * 0.1f : config_.sampleSpacing;
            p.paths[0] = findPath(p.listener + side, p.source + side, spacing);
            p.paths[1] = findPath(p.listener - side, p.source - side, spacing);
            p.state = 4;
            break;
        }
        case 4: {  // state 7: the paths are in (here at once), and the cutoff target is picked
            const Probe::Path& a = p.paths[0], &b = p.paths[1];
            if (!a.valid && !b.valid) p.target = config_.noPathCutoff;
            else if (!a.valid) p.target = std::min(config_.noPathCutoff, pathCutoff(b));
            else if (!b.valid) p.target = std::min(config_.noPathCutoff, pathCutoff(a));
            else {
                // 0x5CEAF0: near-equal paths (short/long >= +0x30) share their result;
                // otherwise the shorter one supplies the cutoff.
                const f32 ratio = std::min(a.length,b.length) / std::max(a.length,b.length);
                p.target = std::min(config_.noPathCutoff,
                    ratio >= config_.twoPathRatio ? std::min(pathCutoff(a),pathCutoff(b)) :
                    pathCutoff(a.length <= b.length ? a : b));
            }
            p.state = 6;
            break;
        }
        case 6: {
            // 0x5CEBD0: distance blends the target to 20 kHz outside +0x18, then
            // +0x40 smooths the probe's persistent +0x1D0 cutoff (0x5CC7F0 rounds).
            const f32 nearWeight = std::clamp((config_.maxDistance - p.distance) /
                (config_.maxDistance - config_.blendStart), 0.0f, 1.0f);
            const u32 target = blend(20000, p.target, nearWeight);
            p.cutoff = blend(target, p.cutoff, config_.smoothing);
            p.state = 1;
            p.timer = 0;
            break;
        }
        default: p.state = 1; break;
    }
}

}  // namespace snd
