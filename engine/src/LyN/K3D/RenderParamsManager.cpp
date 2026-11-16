#include "K3D/RenderParamsManager.h"

#include <algorithm>
#include <cmath>

#include "K3D/Scene.h"

namespace LyN::K3D {

namespace {
// The views a block applies to: its viewports byte (+2) when its groups have bit 0, else every view
u32 viewMask(const RenderParamsManager::Block& b) { return (b.groups & 1) ? b.viewports : 0xFFu; }

// The groups whose volumes raise the composite's priority (0x6AC490's colours, fog, bloom and grade branches)
constexpr u32 kColoursGroup = 0x2, kFogGroup = 0x4, kBloomGroup = 0x80, kGradeGroup = 0x400;

// The effect switches that bloom's and the grade's branches test on each volume (settings +0x518)
constexpr u32 kBloomEffect = 0x1, kGradeEffect = 0x10;
}  // namespace

void RenderParamsManager::globalAdd(const Block* block) {
    // 0x6A68C0
    if (std::find(globals_.begin(), globals_.end(), block) == globals_.end()) globals_.push_back(block);
}

void RenderParamsManager::blockForget(const Block* block) {
    // 0x6ABC10: out of the list; each view's group entry that shows it shows the defaults
    std::erase(globals_, block);
    for (View& v : views_)
        for (u32 g = 0; g < kGroups; ++g)
            if (v.source[g] == block) {
                v.source[g] = &defaults_;
                v.fades[g].to = defaults_.key;  // (the fade's clock goes on)
            }
}

void RenderParamsManager::setVolumes(const std::vector<SceneRenderParams>& renderParams) {
    // The volumes the level applies at load (0x63EBC0): the objects' blocks with boxes. [I] A script can't
    // switch one (deviations.md T165 (3))
    volumes_.clear();
    for (u32 i = 0; i < renderParams.size(); ++i) {
        const SceneRenderParams& rp = renderParams[i];
        if (!rp.params.hasBox || !rp.params.applied) continue;
        Volume& v = volumes_.emplace_back();
        v.index = i;
        v.key = rp.objectKey;
        v.priority = rp.params.settings.priority;
        v.layer = rp.params.settings.layer;
        v.viewports = rp.params.settings.viewports;
        v.groups = rp.params.settings.groups;
        v.effects = rp.params.settings.post.effects;
        v.worldToLocal = rp.transform.inverse();
        std::copy(rp.params.boxNear, rp.params.boxNear + 3, v.nearBox);
        std::copy(rp.params.boxFar, rp.params.boxFar + 3, v.farBox);
    }
}

f32 RenderParamsManager::boxWeight(const Gear::Mat4& worldToLocal, const f32 nearBox[3], const f32 farBox[3],
                                   Gear::Vec3 p) {
    // 0x747600
    const Gear::Vec3 q = worldToLocal.transformPoint(p);
    const f32 a[3] = {std::fabs(q.x), std::fabs(q.y), std::fabs(q.z)};
    f32 w = 1;

    for (int i = 0; i < 3; i++) {
        const f32 range = farBox[i] - nearBox[i];
        const f32 s =
            range > 0 ? std::clamp((farBox[i] - a[i]) / range, 0.0f, 1.0f) : (a[i] <= farBox[i] ? 1.0f : 0.0f);

        w = std::min(w, s);
    }

    return w;
}

f32 RenderParamsManager::stackByLayer(std::vector<Stacked>& volumes) {
    // 0x6ACED0: sorted by layer, highest first (0x6A5B60); a layer's weights sum to its total (a layer's
    // volumes count even at weight 0); each layer then only covers what the layers above left
    std::stable_sort(volumes.begin(), volumes.end(),
                     [](const Stacked& a, const Stacked& b) { return a.layer > b.layer; });
    f32 layerSum[256] = {};
    for (const Stacked& v : volumes) layerSum[v.layer] += v.weight;
    f32 acc = 0, rem = 1;
    int cur = -1;
    for (Stacked& v : volumes) {
        if (cur == -1) {
            cur = v.layer;
        } else if (v.layer < cur) {
            acc += layerSum[cur] * rem;
            rem = std::max(0.0f, 1.0f - acc);
            cur = v.layer;
        }

        v.weight *= rem;
    }

    f32 total = 0;
    for (const Stacked& v : volumes) total += v.weight;
    if (total > 0)
        for (Stacked& v : volumes) v.weight /= total;

    return std::min(total, 1.0f);
}

void RenderParamsManager::buildComposite(u32 index, Gear::Vec3 camera) {
    // 0x48A7A0: the composite reset to priority 0, viewports 0xFF and no groups, then 0x6ACED0 weights the
    // volumes at the view's camera and 0x6AC490 takes the header from each group's volumes
    Composite& c = views_[index].composite;
    c.priority = 0;
    c.viewports = 0xFF;
    c.groups = 0;
    c.strength.fill(1.0f);
    c.shares.clear();
    if (volumes_.empty()) return;

    std::vector<f32> weights(volumes_.size());
    for (size_t i = 0; i < volumes_.size(); ++i) {
        const Volume& v = volumes_[i];
        weights[i] = boxWeight(v.worldToLocal, v.nearBox, v.farBox, camera);
    }

    std::vector<Stacked> stacked;
    for (u32 g = 0; g < kGroups; ++g) {
        // The group's volumes with a weight (0x6ACED0 lists a volume in each group its block claims)
        stacked.clear();
        for (size_t i = 0; i < volumes_.size(); ++i)
            if ((volumes_[i].groups & (1u << g)) && weights[i] > 0)
                stacked.push_back({u32(i), volumes_[i].layer, weights[i]});
        if (stacked.empty()) continue;
        c.strength[g] = stackByLayer(stacked);
        c.groups |= 1u << g;
        for (const Stacked& s : stacked) c.shares.push_back({u8(g), volumes_[s.tag].index, s.weight});

        // 0x6AC490's branches, the composite's +4 (a layer) 0 at each group's start. Group 0 gives the
        // viewports byte of the last of its stacked volumes with a layer above that and a share (known bug #198);
        // colours and fog raise the priority with every volume of the group, bloom and the grade with
        // those that have their effect on
        const u32 bit = 1u << g;
        for (const Stacked& s : stacked) {
            const Volume& v = volumes_[s.tag];
            if (g == 0 && 0 < v.layer && 0.0f < s.weight) c.viewports = v.viewports;
            const bool counts = bit == kColoursGroup || bit == kFogGroup ||
                                (bit == kBloomGroup && (v.effects & kBloomEffect)) ||
                                (bit == kGradeGroup && (v.effects & kGradeEffect));

            if (counts) c.priority = std::max(c.priority, v.priority);
        }
    }
}

f32 RenderParamsManager::blendFactor(f32 now, const Fade& f, f32 toStrength) {
    // 0x6A6940's blend loop: t = (now - start) / max(duration, 0.001), 1 once past or for a duration of 0,
    // and t * lerp(from strength, to strength, t), the snapshot's strength being 1
    const f32 duration = f.duration <= 0.001f ? 0.001f : f.duration;
    f32 t = std::max((now - f.start) / duration, 0.0f);
    if (t > 1.0f || f.duration == 0.0f) t = 1.0f;

    return t * (1.0f + (toStrength - 1.0f) * t);
}

void RenderParamsManager::viewUpdate(u32 index, f32 now, Gear::Vec3 camera) {
    // 0x6A6940
    View& v = views_[index];
    const u32 viewBit = 1u << index;

    // The output the view showed at the last update, which a switch now copies (0x6A7C50): the composite as it was
    const Composite before = v.composite;
    const f32 before_now = v.now;

    // The composite, registered after the world blocks (0x6A68C0) like any block
    buildComposite(index, camera);
    Block& composite = compositeBlocks_[index];
    composite.key = kCompositeKey;
    composite.priority = v.composite.priority;
    composite.viewports = u8(v.composite.viewports);
    composite.groups = v.composite.groups;
    composite.fadeIn = composite.fadeOut = 0;  // (the reset's: 0x48A7A0)
    std::vector<const Block*> list = globals_;
    list.push_back(&composite);

    // The highest priority of each group among the blocks this view sees
    std::array<u8, kGroups> best{};
    for (const Block* b : list) {
        if (!(viewMask(*b) & viewBit)) continue;
        for (u32 g = 0; g < kGroups; ++g)
            if ((b->groups & (1u << g)) && best[g] <= b->priority) best[g] = b->priority;
    }

    // Rose or held (the incoming block's fade-in) or fell (the outgoing one's fade-out)
    std::array<bool, kGroups> rising{};
    for (u32 g = 0; g < kGroups; ++g) {
        rising[g] = best[g] >= v.priority[g];
        v.priority[g] = best[g];
    }

    // The defaults first, then the list. [I] The blocks' per-view "changed" bits (+0x14 + view * 4,
    // all set when a block is made, a group's cleared when it takes it) aren't kept: they would only
    // start a fade again for a block that already shows the group, which no block does before its
    // first take
    auto take = [&](const Block* b) {
        if (!(viewMask(*b) & viewBit)) return;
        for (u32 g = 0; g < kGroups; ++g) {
            if (!(b->groups & (1u << g)) || b->priority != best[g] || v.source[g] == b) continue;
            const Block* old = v.source[g] ? v.source[g] : &defaults_;
            Fade& f = v.fades[g];

            // 0x6A7C50: what the group showed at the last update is what the new blend starts from: the block it
            // was going to, in as far as its own blend had got, over the origin that one started from
            if (v.source[g]) {
                const bool wasComposite = f.to == kCompositeKey;
                const f32 shown = blendFactor(before_now, f, wasComposite ? before.strength[g] : 1.0f);
                if (shown <= 0.0f) {
                    // (nothing of the block yet: the origin stays)
                } else {
                    auto origin = std::make_shared<Origin>();
                    origin->key = f.to;
                    if (wasComposite)
                        for (const Share& share : before.shares)
                            if (share.group == g) origin->shares.push_back(share);
                    if (shown < 1.0f) {
                        origin->from = f.origin;
                        origin->b = shown;
                    }

                    f.origin = std::move(origin);
                }
            } else {
                f.origin = nullptr;  // (the defaults)
            }

            f.duration = rising[g] ? b->fadeIn : old->fadeOut;
            f.start = now;
            f.from = old->key;
            f.to = b->key;
            v.source[g] = b;
        }
    };

    take(&defaults_);
    for (const Block* b : list) take(b);
    v.now = now;
    v.updated = true;
}

}  // namespace LyN::K3D
