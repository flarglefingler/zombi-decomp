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
#include "Objects/ObjectModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SLib/System/SystemState.h"

// SLib's sound propagation: the probes that tell where a sound behind a wall or a door is heard from and how muffled it
// is (the propagation object 0x5C1DF0, update 0x5CD310; docs/formats/sound.md, Field cutoff and propagation).
//   Propagation        the config file (Default_Propagation.spo, SPO_ v2) and the steps of one probe: the ray and the
//                      two paths (0x5CE550), a follower taking a leader's direction (0x5CD610, 0x5CF960), the
//                      perceived point turning towards the target (0x5D0310). The class is in Propagation.h.
//   PropagationWorld   the physics and navigation worlds the probes use in the sound-only tools (PropagationWorld.h).
//   System             the propagation's part of the sound system: the probes' places, the leaders, the grace list.
// Was: Propagation.cpp (propagation.cpp), PropagationWorld.cpp (propagation_world.cpp), SystemPropagation.cpp
// (system_propagation.cpp). Each part below keeps its own comments, addresses and markers.

namespace LyN::Sound {

namespace {

// Default_Propagation.spo, SPO_ v2: the version word, the data's least size and where each config field sits (the
// offsets are the data's: the object's +N is the data's +(N-4), see Propagation::parse). The angles' cutoffs are stored
// before their angles, in the opposite order of the object.
constexpr u32 kSpoVersion = 2;
constexpr size_t kSpoMinimumSize = 0x98;
constexpr size_t kSpoLayer = 4;  // object +8: sound nav layer 7
constexpr size_t kSpoListenerHeight = 0x08;
constexpr size_t kSpoProbeInterval = 0x0C;
constexpr size_t kSpoMaxDistance = 0x10;
constexpr size_t kSpoBlendStart = 0x14;
constexpr size_t kSpoSampleSpacing = 0x18;
constexpr size_t kSpoPerceivedAngle = 0x1C;
constexpr size_t kSpoPerceivedDistance = 0x20;
constexpr size_t kSpoPathWeight = 0x24;
constexpr size_t kSpoOffset = 0x28;
constexpr size_t kSpoTwoPathRatio = 0x2C;
constexpr size_t kSpoTurnMin = 0x30;
constexpr size_t kSpoTurnHard = 0x34;
constexpr size_t kSpoTurnLimit = 0x38;
constexpr size_t kSpoSmoothing = 0x3C;
constexpr size_t kSpoLinkCutoffs = 0x40;  // ten words, one per link type
constexpr size_t kSpoAngleCutoff1 = 0x68;
constexpr size_t kSpoAngle1 = 0x6C;
constexpr size_t kSpoAngleCutoff2 = 0x70;
constexpr size_t kSpoAngle2 = 0x74;
constexpr size_t kSpoAngleCutoff3 = 0x78;
constexpr size_t kSpoAngle3 = 0x7C;
constexpr size_t kSpoNoPathCutoff = 0x80;
constexpr size_t kSpoFollowInterval = 0x84;
constexpr size_t kSpoFollowTime = 0x88;
constexpr size_t kSpoFollowAngle = 0x8C;
constexpr size_t kSpoKeyedGrace = 0x90;
constexpr size_t kSpoKeyedGraceMax = 0x94;

// The query one probe casts (0x5CF860, 0x5CD421): its mask, its flag, the query context and the hits it asks for
constexpr u32 kRayQueryMask = 0x10;  // the any-mask's low dword (the high one is 0)
constexpr u32 kRayBackFaces = 0x80;  // the mesh triangles' back faces too (0x5CF8B4)
constexpr i32 kRayContext = 2;
constexpr i32 kRayMaxHits = 1;

// A path request's surface: any (-1, 0x5CCB30's defaults)
constexpr u32 kAnySurface = u32(-1);

// The highest link type (the types are the bits 1, 2, 4 ... 512; 0x5CF0D0 maps each to a cutoff)
constexpr u32 kLinkTypeMax = 512;

// How a path is thinned (0x5CD990): a point farther than twice the spacing from the kept one (the square of 2) is a
// sample of its own
constexpr f32 kFarSpacingSquared = 4.0f;

// When the source is nearer than the config's sample spacing, a tenth of its distance is the spacing instead
constexpr f32 kShortRangeSpacingShare = 0.1f;

// A vector shorter than this has no direction (the exe's guard before it divides by the length)
constexpr f32 kShortestDirection = 0.0001f;

constexpr f32 kHalfTurnRadians = 3.1415927f;
constexpr f32 kRadiansToDegrees = 57.295776f;

// The motion bodies of a level that fail to load are skipped with this warning (our own code: 9xxx)
constexpr int kMotionLoadWarning = 9003;

u32 spoWord(std::span<const u8> data, size_t offset) {
    u32 value = 0;
    std::memcpy(&value, data.data() + offset, sizeof value);
    return value;
}

f32 spoFloat(std::span<const u8> data, size_t offset) {
    f32 value = 0;
    std::memcpy(&value, data.data() + offset, sizeof value);
    return value;
}

// The angle in radians of a cosine: 0 from 1 up, pi at -1 and below
f32 angleOfCosine(f32 cosine) {
    if (!(cosine < 1.0f)) return 0.0f;
    if (-1.0f < cosine) return std::acos(cosine);

    return kHalfTurnRadians;
}

// A cutoff `share` of the way from `from` to `to`, rounded away from zero and kept within 0 .. 20 kHz
u32 blendCutoff(u32 from, u32 to, f32 share) {
    return u32(std::clamp(roundAway(f32(from) + (f32(to) - f32(from)) * share), 0, int(Propagation::kOpenCutoff)));
}

}  // namespace

// ---- The config file ----

Propagation::Config Propagation::parse(std::span<const u8> data) {
    // SPO_ v2, loader 0x5F1280. The file is read into the resource at +0x10, then 0x5D0040
    // copies +0x10..+0xA3 into the propagation object +8..+0x9B. Thus object +N is data
    // +(N-4). The loader reads each angle's cutoff before its angle (0x5F1280) and stores
    // them in the opposite order at object +0x6C..+0x80.
    if (data.size() < kSpoMinimumSize || spoWord(data, 0) != kSpoVersion)
        throw Gear::LoadError("propagation SPO_ v2 expected");

    Config config;
    config.layer = spoWord(data, kSpoLayer);                           // object +8: sound nav layer 7

    // +0x0C: added to the listener's height (0x5CD310)
    config.listenerHeight = spoFloat(data, kSpoListenerHeight);
    config.probeInterval = spoFloat(data, kSpoProbeInterval);          // +0x10
    config.maxDistance = spoFloat(data, kSpoMaxDistance);              // +0x14
    config.blendStart = spoFloat(data, kSpoBlendStart);                // +0x18
    config.sampleSpacing = spoFloat(data, kSpoSampleSpacing);          // +0x1C
    config.perceivedAngle = spoFloat(data, kSpoPerceivedAngle);        // +0x20 (0x5D0310)
    config.perceivedDistance = spoFloat(data, kSpoPerceivedDistance);  // +0x24 (0x5D0310)
    config.pathWeight = spoFloat(data, kSpoPathWeight);                // +0x28
    config.offset = spoFloat(data, kSpoOffset);                        // +0x2C
    config.twoPathRatio = spoFloat(data, kSpoTwoPathRatio);            // +0x30

    config.turnMin = spoFloat(data, kSpoTurnMin);                      // +0x34
    config.turnHard = spoFloat(data, kSpoTurnHard);                    // +0x38
    config.turnLimit = spoWord(data, kSpoTurnLimit);                   // +0x3C
    config.smoothing = spoFloat(data, kSpoSmoothing);                  // +0x40
    for (u32 i = 0; i < kLinkCutoffCount; i++) config.linkCutoffs[i] = spoWord(data, kSpoLinkCutoffs + i * 4);
    config.angle1 = spoFloat(data, kSpoAngle1);                        // loaded object +0x6C
    config.angleCutoff1 = spoWord(data, kSpoAngleCutoff1);             // loaded object +0x70
    config.angle2 = spoFloat(data, kSpoAngle2);
    config.angleCutoff2 = spoWord(data, kSpoAngleCutoff2);
    config.angle3 = spoFloat(data, kSpoAngle3);
    config.angleCutoff3 = spoWord(data, kSpoAngleCutoff3);
    config.noPathCutoff = spoWord(data, kSpoNoPathCutoff);             // +0x84
    config.followInterval = spoFloat(data, kSpoFollowInterval);        // +0x88
    config.followTime = spoFloat(data, kSpoFollowTime);                // +0x8C
    config.followAngle = spoFloat(data, kSpoFollowAngle);              // +0x90
    config.keyedGrace = spoFloat(data, kSpoKeyedGrace);                // +0x94 (5 s)
    config.keyedGraceMax = spoWord(data, kSpoKeyedGraceMax);           // +0x98 (10)

    return config;
}

// ---- What a probe asks the physics and the navigation ----

bool Propagation::rayBlocked(Gear::Vec3 from, Gear::Vec3 to) const {
    if (!physics_) return false;

    auto* ray = physics_->rayNew();
    auto* params = physics_->queryParamsNew();
    const Gear::Vec3 delta = to - from;

    ray->set(&from, &delta);

    // 0x5CF860: reset, any-mask 0x10/0, both faces, world 0, context 2, maxHits 1.
    params->reset();
    params->queryMaskSet(kRayQueryMask, 0);
    params->queryFlagsAdd(kRayBackFaces);
    ray->commit();
    params->commit();

    auto* result = physics_->castRayWorld(kRayContext, physics_->worldGet(0), ray, kRayMaxHits, params);
    physics_->queriesRun(kRayContext);  // 0x5CD421, after queued propagation rays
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

    Gear::Vec3 start;
    Gear::Vec3 dest;
    projection.pos = from;
    const bool startOk = path->project(&projection, &start);
    projection.pos = to;
    const bool destOk = startOk && path->project(&projection, &dest);

    if (destOk) {
        navigation::PathRequest request;
        request.start = start;
        request.dest = dest;
        request.surface = kAnySurface;
        request.layer = u8(config_.layer);
        request.partial = 0;

        if (path->compute(&request) == 0 && path->hasPath()) {
            out.valid = true;
            out.length = path->lengthGet();

            // The cutoff of the link a point starts: the config's entry of the link's type (a single bit up to 512,
            // counted from 1), else open
            auto linkCutoff = [&](const navigation::PathPoint& pathPoint) -> u32 {
                navigation::LinkInfo info;
                if (!navigation_->linkInfoGet(pathPoint.linkClientId, &info)) return kOpenCutoff;

                if (info.type && (info.type & (info.type - 1)) == 0 && info.type <= kLinkTypeMax) {
                    u32 typeIndex = 0;
                    for (u32 bits = info.type; bits > 1; bits >>= 1) typeIndex++;

                    return config_.linkCutoffs[typeIndex];  // 0x5CF0D0
                }

                return kOpenCutoff;
            };

            navigation::PathPoint firstPoint;
            u32 lowestCutoff = kOpenCutoff;
            if (path->pointFirst(&firstPoint)) {
                if (firstPoint.isLink) lowestCutoff = std::min(linkCutoff(firstPoint), kOpenCutoff);

                Gear::Vec3 keptPoint = firstPoint.pos;
                Gear::Vec3 lastPoint{};
                navigation::PathPoint nextPoint;
                const f32 nearSquared = spacing * spacing;
                const f32 farSquared = nearSquared * kFarSpacingSquared;

                while (path->pointNext(&nextPoint)) {
                    if (out.count > kPathSampleCount - 1) break;  // before this point's link counts

                    if (nextPoint.isLink) lowestCutoff = std::min(linkCutoff(nextPoint), lowestCutoff);

                    lastPoint = nextPoint.pos;
                    const Gear::Vec3 toNext = nextPoint.pos - keptPoint;
                    const f32 distanceSquared = toNext.y * toNext.y + toNext.x * toNext.x + toNext.z * toNext.z;

                    if (nearSquared < distanceSquared) {
                        if (farSquared < distanceSquared) {
                            out.samples[out.count++] = keptPoint;
                            keptPoint = nextPoint.pos;
                        } else {
                            const f32 t = (1.0f - (std::sqrt(distanceSquared) - spacing) / spacing) * 0.5f;
                            keptPoint = keptPoint + toNext * t;
                        }
                    } else {
                        keptPoint = keptPoint + toNext * 0.5f;
                    }
                }

                if (out.count < kPathSampleCount) out.samples[out.count++] = lastPoint;
            }

            out.cutoff = lowestCutoff;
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
        const Gear::Vec3 previousSegment = path.samples[i - 1] - path.samples[i - 2];
        const Gear::Vec3 nextSegment = path.samples[i] - path.samples[i - 1];
        const f32 product = (previousSegment.y * previousSegment.y + previousSegment.x * previousSegment.x) *
                            (nextSegment.y * nextSegment.y + nextSegment.x * nextSegment.x);
        f32 angle = 0;

        if (product > 0) {
            const f32 cosine =
                (previousSegment.y * nextSegment.y + previousSegment.x * nextSegment.x) / std::sqrt(product);
            angle = angleOfCosine(cosine);
        } else {
            angle = std::acos(0.0f);
        }

        angle *= kRadiansToDegrees;
        if (config_.turnHard <= angle) return config_.angleCutoff3;
        if (config_.turnMin < angle) sum += angle;
        if (config_.turnLimit <= ++turns) return config_.angleCutoff3;
    }

    // The cutoff the sum of the turns gives: `share` of the way from `fromCutoff` to `toCutoff`
    u32 fromCutoff = kOpenCutoff;
    u32 toCutoff = config_.angleCutoff1;
    f32 share = sum / config_.angle1;

    if (config_.angle1 < sum) {
        if (config_.angle2 < sum) {
            if (config_.angle3 < sum) {
                fromCutoff = toCutoff = config_.angleCutoff3;
                share = 0;
            } else {
                fromCutoff = config_.angleCutoff2;
                toCutoff = config_.angleCutoff3;
                share = (sum - config_.angle2) / (config_.angle3 - config_.angle2);
            }
        } else {
            fromCutoff = config_.angleCutoff1;
            toCutoff = config_.angleCutoff2;
            share = (sum - config_.angle1) / (config_.angle2 - config_.angle1);
        }
    }

    return std::min(blendCutoff(fromCutoff, toCutoff, share), path.cutoff);
}

// 0x5CDFE0: the unit direction (in the plane) the path leaves the listener by, from its first two segments, each weighted
// by its squared length (the first also by the config's +0x28 squared)
Gear::Vec3 Propagation::pathDirection(const Probe::Path& path) const {
    const Gear::Vec3 firstSegment = path.samples[1] - path.samples[0];
    const Gear::Vec3 secondSegment = path.samples[2] - path.samples[1];
    const f32 firstWeight =
        (firstSegment.y * firstSegment.y + firstSegment.x * firstSegment.x) * config_.pathWeight * config_.pathWeight;
    const f32 secondWeight = secondSegment.x * secondSegment.x + secondSegment.y * secondSegment.y;
    Gear::Vec3 weighted{firstSegment.x * firstWeight + secondSegment.x * secondWeight,
                        firstSegment.y * firstWeight + secondSegment.y * secondWeight, 0.0f};
    const f32 length = std::sqrt(weighted.x * weighted.x + weighted.y * weighted.y + weighted.z * weighted.z);

    if (length > kShortestDirection) {
        const f32 inverse = 1.0f / length;
        return {inverse * weighted.x, inverse * weighted.y, inverse * weighted.z};
    }

    return {};
}

// ---- One probe's cycle ----

// 0x5CE60B: a clear line, or a source out of range: the sound is heard where it is, no cutoff
void Propagation::clearLine(Probe& probe) const {
    probe.target = probe.source;
    probe.targetCutoff = kOpenCutoff;
    probe.result = kResultClearLine;
    probe.state = kProbeBlend;
}

// 0x5CE550. States: 1 waits the interval and takes the listener and the distance; 2 casts the ray (one of 16 query
// holders, else it waits); 3 reads it (a blocked line goes on at once) and 4 asks for the two paths either side of the
// line; 5 reads them and picks the point and cutoff they give; 6 blends them in. The engine's paths are computed where the
// exe's are submitted and read on the next update, as it does.
void Propagation::step(Probe& probe, Gear::Vec3 listener, f32 dt, std::vector<Probe*>& leaders) {
    // (the function mirrors the exe's one routine 0x5CE550 and stays whole: one arm of the switch per state)
    // (no world to cast in: the probe never completes)
    if (!physics_ || !navigation_ || config_.probeInterval <= 0) return;

    switch (probe.state) {
        case kProbeWaiting: {
            probe.timer = dt + probe.timer;
            if (config_.probeInterval > probe.timer) return;

            probe.timer = 0;
            probe.listener = listener;
            const f32 dx = listener.x - probe.source.x;
            probe.distance = std::sqrt((listener.y - probe.source.y) * (listener.y - probe.source.y) + dx * dx +
                                       (listener.z - probe.source.z) * (listener.z - probe.source.z));

            if (kShortestDirection <= probe.distance && probe.distance < config_.maxDistance)
                probe.state = kProbeCastRay;
            else
                clearLine(probe);

            return;
        }
        case kProbeCastRay:
            if (holders_ == 0) return;  // 0x5CF700: none left, it waits

            --holders_;
            probe.holder = true;
            probe.blocked = rayBlocked(probe.listener, probe.source);  // 0x5CF860
            probe.state = kProbeReadRay;

            return;
        case kProbeReadRay: {
            // The result is read; the holder goes back (0x5CE220). A clear line ends here, a blocked one asks for its paths
            if (probe.holder) {
                ++holders_;
                probe.holder = false;
            }

            if (!probe.blocked) {
                clearLine(probe);
                return;
            }

            // State 4: the line offset either side by +0x2C along the plane's normal to it (a vertical line: along x),
            // none when the source is nearer than twice that
            const Gear::Vec3 toSource = probe.source - probe.listener;
            Gear::Vec3 side{-toSource.y, toSource.x, 0.0f};
            const f32 length = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);

            if (length > kShortestDirection) {
                const f32 inverse = 1.0f / length;
                side = {side.x * inverse, side.y * inverse, side.z * inverse};
            } else {
                side = {1.0f, 0.0f, 0.0f};
            }

            f32 offset = config_.offset;
            if (probe.distance - offset * 2.0f < 0.0f) offset = 0.0f;
            side = side * offset;

            // (the spacing 0x5CD990 thins by is the one state 5 computes)
            const f32 spacing = probe.distance - config_.sampleSpacing < 0.0f ? probe.distance * kShortRangeSpacingShare
                                                                              : config_.sampleSpacing;
            probe.paths[0] = findPath(probe.listener + side, probe.source + side, spacing);
            probe.paths[1] = findPath(probe.listener - side, probe.source - side, spacing);
            probe.state = kProbeReadPaths;

            return;
        }
        case kProbeReadPaths: {
            f32 lengths[2];
            f32 weights[2];
            Gear::Vec3 directions[2];
            u32 cutoffs[2] = {kOpenCutoff, kOpenCutoff};
            int usable = 0;
            int lastValid = 0;
            bool degenerate = false;

            // Each path: its length and weight (one over its length), its direction and its cutoff
            for (int i = 0; i < 2; i++) {
                const Probe::Path& path = probe.paths[i];
                lengths[i] = probe.distance;
                weights[i] = 1.0f;
                if (!path.valid) continue;

                lastValid = i;
                lengths[i] = path.length;
                weights[i] = 1.0f / path.length;
                if (path.count != 0) ++usable;

                if (path.count < 3) {
                    // a path of fewer than three samples is taken straight: the line's direction in the plane
                    const Gear::Vec3 line{probe.source.x - probe.listener.x, probe.source.y - probe.listener.y, 0.0f};
                    const f32 flat = std::sqrt(line.x * line.x + line.y * line.y);
                    if (flat <= kShortestDirection) {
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

            // (a degenerate line leaves neither one path nor two: the clear-line outcome below)
            if (degenerate) usable = 4;

            if (usable == 0) {
                probe.target = probe.source;
                probe.result = kResultNoPath;
                probe.targetCutoff = config_.noPathCutoff;
                probe.state = kProbeBlend;

                return;
            }

            int best = lastValid;
            if (usable != 1) {
                if (usable != 2) {
                    clearLine(probe);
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

                    if (length > kShortestDirection) {
                        const f32 inverse = 1.0f / length;
                        direction = {inverse * direction.x, inverse * direction.y, 0.0f};
                    } else {
                        direction = {};
                    }

                    probe.result = kResultBothPaths;
                    probe.target = {probe.listener.x + direction.x * mean, probe.listener.y + direction.y * mean,
                                    probe.source.z};
                    probe.targetCutoff = std::min(std::min(cutoffs[0], cutoffs[1]), config_.noPathCutoff);
                    probe.state = kProbeBlend;

                    return;
                }
            }

            // One path, or the shorter of two that differ: the point is its direction at its length
            probe.target = {probe.listener.x + lengths[best] * directions[best].x,
                            probe.listener.y + lengths[best] * directions[best].y, probe.source.z};
            probe.result = best != 0 ? kResultSecondPath : kResultFirstPath;
            probe.targetCutoff = std::min(cutoffs[best], config_.noPathCutoff);
            probe.state = kProbeBlend;

            return;
        }
        case kProbeBlend: {
            // 0x5CED8A: the point and the cutoff blend with the line's by how near the source is (all of the path's inside
            // +0x18, none outside +0x14), the perceived point turns towards it, and the cutoff steps towards it by +0x40
            f32 nearness = (config_.maxDistance - probe.distance) / (config_.maxDistance - config_.blendStart);
            if (nearness < 0.0f) nearness = 0.0f;
            if (1.0f - nearness < 0.0f) nearness = 1.0f;

            const Gear::Vec3 point = {(probe.target.x - probe.source.x) * nearness + probe.source.x,
                                      (probe.target.y - probe.source.y) * nearness + probe.source.y,
                                      (probe.target.z - probe.source.z) * nearness + probe.source.z};

            perceive(probe.perceived, point, probe.source, probe.listener);

            if (Gear::traceOn(Gear::Channel::Propagation))
                Gear::trace(
                    Gear::Channel::Propagation,
                    "prop cycle result %u listener %.2f,%.2f,%.2f source %.2f,%.2f,%.2f target %.2f,%.2f,%.2f perceived %.2f,%.2f,%.2f\n",
                    probe.result, probe.listener.x, probe.listener.y, probe.listener.z, probe.source.x, probe.source.y,
                    probe.source.z, probe.target.x, probe.target.y, probe.target.z, probe.perceived.x,
                    probe.perceived.y, probe.perceived.z);

            probe.targetCutoff = blendCutoff(kOpenCutoff, probe.targetCutoff, nearness);
            probe.cutoff = blendCutoff(probe.targetCutoff, probe.cutoff, config_.smoothing);
            probe.completed = true;
            probe.state = kProbeWaiting;
            probe.timer = 0;
            probe.fresh = false;
            if (!probe.leading) join(probe, leaders);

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
    const Gear::Vec3 current{perceived.x - listener.x, perceived.y - listener.y, 0.0f};  // A
    const Gear::Vec3 wanted{target.x - listener.x, target.y - listener.y, 0.0f};  // B
    const f32 currentSquared = current.x * current.x + current.y * current.y + current.z * current.z;
    const f32 wantedSquared = wanted.x * wanted.x + wanted.y * wanted.y + wanted.z * wanted.z;
    const f32 product = wantedSquared * currentSquared;
    f32 cosine = product > 0.0f
                     ? (wanted.x * current.x + wanted.y * current.y + wanted.z * current.z) / std::sqrt(product)
                     : 0.0f;

    if (cosine - -1.0f < 0.0f) cosine = -1.0f;
    if (1.0f - cosine < 0.0f) cosine = 1.0f;

    f32 angle = std::acos(cosine);
    const f32 normal = wanted.x * current.y - wanted.y * current.x;  // (B x A).z
    if (normal < 0.0f) angle = -angle;

    const f32 turn = (1.0f - config_.perceivedAngle) * angle;
    const f32 cosTurn = std::cos(turn);
    const f32 sinTurn = std::sin(turn);
    const f32 scale = ((wantedSquared - currentSquared) * config_.perceivedDistance + currentSquared) / currentSquared;
    const f32 x = cosTurn * current.x + sinTurn * current.y;
    const f32 y = cosTurn * current.y + sinTurn * -current.x;
    const Gear::Vec3 result{listener.x + x * scale, listener.y + y * scale, source.z};

    // [I] With the point straight above or below the listener (A of length 0) the exe's scale is 0 / 0 or x / 0 and its
    // point not a number; the engine keeps the previous point (and takes the source's height), T334
    if (std::isfinite(result.x) && std::isfinite(result.y))
        perceived = result;
    else
        perceived.z = source.z;
}

// ---- Probes that follow another ----

// 0x5CD610: the probe takes the leader's listener, keeps its own distance from it on the leader's direction, and the
// leader's result and paths; its cutoff is left as it was
void Propagation::follow(Probe& probe, const Probe& leader, f32 dt) const {
    if (leader.result == kResultNoPath || leader.result == kResultClearLine) {
        probe.leader = nullptr;
        return;
    }

    probe.timer = dt + probe.timer;
    if (config_.followTime < probe.timer) probe.leader = nullptr;

    probe.listener = leader.listener;
    const Gear::Vec3 toSource = probe.source - probe.listener;
    probe.distance = std::sqrt(toSource.x * toSource.x + toSource.y * toSource.y + toSource.z * toSource.z);

    const Gear::Vec3 own = probe.perceived - probe.listener;
    const f32 ownLength = std::sqrt(own.x * own.x + own.y * own.y + own.z * own.z);
    Gear::Vec3 theirs = leader.perceived - leader.listener;
    const f32 theirLength = std::sqrt(theirs.x * theirs.x + theirs.y * theirs.y + theirs.z * theirs.z);

    if (theirLength > kShortestDirection) {
        const f32 inverse = 1.0f / theirLength;
        theirs = {inverse * theirs.x, inverse * theirs.y, inverse * theirs.z};
    } else {
        theirs = {};
    }

    probe.perceived = {probe.listener.x + theirs.x * ownLength, probe.listener.y + theirs.y * ownLength,
                       theirs.z * ownLength + probe.listener.z};
    probe.result = leader.result;

    // 0x5E7800: the leader's paths come with it
    auto copyPath = [&](int pathIndex) {
        probe.paths[pathIndex].count = leader.paths[pathIndex].count;
        for (u32 k = 0; k < probe.paths[pathIndex].count; k++)
            probe.paths[pathIndex].samples[k] = leader.paths[pathIndex].samples[k];
    };

    if (probe.result == kResultFirstPath) {
        copyPath(0);
    } else if (probe.result == kResultSecondPath) {
        copyPath(1);
    } else if (probe.result == kResultBothPaths) {
        copyPath(0);
        copyPath(1);
    }
}

// 0x5CF960: the first leader both results are paths of and whose direction from the listener is within the config's angle
// of the probe's is followed; the probe that finds none leads
void Propagation::join(Probe& probe, std::vector<Probe*>& leaders) {
    probe.leader = nullptr;

    for (Probe* leader : leaders) {
        if (leader->result >= kResultClearLine || probe.result >= kResultClearLine) continue;

        const Gear::Vec3 leaderDirection = leader->listener - leader->perceived;
        const Gear::Vec3 ownDirection = leader->listener - probe.perceived;
        const f32 product =
            (leaderDirection.y * leaderDirection.y + leaderDirection.x * leaderDirection.x +
             leaderDirection.z * leaderDirection.z) *
            (ownDirection.x * ownDirection.x + ownDirection.y * ownDirection.y + ownDirection.z * ownDirection.z);
        f32 angle;

        if (product > 0.0f) {
            const f32 cosine = (ownDirection.x * leaderDirection.x + ownDirection.y * leaderDirection.y +
                                ownDirection.z * leaderDirection.z) /
                               std::sqrt(product);

            angle = angleOfCosine(cosine);
        } else {
            angle = std::acos(0.0f);
        }

        if (angle * kRadiansToDegrees < config_.followAngle) {
            release(probe);  // the query holder goes back (the path objects are reset too, 0x5E77E0)
            probe.leader = leader;
            probe.fresh = true;
            probe.state = kProbeWaiting;
            probe.timer = 0;

            return;
        }
    }

    leaders.push_back(&probe);
    probe.leading = true;
}

// 0x5CE1D0's part: the holder goes back to the pool
void Propagation::release(Probe& probe) {
    if (probe.holder) {
        ++holders_;
        probe.holder = false;
    }
}

// ---- The worlds the probes use in the sound-only tools ----

PropagationWorld::PropagationWorld(const LyN::BigFile::Library& library, const LyN::K3D::Scene& scene,
                                   const std::vector<u32>& worlds) {
    previous_ = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics_);
    physics_.queries = &queries_;

    for (u32 world : worlds)
        for (auto& modifier : LyN::NavigationModifier::Modifier::loadWorld(library, world, editor_))
            nav_.push_back(std::move(modifier));

    for (const LyN::K3D::SceneMotionObject& motionObject : scene.motionObjects) {
        try {
            bodies_.push_back(LyN::Motion::Modifier::level(library, motionObject.mtnKey, motionObject.objectKey,
                                                           motionObject.transform));
        } catch (const Gear::LoadError& error) {
            Gear::logCoded("Sound", Gear::Severity::Warning, kMotionLoadWarning, "motion $k%08X: %s",
                           motionObject.mtnKey, error.what());
        }
    }
}

PropagationWorld::~PropagationWorld() {
    bodies_.clear();
    nav_.clear();
    LyN::Motion::Physics::setInstance(previous_);
}

// ---- The propagation's part of the sound system ----

// The position a set instance has (+0x3C, 0x5D5CE0): once the filter insert gave it a probe (the instance's flag
// 0x80000) the probe's perceived point (0x5CF260), else the instance's own
Gear::Vec3 System::soundPosition(const Instance& instance, const SetPlay& setPlay) const {
    return setPlay.probeListed ? setPlay.propagation.perceived : instance.params.position;
}

// 0x5CD8E0: where an object is, or its bone: bone 0xFF the object's position (the transform block's +0x80); another the
// translation of that bone's world matrix when the object has a skeleton modifier (the first of class 6 that applies,
// 0x6338D0) that knows the bone (0x635660, 0x6379F0). False, and `out` left as it was, otherwise.
bool System::objectPoint(OBJRef* ref, u32 bone, Gear::Vec3& out) const {
    const LyN::Objects::GameObject* object = LyN::Objects::GameObject::resolve(ref);
    if (!object) return false;

    if (bone == Propagation::kNoBone) {
        out = object->posGet();
        return true;
    }

    LyN::Skeleton::Modifier* skeleton = nullptr;
    for (size_t i = 0; LyN::Objects::Modifier* modifier = object->modifier(LyN::Skeleton::kComponent, i); i++) {
        if (modifier->applied()) {
            skeleton = static_cast<LyN::Skeleton::Modifier*>(modifier);
            break;
        }
    }

    if (!skeleton || skeleton->skeleton().find(bone) == -1) return false;

    const Gear::Mat4 boneWorld = object->matrix * skeleton->bone(bone);
    out = {boneWorld.at(0, 3), boneWorld.at(1, 3), boneWorld.at(2, 3)};

    return true;
}

// 0x5D0790: each instance probe's source is its instance's place and each keyed probe's its object's (or bone's), taken
// every update; a probe that has not completed a cycle is heard where its source is
void System::probeSources() {
    for (auto& instance : instances_) {
        if (instance->ended) continue;

        for (SetPlay& setPlay : instance->sets) {
            if (!setPlay.probeListed) continue;

            setPlay.propagation.source = instance->params.position;
            if (!setPlay.propagation.completed) setPlay.propagation.perceived = setPlay.propagation.source;
        }
    }

    for (auto& keyedProbe : keyed_) {
        objectPoint(keyedProbe->ref, keyedProbe->bone, keyedProbe->probe.source);
        if (!keyedProbe->probe.completed) keyedProbe->probe.perceived = keyedProbe->probe.source;
    }
}

// 0x5CDCA0: every probe that steps is let go of its leader, the leader list emptied, and each one that has completed a
// cycle since it last followed (0x5CE550's state 6) draws a leader again, in the order of the list
void System::probeFollowers() {
    leaders_.clear();

    for (Propagation::Probe* probe : probes_) {
        probe->leader = nullptr;
        probe->leading = false;
        if (probe->completed && !probe->fresh) propagation_.join(*probe, leaders_);
    }
}

// SLib's propagation update (0x5CD310, docs/formats/sound.md, Field cutoff and propagation): the probes' places taken, the
// probes that step themselves stepped (or, following a leader, moved by it), the followers of a keyed probe given its place
// and cutoff, the leaders drawn every few seconds and the grace list counted down.
void System::propagationUpdate(f32 dt) {
    if (instanceProbes_ == 0 && keyed_.empty()) return;  // 0x5CD310's first test: no probe, no step, no timers

    probeSources();

    // The listener (0x5CD310: its object's position, the environment listener, plus the config's height)
    Gear::Vec3 listener = listener_.position;
    listener.z += propagation_.config().listenerHeight;

    // The probes that step: those without a leader step themselves, those with one are moved by it
    for (Propagation::Probe* probe : probes_) {
        if (!probe->leader)
            propagation_.step(*probe, listener, dt, leaders_);
        else
            propagation_.follow(*probe, *probe->leader, dt);
    }

    // The followers of a keyed probe sit where it does, plus their own offset from its source, and share its cutoff
    for (Propagation::Probe* follower : followers_) {
        const KeyedProbe* keyedProbe = keyedFind(follower->keyObject, follower->keyBone);
        if (!keyedProbe) continue;

        follower->perceived = keyedProbe->probe.perceived + (follower->source - keyedProbe->probe.source);
        follower->cutoff = keyedProbe->probe.cutoff;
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
