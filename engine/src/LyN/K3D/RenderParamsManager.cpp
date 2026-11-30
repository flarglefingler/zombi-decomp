#include "K3D/RenderParamsManager.h"

#include <algorithm>
#include <cmath>

#include "K3D/Scene.h"

// K3D_RenderParamsManager: the render-parameter blocks a frame registers, the level's volumes and their composite
// (weights, layers, shares), and each view's timed cross-fades between the blocks its groups show. See
// RenderParamsManager.h.
// Was: render_params_manager.cpp.

namespace LyN::K3D {

namespace {
// The viewports mask of a block that applies to every view
constexpr u32 kEveryViewMask = 0xFFu;

// The groups whose volumes raise the composite's priority (0x6AC490's colours, fog, bloom and grade branches)
constexpr u32 kColoursGroup = 0x2;
constexpr u32 kFogGroup = 0x4;
constexpr u32 kBloomGroup = 0x80;
constexpr u32 kGradeGroup = 0x400;

// The effect switches that bloom's and the grade's branches test on each volume (settings +0x518)
constexpr u32 kBloomEffect = 0x1;
constexpr u32 kGradeEffect = 0x10;

// The layers a volume can have (its layer is a byte): the stack's per-layer sums
constexpr u32 kLayerCount = 256;

// The shortest fade the blend divides by (0x6A6940's blend loop: max(duration, 0.001))
constexpr f32 kMinimumFadeDuration = 0.001f;

// The views a block applies to: its viewports byte (+2) when its groups have bit 0, else every view
u32 viewMask(const RenderParamsManager::Block& block) { return (block.groups & 1) ? block.viewports : kEveryViewMask; }
}  // namespace

void RenderParamsManager::globalAdd(const Block* block) {
    // 0x6A68C0
    if (std::find(globals_.begin(), globals_.end(), block) == globals_.end()) globals_.push_back(block);
}

void RenderParamsManager::blockForget(const Block* block) {
    // 0x6ABC10: out of the list; each view's group entry that shows it shows the defaults
    std::erase(globals_, block);
    std::erase(frameComposites_, block);
    for (View& view : views_) {
        for (u32 group = 0; group < kGroups; ++group) {
            if (view.source[group] == block) {
                view.source[group] = &defaults_;
                view.fades[group].to = defaults_.key;  // (the fade's clock goes on)
            }
        }
    }
}

void RenderParamsManager::setVolumes(const std::vector<SceneRenderParams>& renderParams) {
    // The objects' blocks with boxes. A volume is in the list from the first frame's preparation (0x63B9C0 ->
    // 0x63D8B0 -> 0x747380) when its block is applied (the header's bit 0, 0x63EBC0, the modifier's flag 2 that
    // 0x63D8B0 tests) and its object applies (control 0x400, which 0x602FE0 tests): the 11 of the data's 338 that
    // aren't never register, and nothing names them to apply them. [I] It's taken as registered at load, where the
    // exe's registers at the preparation of its object's first active frame (its sectors active)
    volumes_.clear();
    for (u32 i = 0; i < renderParams.size(); ++i) {
        const SceneRenderParams& sceneParams = renderParams[i];
        if (!sceneParams.params.hasBox) continue;

        Volume& volume = volumes_.emplace_back();
        volume.active = sceneParams.params.applied && sceneParams.objectApplied;
        volume.index = i;
        volume.key = sceneParams.objectKey;
        volume.priority = sceneParams.params.settings.priority;
        volume.layer = sceneParams.params.settings.layer;
        volume.viewports = sceneParams.params.settings.viewports;
        volume.groups = sceneParams.params.settings.groups;
        volume.effects = sceneParams.params.settings.post.effects;
        volume.worldToLocal = sceneParams.transform.inverse();
        std::copy(sceneParams.params.boxNear, sceneParams.params.boxNear + 3, volume.nearBox);
        std::copy(sceneParams.params.boxFar, sceneParams.params.boxFar + 3, volume.farBox);
    }
}

void RenderParamsManager::volumeActiveSet(u32 objectKey, bool active) {
    // 0x747420 / 0x747380 (the list's entries are the volume's modifier, here its object)
    for (Volume& volume : volumes_)
        if (volume.key == objectKey) volume.active = active;
}

f32 RenderParamsManager::boxWeight(const Gear::Mat4& worldToLocal, const f32 nearBox[3], const f32 farBox[3],
                                   Gear::Vec3 point) {
    // 0x747600
    const Gear::Vec3 local = worldToLocal.transformPoint(point);
    const f32 absolute[3] = {std::fabs(local.x), std::fabs(local.y), std::fabs(local.z)};
    f32 weight = 1;

    for (int i = 0; i < 3; i++) {
        const f32 range = farBox[i] - nearBox[i];

        // (a nested ternary: the if chain compiles to other instructions)
        const f32 axisWeight = range > 0 ? std::clamp((farBox[i] - absolute[i]) / range, 0.0f, 1.0f)
                                         : (absolute[i] <= farBox[i] ? 1.0f : 0.0f);

        weight = std::min(weight, axisWeight);
    }

    return weight;
}

f32 RenderParamsManager::stackByLayer(std::vector<Stacked>& volumes) {
    // 0x6ACED0: sorted by layer, highest first (0x6A5B60); a layer's weights sum to its total (a layer's
    // volumes count even at weight 0); each layer then only covers what the layers above left
    std::stable_sort(volumes.begin(), volumes.end(),
                     [](const Stacked& first, const Stacked& second) { return first.layer > second.layer; });
    f32 layerSum[kLayerCount] = {};
    for (const Stacked& volume : volumes) {
        layerSum[volume.layer] += volume.weight;
    }

    f32 covered = 0;
    f32 remaining = 1;
    int currentLayer = -1;

    for (Stacked& volume : volumes) {
        if (currentLayer == -1) {
            currentLayer = volume.layer;
        } else if (volume.layer < currentLayer) {
            covered += layerSum[currentLayer] * remaining;
            remaining = std::max(0.0f, 1.0f - covered);
            currentLayer = volume.layer;
        }

        volume.weight *= remaining;
    }

    f32 total = 0;
    for (const Stacked& volume : volumes) {
        total += volume.weight;
    }

    if (total > 0) {
        for (Stacked& volume : volumes) {
            volume.weight /= total;
        }
    }

    return std::min(total, 1.0f);
}

void RenderParamsManager::buildComposite(u32 index, Gear::Vec3 camera) {
    // 0x48A7A0: the composite reset to priority 0, viewports 0xFF and no groups, then 0x6ACED0 weights the
    // volumes at the view's camera and 0x6AC490 takes the header from each group's volumes
    Composite& composite = views_[index].composite;
    composite.priority = 0;
    composite.viewports = kAllViewports;
    composite.groups = 0;
    composite.strength.fill(1.0f);
    composite.shares.clear();
    if (volumes_.empty()) return;

    std::vector<f32> weights(volumes_.size());
    for (size_t i = 0; i < volumes_.size(); ++i) {
        const Volume& volume = volumes_[i];
        weights[i] = volume.active ? boxWeight(volume.worldToLocal, volume.nearBox, volume.farBox, camera) : 0.0f;
    }

    std::vector<Stacked> stacked;
    for (u32 group = 0; group < kGroups; ++group) {
        // The group's volumes with a weight (0x6ACED0 lists a volume in each group its block claims)
        stacked.clear();
        for (size_t i = 0; i < volumes_.size(); ++i) {
            if ((volumes_[i].groups & (1u << group)) && weights[i] > 0) {
                stacked.push_back({u32(i), volumes_[i].layer, weights[i]});
            }
        }

        if (stacked.empty()) continue;

        composite.strength[group] = stackByLayer(stacked);
        composite.groups |= 1u << group;
        for (const Stacked& entry : stacked) {
            composite.shares.push_back({u8(group), volumes_[entry.tag].index, entry.weight});
        }

        // 0x6AC490's branches, the composite's +4 (a layer) 0 at each group's start. Group 0 gives the
        // viewports byte of the last of its stacked volumes with a layer above that and a share (known bug #198);
        // colours and fog raise the priority with every volume of the group, bloom and the grade with
        // those that have their effect on
        const u32 bit = 1u << group;
        for (const Stacked& entry : stacked) {
            const Volume& volume = volumes_[entry.tag];
            if (group == 0 && 0 < volume.layer && 0.0f < entry.weight) composite.viewports = volume.viewports;

            const bool counts = bit == kColoursGroup || bit == kFogGroup ||
                                (bit == kBloomGroup && (volume.effects & kBloomEffect)) ||
                                (bit == kGradeGroup && (volume.effects & kGradeEffect));

            if (counts) composite.priority = std::max(composite.priority, volume.priority);
        }
    }
}

f32 RenderParamsManager::blendFactor(f32 now, const Fade& fade, f32 toStrength) {
    // 0x6A6940's blend loop: t = (now - start) / max(duration, 0.001), 1 once past or for a duration of 0,
    // and t * lerp(from strength, to strength, t), the snapshot's strength being 1
    const f32 duration = fade.duration <= kMinimumFadeDuration ? kMinimumFadeDuration : fade.duration;
    f32 t = std::max((now - fade.start) / duration, 0.0f);
    if (t > 1.0f || fade.duration == 0.0f) t = 1.0f;

    return t * (1.0f + (toStrength - 1.0f) * t);
}

void RenderParamsManager::viewUpdate(u32 index, f32 now, Gear::Vec3 camera) {
    // 0x6A6940
    View& view = views_[index];
    const u32 viewBit = 1u << index;

    // The output the view showed at the last update, which a switch now copies (0x6A7C50): the composites as they were
    const std::array<Composite, kViews> before = view.shared;
    const f32 beforeNow = view.now;

    // The composite, registered after the world blocks and the composites of the views updated before this one
    // (0x6A68C0, once a block): the list is shared by the frame's views, so a block of an earlier view's composite
    // whose viewports byte has this view's bit competes in it too
    buildComposite(index, camera);
    Block& compositeBlock = compositeBlocks_[index];
    compositeBlock.key = compositeKey(index);
    compositeBlock.priority = view.composite.priority;
    compositeBlock.viewports = u8(view.composite.viewports);
    compositeBlock.groups = view.composite.groups;
    compositeBlock.fadeIn = compositeBlock.fadeOut = 0;  // (the reset's: 0x48A7A0)
    if (std::find(frameComposites_.begin(), frameComposites_.end(), &compositeBlock) == frameComposites_.end())
        frameComposites_.push_back(&compositeBlock);

    std::vector<const Block*> blocks = globals_;
    blocks.insert(blocks.end(), frameComposites_.begin(), frameComposites_.end());

    // The composites those blocks stand for, as they are now
    view.shared = {};
    for (const Block* block : frameComposites_) {
        const u32 owner = compositeView(block->key);
        view.shared[owner] = owner == index ? view.composite : views_[owner].composite;
    }

    // The highest priority of each group among the blocks this view sees
    std::array<u8, kGroups> best{};
    for (const Block* block : blocks) {
        if (!(viewMask(*block) & viewBit)) continue;

        for (u32 group = 0; group < kGroups; ++group) {
            if ((block->groups & (1u << group)) && best[group] <= block->priority) best[group] = block->priority;
        }
    }

    // Rose or held (the incoming block's fade-in) or fell (the outgoing one's fade-out)
    std::array<bool, kGroups> rising{};
    for (u32 group = 0; group < kGroups; ++group) {
        rising[group] = best[group] >= view.priority[group];
        view.priority[group] = best[group];
    }

    // The defaults first, then the list. [I] The blocks' per-view "changed" bits (+0x14 + view * 4,
    // all set when a block is made, a group's cleared when it takes it) aren't kept: they would only
    // start a fade again for a block that already shows the group, which no block does before its
    // first take
    auto take = [&](const Block* block) {
        if (!(viewMask(*block) & viewBit)) return;

        for (u32 group = 0; group < kGroups; ++group) {
            if (!(block->groups & (1u << group)) || block->priority != best[group] || view.source[group] == block) {
                continue;
            }

            const Block* previous = view.source[group] ? view.source[group] : &defaults_;
            Fade& fade = view.fades[group];

            // 0x6A7C50: what the group showed at the last update is what the new blend starts from: the block it
            // was going to, in as far as its own blend had got, over the origin that one started from
            if (view.source[group]) {
                const bool wasComposite = isComposite(fade.to);
                const Composite* wasShown = wasComposite ? &before[compositeView(fade.to)] : nullptr;
                const f32 shown = blendFactor(beforeNow, fade, wasShown ? wasShown->strength[group] : 1.0f);
                if (shown <= 0.0f) {
                    // (nothing of the block yet: the origin stays)
                } else {
                    auto origin = std::make_shared<Origin>();
                    origin->key = fade.to;
                    if (wasShown) {
                        for (const Share& share : wasShown->shares) {
                            if (share.group == group) origin->shares.push_back(share);
                        }
                    }

                    if (shown < 1.0f) {
                        origin->from = fade.origin;
                        origin->b = shown;
                    }

                    fade.origin = std::move(origin);
                }
            } else {
                fade.origin = nullptr;  // (the defaults)
            }

            fade.duration = rising[group] ? block->fadeIn : previous->fadeOut;
            fade.start = now;
            fade.from = previous->key;
            fade.to = block->key;
            view.source[group] = block;
        }
    };

    take(&defaults_);
    for (const Block* block : blocks) {
        take(block);
    }

    view.now = now;
    view.updated = true;
}

}  // namespace LyN::K3D
