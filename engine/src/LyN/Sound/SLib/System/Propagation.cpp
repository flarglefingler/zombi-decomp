#include "Sound/SLib/System/Propagation.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "Abi/Navigation.h"
#include "Abi/Physics.h"
#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/Volume.h"
#include "Gear/Logging/Trace.h"
#include "Sound/SLib/System/PropagationWorld.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "NavigationModifier/NavModifier.h"
#include "Objects/GameObject.h"
#include "Objects/modifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SLib/System/SystemState.h"

// Propagation (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Propagation.cpp                    (no class of its own)
//   PropagationWorld.cpp               (no class of its own)
//   SystemPropagation.cpp              (no class of its own)

namespace LyN::Sound {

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

u32 blend(u32 a, u32 b, f32 t) { return u32(std::clamp(roundAway(f32(a) + (f32(b) - f32(a)) * t), 0, 20000)); }

}  // namespace

Propagation::Config Propagation::parse(std::span<const u8> d) {
    // SPO_ v2, loader 0x5F1280. The file is read into the resource at +0x10, then 0x5D0040
    // copies +0x10..+0xA3 into the propagation object +8..+0x9B. Thus object +N is data
    // +(N-4). The loader reads each angle's cutoff before its angle (0x5F1280) and stores
    // them in the opposite order at object +0x6C..+0x80.
    if (d.size() < 0x98 || word(d, 0) != 2) throw Gear::LoadError("propagation SPO_ v2 expected");
    Config c;
    c.layer = word(d, 4);                     // object +8: sound nav layer 7
    c.listenerHeight = real(d, 0x08);         // +0x0C: added to the listener's height (0x5CD310)
    c.probeInterval = real(d, 0x0C);          // +0x10
    c.maxDistance = real(d, 0x10);            // +0x14
    c.blendStart = real(d, 0x14);             // +0x18
    c.sampleSpacing = real(d, 0x18);          // +0x1C
    c.perceivedAngle = real(d, 0x1C);         // +0x20 (0x5D0310)
    c.perceivedDistance = real(d, 0x20);      // +0x24 (0x5D0310)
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
    c.followInterval = real(d, 0x84);         // +0x88
    c.followTime = real(d, 0x88);             // +0x8C
    c.followAngle = real(d, 0x8C);            // +0x90
    c.keyedGrace = real(d, 0x90);             // +0x94 (5 s)
    c.keyedGraceMax = word(d, 0x94);          // +0x98 (10)

    return c;
}

bool Propagation::rayBlocked(Gear::Vec3 from, Gear::Vec3 to) const {
    if (!physics_) return false;
    auto* ray = physics_->rayNew();
    auto* params = physics_->queryParamsNew();
    const Gear::Vec3 delta = to - from;

    ray->set(&from, &delta);

    // 0x5CF860: reset, any-mask 0x10/0, both faces, world 0, context 2, maxHits 1.
    params->reset();
    params->queryMaskSet(0x10, 0);
    params->queryFlagsAdd(0x80);
    ray->commit();
    params->commit();
    auto* result = physics_->castRayWorld(2, physics_->worldGet(0), ray, 1, params);
    physics_->queriesRun(2);  // 0x5CD421, after queued propagation rays
    const bool blocked = result && result->countGet() != 0;  // 0x5CE674: hit count only
    if (Gear::traceOn(Gear::Channel::Propagation)) {
        if (blocked) {
            const physics::CastHit* hit = result->hitGet(0);
            Gear::trace(Gear::Channel::Propagation, "prop ray %.3f %.3f %.3f -> %.3f %.3f %.3f hit %.3f %.3f %.3f\n",
                        from.x, from.y, from.z, to.x, to.y, to.z, hit->position.x, hit->position.y, hit->position.z);
        } else {
            Gear::trace(Gear::Channel::Propagation, "prop ray %.3f %.3f %.3f -> %.3f %.3f %.3f clear\n", from.x, from.y,
                        from.z, to.x, to.y, to.z);
        }
    }

    if (result) physics_->resultRelease(result);
    physics_->queryParamsRelease(params);
    physics_->rayRelease(ray);
    return blocked;
}

// 0x5CD990: the path object's points thinned to at most 16 samples. A point nearer than the spacing to the one kept
// moves it halfway, one between the spacing and twice it moves it by a share that falls with the distance, a farther
// one keeps it as a sample; the last point is the last sample. `cutoff` is the lowest cutoff of the links on the way
// (0x5CF0D0), the point that would be the 17th not counted.
Propagation::Probe::Path Propagation::findPath(Gear::Vec3 from, Gear::Vec3 to, f32 spacing) const {
    Probe::Path out;
    if (!navigation_) return out;
    navigation::Path* path = navigation_->pathNew();
    if (!path) return out;

    // 0x5CF760: both points projected on layer 7 within the config's +0x2C radius, surface
    // 1; path request surface -1, same layer, no partial result (0x5CCB30's defaults).
    navigation::ProjectionRequest projection;
    projection.layer = u8(config_.layer);
    projection.radius = config_.offset;
    Gear::Vec3 start, dest;
    projection.pos = from;
    const bool startOk = path->project(&projection, &start);
    projection.pos = to;
    const bool destOk = startOk && path->project(&projection, &dest);

    if (destOk) {
        navigation::PathRequest request;
        request.start = start;
        request.dest = dest;
        request.surface = u32(-1);
        request.layer = u8(config_.layer);
        request.partial = 0;
        if (path->compute(&request) == 0 && path->hasPath()) {
            out.valid = true;
            out.length = path->lengthGet();
            auto linkCutoff = [&](const navigation::PathPoint& p) -> u32 {
                navigation::LinkInfo info;
                if (!navigation_->linkInfoGet(p.linkClientId, &info)) return 20000;
                if (info.type && (info.type & (info.type - 1)) == 0 && info.type <= 512) {
                    u32 i = 0;
                    for (u32 x = info.type; x > 1; x >>= 1) i++;
                    return config_.linkCutoffs[i];  // 0x5CF0D0
                }
                return 20000;
            };
            navigation::PathPoint point;
            u32 running = 20000;
            if (path->pointFirst(&point)) {
                if (point.isLink) running = std::min(linkCutoff(point), 20000u);
                Gear::Vec3 kept = point.pos, last{};
                navigation::PathPoint next;
                const f32 near2 = spacing * spacing, far2 = near2 * 4.0f;
                while (path->pointNext(&next)) {
                    if (out.count > 15) break;  // before this point's link counts
                    if (next.isLink) running = std::min(linkCutoff(next), running);
                    last = next.pos;
                    const Gear::Vec3 d = next.pos - kept;
                    const f32 d2 = d.y * d.y + d.x * d.x + d.z * d.z;
                    if (near2 < d2) {
                        if (far2 < d2) {
                            out.samples[out.count++] = kept;
                            kept = next.pos;
                        } else {
                            const f32 t = (1.0f - (std::sqrt(d2) - spacing) / spacing) * 0.5f;
                            kept = kept + d * t;
                        }
                    } else {
                        kept = kept + d * 0.5f;
                    }
                }

                if (out.count < 16) out.samples[out.count++] = last;
            }

            out.cutoff = running;
        }
    }

    path->release();
    return out;
}

// 0x5CDD10: the turns of a path of three samples or more. Each successive pair of segments' angle in the plane, over the
// turns' own limits (0x38 an angle that ends the walk, 0x3C the number of turns), is summed when it is over +0x34;
// a path that hits a limit has the third angle cutoff (+0x80) whatever its links, the others the cutoff the sum gives
// (20 kHz at no turn, falling through the three angles' cutoffs) under the links' lowest.
u32 Propagation::turnCutoff(const Probe::Path& path) const {
    f32 sum = 0;
    u32 turns = 0;
    for (u32 i = 2; i < path.count; i++) {
        const Gear::Vec3 a = path.samples[i - 1] - path.samples[i - 2];
        const Gear::Vec3 b = path.samples[i] - path.samples[i - 1];
        const f32 product = (a.y * a.y + a.x * a.x) * (b.y * b.y + b.x * b.x);
        f32 angle = 0;

        if (product > 0) {
            const f32 cosine = (a.y * b.y + a.x * b.x) / std::sqrt(product);
            angle = cosine < 1.0f ? (-1.0f < cosine ? std::acos(cosine) : 3.1415927f) : 0.0f;
        } else {
            angle = std::acos(0.0f);
        }

        angle *= 57.295776f;
        if (config_.turnHard <= angle) return config_.angleCutoff3;
        if (config_.turnMin < angle) sum += angle;
        if (config_.turnLimit <= ++turns) return config_.angleCutoff3;
    }

    u32 from = 20000, to = config_.angleCutoff1;
    f32 share = sum / config_.angle1;
    if (config_.angle1 < sum) {
        if (config_.angle2 < sum) {
            if (config_.angle3 < sum) {
                from = to = config_.angleCutoff3;
                share = 0;
            } else {
                from = config_.angleCutoff2;
                to = config_.angleCutoff3;
                share = (sum - config_.angle2) / (config_.angle3 - config_.angle2);
            }
        } else {
            from = config_.angleCutoff1;
            to = config_.angleCutoff2;
            share = (sum - config_.angle1) / (config_.angle2 - config_.angle1);
        }
    }

    return std::min(blend(from, to, share), path.cutoff);
}

// 0x5CDFE0: the unit direction (in the plane) the path leaves the listener by, from its first two segments, each weighted
// by its squared length (the first also by the config's +0x28 squared)
Gear::Vec3 Propagation::pathDirection(const Probe::Path& path) const {
    const Gear::Vec3 e1 = path.samples[1] - path.samples[0], e2 = path.samples[2] - path.samples[1];
    const f32 w1 = (e1.y * e1.y + e1.x * e1.x) * config_.pathWeight * config_.pathWeight;
    const f32 w2 = e2.x * e2.x + e2.y * e2.y;
    Gear::Vec3 v{e1.x * w1 + e2.x * w2, e1.y * w1 + e2.y * w2, 0.0f};
    const f32 length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);

    if (length > 0.0001f) {
        const f32 inverse = 1.0f / length;
        return {inverse * v.x, inverse * v.y, inverse * v.z};
    }

    return {};
}

// 0x5CE60B: a clear line, or a source out of range: the sound is heard where it is, no cutoff
void Propagation::clearLine(Probe& p) const {
    p.target = p.source;
    p.targetCutoff = 20000;
    p.result = 3;
    p.state = 6;
}

// 0x5CE550. States: 1 waits the interval and takes the listener and the distance; 2 casts the ray (one of 16 query
// holders, else it waits); 3 reads it (a blocked line goes on at once) and 4 asks for the two paths either side of the
// line; 5 reads them and picks the point and cutoff they give; 6 blends them in. The engine's paths are computed where the
// exe's are submitted and read on the next update, as it does.
void Propagation::step(Probe& p, Gear::Vec3 listener, f32 dt, std::vector<Probe*>& leaders) {
    // (no world to cast in: the probe never completes)
    if (!physics_ || !navigation_ || config_.probeInterval <= 0) return;
    switch (p.state) {
        case 1: {
            p.timer = dt + p.timer;
            if (config_.probeInterval > p.timer) return;
            p.timer = 0;
            p.listener = listener;
            const f32 dx = listener.x - p.source.x;
            p.distance = std::sqrt((listener.y - p.source.y) * (listener.y - p.source.y) + dx * dx +
                                   (listener.z - p.source.z) * (listener.z - p.source.z));
            if (0.0001f <= p.distance && p.distance < config_.maxDistance)
                p.state = 2;
            else
                clearLine(p);

            return;
        }
        case 2:
            if (holders_ == 0) return;  // 0x5CF700: none left, it waits
            --holders_;
            p.holder = true;
            p.blocked = rayBlocked(p.listener, p.source);  // 0x5CF860
            p.state = 3;

            return;
        case 3: {
            // The result is read; the holder goes back (0x5CE220). A clear line ends here, a blocked one asks for its paths
            if (p.holder) {
                ++holders_;
                p.holder = false;
            }

            if (!p.blocked) {
                clearLine(p);
                return;
            }

            // State 4: the line offset either side by +0x2C along the plane's normal to it (a vertical line: along x),
            // none when the source is nearer than twice that
            const Gear::Vec3 d = p.source - p.listener;
            Gear::Vec3 side{-d.y, d.x, 0.0f};
            const f32 length = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);

            if (length > 0.0001f) {
                const f32 inverse = 1.0f / length;
                side = {side.x * inverse, side.y * inverse, side.z * inverse};
            } else {
                side = {1.0f, 0.0f, 0.0f};
            }

            f32 offset = config_.offset;
            if (p.distance - offset * 2.0f < 0.0f) offset = 0.0f;
            side = side * offset;

            // (the spacing 0x5CD990 thins by is the one state 5 computes)
            const f32 spacing = p.distance - config_.sampleSpacing < 0.0f ? p.distance * 0.1f : config_.sampleSpacing;
            p.paths[0] = findPath(p.listener + side, p.source + side, spacing);
            p.paths[1] = findPath(p.listener - side, p.source - side, spacing);
            p.state = 5;

            return;
        }
        case 5: {
            f32 lengths[2], weights[2];
            Gear::Vec3 directions[2];
            u32 cutoffs[2] = {20000, 20000};
            int valid = 0, last = 0;
            bool degenerate = false;

            for (int i = 0; i < 2; i++) {
                const Probe::Path& path = p.paths[i];
                lengths[i] = p.distance;
                weights[i] = 1.0f;
                if (!path.valid) continue;
                last = i;
                lengths[i] = path.length;
                weights[i] = 1.0f / path.length;
                if (path.count != 0) ++valid;
                if (path.count < 3) {
                    // a path of fewer than three samples is taken straight: the line's direction in the plane
                    const Gear::Vec3 line{p.source.x - p.listener.x, p.source.y - p.listener.y, 0.0f};
                    const f32 flat = std::sqrt(line.x * line.x + line.y * line.y);
                    if (flat <= 0.0001f) {
                        degenerate = true;
                        break;
                    }

                    const f32 inverse = 1.0f / flat;
                    directions[i] = {inverse * line.x, inverse * line.y, inverse * 0.0f};
                    cutoffs[i] = path.cutoff;
                } else {
                    directions[i] = pathDirection(path);
                    cutoffs[i] = turnCutoff(path);
                }
            }

            if (degenerate) valid = 4;
            if (valid == 0) {
                p.target = p.source;
                p.result = 4;
                p.targetCutoff = config_.noPathCutoff;
                p.state = 6;

                return;
            }

            int best = last;
            if (valid != 1) {
                if (valid != 2) {
                    clearLine(p);
                    return;
                }

                f32 ratio = lengths[best] / lengths[1 - best];
                if (1.0f < ratio) {
                    ratio = 1.0f / ratio;
                    best = 1 - best;
                }

                if (config_.twoPathRatio <= ratio) {
                    // Both paths count: their directions weighted by one over their lengths, taken at their harmonic mean
                    const f32 mean = (weights[1] * lengths[1] + weights[0] * lengths[0]) / (weights[1] + weights[0]);
                    Gear::Vec3 direction{directions[0].x * weights[0] + directions[1].x * weights[1],
                                         directions[0].y * weights[0] + directions[1].y * weights[1], 0.0f};
                    const f32 length = std::sqrt(direction.x * direction.x + direction.y * direction.y);

                    if (length > 0.0001f) {
                        const f32 inverse = 1.0f / length;
                        direction = {inverse * direction.x, inverse * direction.y, 0.0f};
                    } else {
                        direction = {};
                    }

                    p.result = 2;
                    p.target = {p.listener.x + direction.x * mean, p.listener.y + direction.y * mean, p.source.z};
                    p.targetCutoff = std::min(std::min(cutoffs[0], cutoffs[1]), config_.noPathCutoff);
                    p.state = 6;

                    return;
                }
            }

            // One path, or the shorter of two that differ: the point is its direction at its length
            p.target = {p.listener.x + lengths[best] * directions[best].x,
                        p.listener.y + lengths[best] * directions[best].y, p.source.z};
            p.result = best != 0 ? 1 : 0;
            p.targetCutoff = std::min(cutoffs[best], config_.noPathCutoff);
            p.state = 6;

            return;
        }
        case 6: {
            // 0x5CED8A: the point and the cutoff blend with the line's by how near the source is (all of the path's inside
            // +0x18, none outside +0x14), the perceived point turns towards it, and the cutoff steps towards it by +0x40
            f32 near = (config_.maxDistance - p.distance) / (config_.maxDistance - config_.blendStart);
            if (near < 0.0f) near = 0.0f;
            if (1.0f - near < 0.0f) near = 1.0f;
            const Gear::Vec3 point = {(p.target.x - p.source.x) * near + p.source.x,
                                      (p.target.y - p.source.y) * near + p.source.y,
                                      (p.target.z - p.source.z) * near + p.source.z};

            perceive(p.perceived, point, p.source, p.listener);
            if (Gear::traceOn(Gear::Channel::Propagation))
                Gear::trace(
                    Gear::Channel::Propagation,
                    "prop cycle result %u listener %.2f,%.2f,%.2f source %.2f,%.2f,%.2f target %.2f,%.2f,%.2f perceived %.2f,%.2f,%.2f\n",
                    p.result, p.listener.x, p.listener.y, p.listener.z, p.source.x, p.source.y, p.source.z, p.target.x,
                    p.target.y, p.target.z, p.perceived.x, p.perceived.y, p.perceived.z);
            p.targetCutoff = blend(20000, p.targetCutoff, near);
            p.cutoff = blend(p.targetCutoff, p.cutoff, config_.smoothing);
            p.completed = true;
            p.state = 1;
            p.timer = 0;
            p.fresh = false;
            if (!p.leading) join(p, leaders);

            return;
        }
        default:
            return;
    }
}

// 0x5D0310: A = perceived - listener and B = point - listener, in the plane; A turns about the vertical towards B by (1 -
// the config's +0x20) of the signed angle between them (0xB6BCD0: negative when B x A points down) and its length takes the
// config's +0x24 of the change of squared length; the height is the source's
void Propagation::perceive(Gear::Vec3& perceived, Gear::Vec3 target, Gear::Vec3 source, Gear::Vec3 listener) const {
    const Gear::Vec3 a{perceived.x - listener.x, perceived.y - listener.y, 0.0f};
    const Gear::Vec3 b{target.x - listener.x, target.y - listener.y, 0.0f};
    const f32 aa = a.x * a.x + a.y * a.y + a.z * a.z, bb = b.x * b.x + b.y * b.y + b.z * b.z;
    const f32 product = bb * aa;
    f32 cosine = product > 0.0f ? (b.x * a.x + b.y * a.y + b.z * a.z) / std::sqrt(product) : 0.0f;

    if (cosine - -1.0f < 0.0f) cosine = -1.0f;
    if (1.0f - cosine < 0.0f) cosine = 1.0f;
    f32 angle = std::acos(cosine);
    const f32 normal = b.x * a.y - b.y * a.x;  // (B x A).z
    if (normal < 0.0f) angle = -angle;
    const f32 turn = (1.0f - config_.perceivedAngle) * angle;
    const f32 c = std::cos(turn), s = std::sin(turn);
    const f32 scale = ((bb - aa) * config_.perceivedDistance + aa) / aa;
    const f32 x = c * a.x + s * a.y, y = c * a.y + s * -a.x;
    const Gear::Vec3 result{listener.x + x * scale, listener.y + y * scale, source.z};

    // [I] With the point straight above or below the listener (A of length 0) the exe's scale is 0 / 0 or x / 0 and its
    // point not a number; the engine keeps the previous point (and takes the source's height), T334
    if (std::isfinite(result.x) && std::isfinite(result.y))
        perceived = result;
    else
        perceived.z = source.z;
}

// 0x5CD610: the probe takes the leader's listener, keeps its own distance from it on the leader's direction, and the
// leader's result and paths; its cutoff is left as it was
void Propagation::follow(Probe& p, const Probe& leader, f32 dt) const {
    if (leader.result == 4 || leader.result == 3) {
        p.leader = nullptr;
        return;
    }

    p.timer = dt + p.timer;
    if (config_.followTime < p.timer) p.leader = nullptr;
    p.listener = leader.listener;
    const Gear::Vec3 toSource = p.source - p.listener;
    p.distance = std::sqrt(toSource.x * toSource.x + toSource.y * toSource.y + toSource.z * toSource.z);
    const Gear::Vec3 own = p.perceived - p.listener;
    const f32 ownLength = std::sqrt(own.x * own.x + own.y * own.y + own.z * own.z);
    Gear::Vec3 theirs = leader.perceived - leader.listener;
    const f32 theirLength = std::sqrt(theirs.x * theirs.x + theirs.y * theirs.y + theirs.z * theirs.z);

    if (theirLength > 0.0001f) {
        const f32 inverse = 1.0f / theirLength;
        theirs = {inverse * theirs.x, inverse * theirs.y, inverse * theirs.z};
    } else {
        theirs = {};
    }

    p.perceived = {p.listener.x + theirs.x * ownLength, p.listener.y + theirs.y * ownLength,
                   theirs.z * ownLength + p.listener.z};
    p.result = leader.result;

    // 0x5E7800: the leader's paths come with it
    auto copy = [&](int i) {
        p.paths[i].count = leader.paths[i].count;
        for (u32 k = 0; k < p.paths[i].count; k++) p.paths[i].samples[k] = leader.paths[i].samples[k];
    };

    if (p.result == 0)
        copy(0);
    else if (p.result == 1)
        copy(1);
    else if (p.result == 2) {
        copy(0);
        copy(1);
    }
}

// 0x5CF960: the first leader both results are paths of and whose direction from the listener is within the config's angle
// of the probe's is followed; the probe that finds none leads
void Propagation::join(Probe& p, std::vector<Probe*>& leaders) {
    p.leader = nullptr;
    for (Probe* leader : leaders) {
        if (leader->result >= 3 || p.result >= 3) continue;
        const Gear::Vec3 u = leader->listener - leader->perceived, w = leader->listener - p.perceived;
        const f32 product = (u.y * u.y + u.x * u.x + u.z * u.z) * (w.x * w.x + w.y * w.y + w.z * w.z);
        f32 angle;

        if (product > 0.0f) {
            const f32 cosine = (w.x * u.x + w.y * u.y + w.z * u.z) / std::sqrt(product);
            angle = cosine < 1.0f ? (-1.0f < cosine ? std::acos(cosine) : 3.1415927f) : 0.0f;
        } else {
            angle = std::acos(0.0f);
        }

        if (angle * 57.295776f < config_.followAngle) {
            release(p);  // the query holder goes back (the path objects are reset too, 0x5E77E0)
            p.leader = leader;
            p.fresh = true;
            p.state = 1;
            p.timer = 0;

            return;
        }
    }

    leaders.push_back(&p);
    p.leading = true;
}

// 0x5CE1D0's part: the holder goes back to the pool
void Propagation::release(Probe& p) {
    if (p.holder) {
        ++holders_;
        p.holder = false;
    }
}

PropagationWorld::PropagationWorld(const LyN::BigFile::Library& library, const LyN::K3D::Scene& scene,
                                   const std::vector<u32>& worlds) {
    previous_ = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics_);
    physics_.queries = &queries_;
    for (u32 w : worlds)
        for (auto& m : LyN::NavigationModifier::Modifier::loadWorld(library, w, editor_)) nav_.push_back(std::move(m));
    for (const LyN::K3D::SceneMotionObject& o : scene.motionObjects) {
        try {
            bodies_.push_back(LyN::Motion::Modifier::level(library, o.mtnKey, o.objectKey, o.transform));
        } catch (const Gear::LoadError& e) {
            Gear::logCoded("Sound", Gear::Severity::Warning, 9003, "motion $k%08X: %s", o.mtnKey, e.what());
        }
    }
}

PropagationWorld::~PropagationWorld() {
    bodies_.clear();
    nav_.clear();
    LyN::Motion::Physics::setInstance(previous_);
}

// SLib's propagation update (0x5CD310, docs/formats/sound.md, Field cutoff and propagation): the probes' places taken, the
// probes that step themselves stepped (or, following a leader, moved by it), the followers of a keyed probe given its place
// and cutoff, the leaders drawn every few seconds and the grace list counted down.
// The position a set instance has (+0x3C, 0x5D5CE0): once the filter insert gave it a probe (the instance's flag
// 0x80000) the probe's perceived point (0x5CF260), else the instance's own
Gear::Vec3 System::soundPosition(const Instance& inst, const SetPlay& sp) const {
    return sp.probeListed ? sp.propagation.perceived : inst.params.position;
}

// 0x5CD8E0: where an object is, or its bone: bone 0xFF the object's position (the transform block's +0x80); another the
// translation of that bone's world matrix when the object has a skeleton modifier (the first of class 6 that applies,
// 0x6338D0) that knows the bone (0x635660, 0x6379F0). False, and `out` left as it was, otherwise.
bool System::objectPoint(OBJRef* ref, u32 bone, Gear::Vec3& out) const {
    const LyN::Objects::GameObject* object = LyN::Objects::GameObject::resolve(ref);
    if (!object) return false;
    if (bone == 0xFF) {
        out = object->posGet();
        return true;
    }

    LyN::Skeleton::Modifier* skeleton = nullptr;
    for (size_t i = 0; LyN::Objects::Modifier* m = object->modifier(LyN::Skeleton::kComponent, i); i++) {
        if (m->applied()) {
            skeleton = static_cast<LyN::Skeleton::Modifier*>(m);
            break;
        }
    }

    if (!skeleton || skeleton->skeleton().find(bone) == -1) return false;
    const Gear::Mat4 g = object->matrix * skeleton->bone(bone);
    out = {g.at(0, 3), g.at(1, 3), g.at(2, 3)};
    return true;
}

// 0x5D0790: each instance probe's source is its instance's place and each keyed probe's its object's (or bone's), taken
// every update; a probe that has not completed a cycle is heard where its source is
void System::probeSources() {
    for (auto& inst : instances_) {
        if (inst->ended) continue;
        for (SetPlay& sp : inst->sets) {
            if (!sp.probeListed) continue;
            sp.propagation.source = inst->params.position;
            if (!sp.propagation.completed) sp.propagation.perceived = sp.propagation.source;
        }
    }

    for (auto& k : keyed_) {
        objectPoint(k->ref, k->bone, k->probe.source);
        if (!k->probe.completed) k->probe.perceived = k->probe.source;
    }
}

// 0x5CDCA0: every probe that steps is let go of its leader, the leader list emptied, and each one that has completed a
// cycle since it last followed (0x5CE550's state 6) draws a leader again, in the order of the list
void System::probeFollowers() {
    leaders_.clear();
    for (Propagation::Probe* p : probes_) {
        p->leader = nullptr;
        p->leading = false;
        if (p->completed && !p->fresh) propagation_.join(*p, leaders_);
    }
}

void System::propagationUpdate(f32 dt) {
    if (instanceProbes_ == 0 && keyed_.empty()) return;  // 0x5CD310's first test: no probe, no step, no timers
    probeSources();

    // The listener (0x5CD310: its object's position, the environment listener, plus the config's height)
    Gear::Vec3 listener = listener_.position;
    listener.z += propagation_.config().listenerHeight;

    // The probes that step: those without a leader step themselves, those with one are moved by it
    for (Propagation::Probe* p : probes_) {
        if (!p->leader)
            propagation_.step(*p, listener, dt, leaders_);
        else
            propagation_.follow(*p, *p->leader, dt);
    }

    // The followers of a keyed probe sit where it does, plus their own offset from its source, and share its cutoff
    for (Propagation::Probe* f : followers_) {
        const KeyedProbe* k = keyedFind(f->keyObject, f->keyBone);
        if (!k) continue;
        f->perceived = k->probe.perceived + (f->source - k->probe.source);
        f->cutoff = k->probe.cutoff;
    }

    leaderTimer_ -= dt;
    if (leaderTimer_ <= 0.0f) {
        leaderTimer_ = propagation_.config().followInterval;
        probeFollowers();
    }

    // The grace list: a probe whose time is out is let go of once more, which frees it
    for (size_t i = 0; i < grace_.size();) {
        const f32 left = grace_[i].time - dt;
        if (0.0f < left) {
            grace_[i].time = left;
            ++i;
            continue;
        }

        const GraceEntry entry = grace_[i];
        grace_.erase(grace_.begin() + long(i));
        keyedRelease(entry.object, entry.bone);
    }
}

}  // namespace LyN::Sound
