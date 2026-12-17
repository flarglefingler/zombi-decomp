// ShadowPool: which shadowed spots get a shadow map this frame. The exe keeps 24, 6 and 1 maps for the levels 0, 1 and
// 2 (K3D/ShadowMapPool.h) and, at the start of the view's shadow pass (0x4B3F30 -> 0x49CF40), gives each shadowed spot
// of the view's deferred list (0x4A93C0: render mask 0x4000, in the order the view collected them) a map of its level
// while one is left; a light that finds none is drawn unshadowed, with no shaft (0x4AFD20, 0x4AEF60: 0x4B4950 fails).
// Every update tick lets go of every map (0x476DD0 -> 0x49D5C0), so the lights' order alone decides who loses.
// Specified by docs/formats/lighting.md (Spot shadow maps).

#include <algorithm>

#include "Gear/Logging/Trace.h"
#include "K3D/SectorItems.h"
#include "K3D/WorldVisuals.h"
#include "Render/Metal/RendererImpl.h"

namespace Host::Render {

namespace {

constexpr u32 kDeferredListMask = 0x4000;  // render mask: the view's deferred list (the only one 0x49CF40 walks)

}  // namespace

// Where the view's collection puts a light in its lists (0x47D820): the first pair of its sectors that holds it, then
// its place in that pair's sector array (K3D/SectorItems.h: the items sorted by view distance, which is 10000 for a
// light, the later registered of equal ones first). A view that sees every sector (no sector worlds) keeps the lights'
// own order.
u64 Renderer::Impl::lightCollectionRank(size_t light) const {
    if (!sectorSystem || sectorView.everything || light >= lightPair.size() || light >= lightObjects.size() ||
        light >= lightSources.size())
        return 0;

    const i32 pair = lightPair[light];
    if (pair < 0 || size_t(pair) >= sectorView.pairs.size()) return LyN::K3D::kNoCollectionRank;

    const u16 sector = sectorView.pairs[size_t(pair)].sector;
    const i32 index =
        sectorSystem->items().indexOf(sector, LyN::K3D::sectorItemKey(lightObjects[light], lightSources[light].ligKey));
    return index < 0 ? LyN::K3D::kNoCollectionRank : LyN::K3D::collectionRank(u32(pair), u32(index));
}

// 0x476DD0 (the update tick: every map let go of) and 0x47F210 (the draw frame), then 0x49CF40's loop over the view's
// deferred list: a shadowed spot with a level (+0x93, not -1) takes a map of its level (0x4A0500). The maps of lights
// not in the list (a sector or the frustum leaves them out, a render mask without 0x4000) are no one's business of the
// pool: the exe draws none of them, the engine keeps drawing what it did.
void Renderer::Impl::assignShadowMaps(const Frustum& frustum) {
    shadowPool.updateTick();
    shadowPool.drawFrame();

    struct Candidate {
        size_t job;
        u64 rank;
    };

    std::vector<Candidate> order;
    for (size_t i = 0; i < shadowJobs.size(); i++) {
        ShadowJob& job = shadowJobs[i];
        job.lost = false;
        if (job.light >= lightRenderMask.size() || !(lightRenderMask[job.light] & kDeferredListMask)) continue;
        if (job.light < lightHidden.size() && lightHidden[job.light]) continue;  // not collected by the view

        // A view that sees every sector (no sector worlds) has no traversal to leave a light out: the light's volume
        // against the view's frustum decides, as the forward list's collection does
        if ((!sectorSystem || sectorView.everything) && job.light < lightBounds.size()) {
            const LightBounds& bounds = lightBounds[job.light];
            if (bounds.box ? !frustum.overlapsBox(bounds.min, bounds.max)
                           : !frustum.overlaps(bounds.min, bounds.radius))
                continue;
        }

        order.push_back({i, lightCollectionRank(job.light)});
    }

    std::stable_sort(order.begin(), order.end(),
                     [](const Candidate& left, const Candidate& right) { return left.rank < right.rank; });

    // Runtime player spots already have individual texture-array slices. The
    // single-player pool only budgets one full-size map. Charge it once and
    // keep the other beams on their own slices, including their projected masks.
    constexpr u32 kTorch = 0x44D0529D, kScanner = 0x36000950;
    u32 playerBeams = 0;
    u32 asked[LyN::K3D::ShadowMapPool::kLevels] = {};
    std::string lostNames;
    for (const Candidate& candidate : order) {
        ShadowJob& job = shadowJobs[candidate.job];
        const bool playerBeam = candidate.job >= sceneLights.shadowJobs &&
            (lightObjects[job.light] == kTorch || lightObjects[job.light] == kScanner);
        if (playerBeam) {
            // A distant player's beam can still reach the room in view. Reduce
            // its resolution with distance but never fade away wall occlusion.
            job.fade = 1.0f;
            if (job.level < 0) {
                job.level = 0;
                job.wantedResolution = kShadowSize / 4;
            }
            if (++playerBeams > 1) continue;
        }
        if (job.level < 0) continue;  // 0x49CF40 leaves a light without a level alone

        asked[LyN::K3D::ShadowMapPool::poolOf(job.level)]++;
        LyN::K3D::ShadowMapPool::Map map;
        if (shadowPool.acquire(candidate.job, job.level, map)) {
            bool stale = false;
            shadowPool.drawn(candidate.job, stale);  // 0x4AF9E0 draws the map the frame it is given
        } else if (!playerBeam) {
            job.lost = true;
            if (library && job.light < lightObjects.size()) lostNames += " " + library->nameOf(lightObjects[job.light]);
        }
    }

    applyShadowResolutions();

    if (Gear::traceOn(Gear::Channel::ShadowPool)) {  // ZD_LOG_SHADOW_POOL, when it changes
        char line[256];
        std::snprintf(line, sizeof(line),
                      "shadow pool: level 0 %u of %u, level 1 %u of %u, level 2 %u of %u; without:", asked[0],
                      LyN::K3D::ShadowMapPool::kMapCounts[0], asked[1], LyN::K3D::ShadowMapPool::kMapCounts[1],
                      asked[2], LyN::K3D::ShadowMapPool::kMapCounts[2]);
        const std::string text = std::string(line) + (lostNames.empty() ? " none" : lostNames) +
                                 " player beams: " + std::to_string(playerBeams);
        if (text != loggedShadowPool) {
            Gear::traceWrite(Gear::Channel::ShadowPool, "%s\n", text.c_str());
            loggedShadowPool = text;
        }
    }
}

}  // namespace Host::Render
