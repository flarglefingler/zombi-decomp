// The lights: the scene's light list and the run-time objects' light items, tiled light culling,
// the forward light pick and the environment lights with their run-time captures.
#include "Render/Metal/renderer_impl.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

namespace {

LightBounds sphereBounds(Gear::Vec3 center, f32 radius) {
    LightBounds b;
    b.min = b.max = center;
    b.radius = radius;
    return b;
}

LightBounds coneBounds(Gear::Vec3 apex, Gear::Vec3 axis, f32 length, f32 angle) {
    LightBounds b;
    b.box = true;
    axis = Gear::normalize(axis);
    const f32 r1 = length * std::sin(angle), d1 = length * std::cos(angle);
    const f32 r2 = angle <= 1e-7f ? 0.0f : r1 - (length - d1) / std::tan(angle);
    const Gear::Vec3 span{std::sqrt(std::max(0.0f, 1.0f - axis.x * axis.x)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.y * axis.y)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.z * axis.z))};

    b.min = b.max = apex;
    const std::pair<f32, f32> discs[2] = {{d1, r1}, {length, r2}};
    for (auto [d, r] : discs) {
        const Gear::Vec3 c = apex + axis * d;
        b.min = {std::min(b.min.x, c.x - span.x * r), std::min(b.min.y, c.y - span.y * r),
                 std::min(b.min.z, c.z - span.z * r)};
        b.max = {std::max(b.max.x, c.x + span.x * r), std::max(b.max.y, c.y + span.y * r),
                 std::max(b.max.z, c.z + span.z * r)};
    }

    return b;
}

// Whether a light's bounds reach a draw's bounding sphere. Sphere against sphere is 0xB66E20
// (strictly closer than the sum of the radii). The cone's box against the sphere is 0xB79420,
// which keeps the original's slip: a sphere beyond the box's +x face restarts the squared
// distance instead of adding to it (known-bugs.md), so that test passes a little more often.
bool reaches(const LightBounds& b, Gear::Vec3 c, f32 r) {
    if (!b.box) {
        const Gear::Vec3 d = c - b.min;
        const f32 s = b.radius + r;
        return Gear::dot(d, d) < s * s;
    }

    f32 t = b.min.x - c.x, d2 = t > 0 ? t * t : 0.0f;
    if ((t = b.min.y - c.y) > 0) d2 += t * t;
    if ((t = b.min.z - c.z) > 0) d2 += t * t;
    if ((t = c.x - b.max.x) > 0) d2 = t * t;
    if ((t = c.y - b.max.y) > 0) d2 += t * t;
    if ((t = c.z - b.max.z) > 0) d2 += t * t;

    return d2 < r * r;
}

// Whether a light's bounds reach a draw's world box (the light volume's vt+0x4C): a sphere against the box
// is 0xB66C70 (the squared distance from its centre to the box, strictly below the radius squared), the cone's
// box against the box 0xB79390 (the boxes overlap, edges included).
bool reachesBox(const LightBounds& b, Gear::Vec3 lo, Gear::Vec3 hi) {
    if (!b.box) {
        const Gear::Vec3 c = b.min;
        f32 d2 = 0;
        if (lo.x - c.x > 0) d2 += (lo.x - c.x) * (lo.x - c.x);
        if (lo.y - c.y > 0) d2 += (lo.y - c.y) * (lo.y - c.y);
        if (lo.z - c.z > 0) d2 += (lo.z - c.z) * (lo.z - c.z);
        if (c.x - hi.x > 0) d2 += (c.x - hi.x) * (c.x - hi.x);
        if (c.y - hi.y > 0) d2 += (c.y - hi.y) * (c.y - hi.y);
        if (c.z - hi.z > 0) d2 += (c.z - hi.z) * (c.z - hi.z);

        return d2 < b.radius * b.radius;
    }

    return !(b.max.x < lo.x || hi.x < b.min.x || b.max.y < lo.y || hi.y < b.min.y || b.max.z < lo.z || hi.z < b.min.z);
}

}  // namespace

// An environment light: box (0x4B1490, a cubemap applied inside a box), spheric (0x4B30E0,
// inside a sphere) or infinite (0x4B1AB0, everywhere). The cubemap is picked per frame
// (prepareEnvLights: misc.z).
void Renderer::Impl::addEnvLight(const LyN::K3D::SceneLight& sl, LyN::K3D::Assets& assets) {
    const LyN::K3D::Light& l = *sl.light;
    GpuLight g{};
    g.position[0] = sl.position.x;
    g.position[1] = sl.position.y;
    g.position[2] = sl.position.z;
    g.normalAtt[0] = l.env.twist;  // the intensity is the view's (FrameUniforms.lighting.y)

    if (l.type == LyN::K3D::LightType::BoxEnv) {
        const Gear::Vec3 nearE = l.boxNear, farE = l.boxFar;
        g.info[0] = std::min(nearE.x, farE.x - 0.001f);
        g.info[1] = std::min(nearE.y, farE.y - 0.001f);
        g.info[2] = std::min(nearE.z, farE.z - 0.001f);
        g.direction[0] = farE.x;
        g.direction[1] = farE.y;
        g.direction[2] = farE.z;
        Gear::Mat4 toBox;  // rows: the object's unit axes
        for (int axis = 0; axis < 3; axis++) {
            Gear::Vec3 a =
                Gear::normalize({sl.transform.at(0, axis), sl.transform.at(1, axis), sl.transform.at(2, axis)});
            toBox.at(axis, 0) = a.x;
            toBox.at(axis, 1) = a.y;
            toBox.at(axis, 2) = a.z;
        }

        copyMatrix(toBox, g.shadowViewProj);
    } else if (l.type == LyN::K3D::LightType::SphericEnv) {
        // f4_LightInfo.xy (0x4B30E0): on the squared distance, 1 inside near', 0 at far
        const f32 farR = l.farRadius, nearR = std::min(l.nearRadius, farR - 0.001f);
        g.info[0] = -1.0f / (farR * farR - nearR * nearR);
        g.info[1] = -(g.info[0] * farR * farR);
    }

    g.misc[0] = u32(l.type);
    g.misc[1] = l.flags;
    EnvLight e;
    e.light = u32(lights.size());
    e.data = sl.light;
    e.name = assets.library().nameOf(sl.objectKey);
    if (l.env.cubemap) {
        if (id<MTLTexture> cube = texture(l.env.cubemap, assets); cube && cube.textureType == MTLTextureTypeCube)
            e.baked = cube;
    }

    e.capturePosition = sl.position + l.env.offset;
    e.reach = l.type == LyN::K3D::LightType::BoxEnv       ? boxReach(g)
              : l.type == LyN::K3D::LightType::SphericEnv ? l.farRadius
                                                          : -1.0f;
    envLights.push_back(e);
    lights.push_back(g);
}

// How far from its position a deferred light can add anything, for culling (< 0: nowhere).
f32 Renderer::Impl::lightReach(const GpuLight& g) {
    if (isEnvLight(g)) {  // nothing without a map this frame
        if (g.misc[2] == 0) return -1.0f;
        if (g.misc[0] == 6) return boxReach(g);
        if (g.misc[0] == 7) return std::sqrt(g.info[1] / -g.info[0]);  // far
        return 1e30f;  // infinite
    }

    return -g.info[1] / g.info[0];  // omni, spot: the far radius (distance attenuation is 0 beyond)
}

// A box environment light's reach: the farthest corner of its outer box.
f32 Renderer::Impl::boxReach(const GpuLight& g) {
    {
        Gear::Mat4 toBox;
        std::copy(g.shadowViewProj, g.shadowViewProj + 16, toBox.m);
        const Gear::Mat4 fromBox = toBox.inverse();
        const Gear::Vec3 origin = fromBox.transformPoint({0, 0, 0});
        f32 reach = 0;

        for (int c = 0; c < 8; c++) {
            const Gear::Vec3 corner{(c & 1) ? g.direction[0] : -g.direction[0],
                                    (c & 2) ? g.direction[1] : -g.direction[1],
                                    (c & 4) ? g.direction[2] : -g.direction[2]};

            reach = std::max(reach, Gear::length(fromBox.transformPoint(corner) - origin));
        }

        return reach;
    }
}

// Per 16x16 tile, the lights that reach it (zd/lighting/lightCulling.metal), for ps_Main_Lighting2D.
void Renderer::Impl::cullLights(id<MTLCommandBuffer> cb, const std::vector<GpuLight>& frameLights, const Camera& cam,
                                const Gear::Mat4& proj, u32 w, u32 h) {
    const u32 count = u32(std::min<size_t>(frameLights.size(), kMaxCulledLights));
    const u32 words = (count + 31) / 32;
    const u32 tilesX = (w + kLightTileSize - 1) / kLightTileSize, tilesY = (h + kLightTileSize - 1) / kLightTileSize;
    const NSUInteger bytes = std::max<NSUInteger>(NSUInteger(tilesX) * tilesY * words * sizeof(u32), 4);

    if (tileMasks.length < bytes) tileMasks = [device newBufferWithLength:bytes options:MTLResourceStorageModePrivate];
    if (count == 0) return;

    // Bounding spheres in view space, a little larger than the lights' reach so that depth
    // precision never drops a pixel the light touches.
    const Gear::Mat4 view = cam.view();
    std::vector<std::array<f32, 4>> bounds(count);
    for (u32 i = 0; i < count; i++) {
        const GpuLight& g = frameLights[i];
        const Gear::Vec3 c = view.transformPoint({g.position[0], g.position[1], g.position[2]});
        f32 reach = lightReach(g);

        if (i < lightRenderMask.size() && !(lightRenderMask[i] & 0x4000)) reach = -1;  // forward list only
        if (i < lightHidden.size() && lightHidden[i]) reach = -1;  // in no sector the view reaches
        bounds[i] = {c.x, c.y, c.z, reach < 0 ? -1.0f : reach * 1.01f + 0.05f + std::fabs(c.z) * 0.002f};
    }

    LightCullUniforms cu{};
    cu.proj[0] = proj.at(0, 0);
    cu.proj[1] = proj.at(1, 1);
    cu.proj[2] = proj.at(2, 2);  // depth = (A z + B) / -z, so view depth -z = B / (depth + A)
    cu.proj[3] = proj.at(2, 3);
    cu.viewport[0] = f32(w);
    cu.viewport[1] = f32(h);
    cu.viewport[2] = 1.0f / f32(w);
    cu.viewport[3] = 1.0f / f32(h);
    cu.counts[0] = count;
    cu.counts[1] = words;
    cu.counts[2] = tilesX;
    cu.counts[3] = debug.lightCulling ? 1 : 0;
    id<MTLComputeCommandEncoder> ce = beginCompute(cb, "light culling");
    [ce setComputePipelineState:lightCullPass];
    [ce setBytes:&cu length:sizeof(cu) atIndex:0];
    if (bounds.size() * sizeof(bounds[0]) <= 4096) {
        [ce setBytes:bounds.data() length:bounds.size() * sizeof(bounds[0]) atIndex:1];
    } else {
        // (a buffer of the frame's own: the spheres of more than 4 KiB's worth of lights are too many for setBytes)
        [ce setBuffer:frameBuffers.take(device, shFrameStamp, bounds.data(), bounds.size() * sizeof(bounds[0]))
               offset:0
              atIndex:1];
    }

    [ce setBuffer:tileMasks offset:0 atIndex:2];
    [ce setTexture:zReadRT atIndex:0];  // GBufferZRead
    [ce dispatchThreadgroups:MTLSizeMake(tilesX, tilesY, 1)
        threadsPerThreadgroup:MTLSizeMake(kLightTileSize, kLightTileSize, 1)];
    [ce endEncoding];
}

// An omni or spot light's constants (0x4AF640 / 0x4AFD20), without its shadow map.
GpuLight Renderer::Impl::makeLight(const LyN::K3D::Light& l, Gear::Vec3 position, Gear::Vec3 direction) {
    GpuLight g{};
    f32 intensity = std::fabs(l.multiplier);  // flag 8 lights also take the view's light factor (shader)
    Gear::Vec3 rgb = l.rgb();

    g.position[0] = position.x;
    g.position[1] = position.y;
    g.position[2] = position.z;
    g.position[3] = l.shadowParams[0];
    g.color[0] = rgb.x * intensity;
    g.color[1] = rgb.y * intensity;
    g.color[2] = rgb.z * intensity;
    g.color[3] = 1.0f;  // shadow distance fade: computed per frame by the engine, not decoded

    // Distance attenuation: full up to near, zero at far.
    f32 farR = std::max(l.nearRadius + 0.0001f, l.farRadius);
    g.info[0] = -1.0f / (farR - l.nearRadius);
    g.info[1] = farR / (farR - l.nearRadius);
    if (l.type == LyN::K3D::LightType::Spot) {
        f32 little = std::min(l.littleAlpha, l.bigAlpha - 0.001f);
        f32 cosLittle = std::cos(little), cosBig = std::cos(l.bigAlpha);
        g.info[2] = 1.0f / (cosLittle - cosBig);
        g.info[3] = -cosBig / (cosLittle - cosBig);
    }

    g.direction[0] = direction.x;
    g.direction[1] = direction.y;
    g.direction[2] = direction.z;
    g.direction[3] = l.shadowParams[1];
    g.normalAtt[0] = l.normalAttFactor;
    g.misc[0] = u32(l.type);
    g.misc[1] = l.flags;
    g.misc[3] = l.multiplier < 0 ? 1 : 0;

    return g;
}

// The view's forward list for this frame (collectForwardLights): the lights with render mask
// 0x8000 (the scene's, then the run-time objects' items) whose bounding volume (0x506800: a spot's
// is the box around its cone, not a sphere of its far radius) reaches the view frustum, in list
// order. That the collection culls lights by that volume and in that order is inferred; the game
// adds them sector by sector in traversal order (0x4A2230), sector 0 last (the run-time objects'
// so far), which isn't mirrored.
void Renderer::Impl::collectForwardLights(const std::vector<GpuLight>& frameList, const Frustum& frustum) {
    viewForward.clear();
    viewForwardLights = &frameList;
    for (u32 i = 0; i < lights.size() && i < lightRenderMask.size(); i++) {
        if (!(lightRenderMask[i] & 0x8000)) continue;
        if (i < lightHidden.size() && lightHidden[i]) continue;  // not collected: its sectors aren't reached
        const GpuLight& g = lights[i];
        const LightBounds& b = lightBounds[i];
        if (g.misc[0] == 7 || g.misc[0] == 8) continue;  // not forward lights (see pickForwardLights)
        if (g.misc[0] == 6) {
            if (!frustum.overlaps({g.position[0], g.position[1], g.position[2]}, boxReach(g))) continue;
        } else if (b.box ? !frustum.overlapsBox(b.min, b.max) : !frustum.overlaps(b.min, b.radius)) {
            continue;
        }

        viewForward.push_back({i, b, lightMaskOf[i]});
    }

    // The list is filled sector pair by pair in the order the traversal recorded them (0x47DDD0 -> 0x47D820), a
    // light joining at the first pair that holds it. [I] Within one pair, the sector's array order is the scene's
    // (its items sit sorted by view distance, equal ones in the order they were registered, 0x4A1CC0); a draw
    // reached by more lights than the 3 omni / 6 spot slots is the only place the order shows (T314).
    std::stable_sort(viewForward.begin(), viewForward.end(), [&](const ForwardCandidate& a, const ForwardCandidate& b) {
        const i32 pa = a.index < lightPair.size() ? lightPair[a.index] : 0;
        const i32 pb = b.index < lightPair.size() ? lightPair[b.index] : 0;
        return pa < pb;
    });
}

// A scene draw's forward lights: its volume's world box when it has a box volume, else its bounding sphere.
ForwardLights Renderer::Impl::pickForwardLightsFor(const DrawItem& d) const {
    const Gear::Vec3 box[2] = {d.boundsMin, d.boundsMax};
    const f32 radius = d.bvRadius > 0 ? d.bvRadius : d.radius;
    return pickForwardLights(d.center, radius, d.lightMask, d.boxVolume ? box : nullptr);
}

// The forward lights of a draw (0x4CF280): the view's forward list in order, keeping the
// lights that share a bit of the draw's light mask (the .vii's) and whose volume reaches the
// draw's: its world box (`box`, the volume's vt+0x38 against the lights' vt+0x4C: a visual's
// stored box has the volume flag +4 bit 0 clear in every shipped mesh) or, without one (a sphere
// volume, a run-time visual, a particle system), its bounding sphere (vt+0x40 against the lights'
// vt+0x48; the geometry's sphere, 0xB669F0; see LightBounds): the first
// 3 omni, 6 spot and 2 box environment lights. Of the two environment lights, those without a
// cubemap this frame are then dropped (0x4CEA10). The picker also takes infinite environment
// lights (type 8) for those slots, and one of them replaces the others (0x4CEA10, BOX_ENV1
// alone: BOX_ENV_INFINITE); no shipped infinite light is in the forward list and the PC cache
// has no such variant, so the engine leaves them out (collectForwardLights).
ForwardLights Renderer::Impl::pickForwardLights(Gear::Vec3 center, f32 radius, u8 mask, const Gear::Vec3* box) const {
    ForwardLights fl;
    u32 omni[3], spot[6], envCount = 0, envKept = 0;
    u32 omniCount = 0, spotCount = 0, overflowOmnis = 0, overflowSpots = 0;

    for (const ForwardCandidate& c : viewForward) {
        if (!(c.mask & mask)) continue;
        const u32 i = c.index;
        const GpuLight& g = (*viewForwardLights)[i];
        const Gear::Vec3 pos{g.position[0], g.position[1], g.position[2]};

        if (g.misc[0] == 6) {  // box environment light: the sphere against its outer box
            if (envCount == 2) continue;
            Gear::Mat4 toBox;
            std::copy(g.shadowViewProj, g.shadowViewProj + 16, toBox.m);
            if (box) {
                // A box volume against a box volume (0xB720E0): the outer box's world box (0xB70350: its centre,
                // its half-size through the absolute values of the axes) against the draw's, edges included
                Gear::Vec3 half{};
                for (int k = 0; k < 3; k++) {
                    half.x += std::fabs(toBox.at(k, 0)) * g.direction[k];
                    half.y += std::fabs(toBox.at(k, 1)) * g.direction[k];
                    half.z += std::fabs(toBox.at(k, 2)) * g.direction[k];
                }

                if (box[0].x > pos.x + half.x || pos.x - half.x > box[1].x || box[0].y > pos.y + half.y ||
                    pos.y - half.y > box[1].y || box[0].z > pos.z + half.z || pos.z - half.z > box[1].z)
                    continue;
            } else {
                const Gear::Vec3 q = toBox.transformPoint(center) - toBox.transformPoint(pos);
                const f32 a[3] = {std::fabs(q.x), std::fabs(q.y), std::fabs(q.z)};
                f32 outside = 0;

                for (int k = 0; k < 3; k++) outside += std::pow(std::max(a[k] - g.direction[k], 0.0f), 2.0f);
                if (outside > radius * radius) continue;
            }

            envCount++;
            if (i < envCubeOf.size() && envCubeOf[i]) fl.env[envKept++] = i + 1;
            continue;
        }

        if (box ? !reachesBox(c.bounds, box[0], box[1]) : !reaches(c.bounds, center, radius)) continue;
        if (g.misc[0] == 4) {
            if (spotCount < 6)
                spot[spotCount++] = i;
            else
                overflowSpots++;
        } else if (omniCount < 3) {
            omni[omniCount++] = i;
        } else {
            overflowOmnis++;
        }
    }

    if (Gear::switchGet("ZD_LOG_FORWARD_FULL") && (overflowSpots || overflowOmnis)) {
        static int n = 0;
        if (n++ < 400)
            LOG_INFO("forward pick full, draw centre %.1f %.1f %.1f: omni %u (+%u), spot %u (+%u)", center.x, center.y,
                     center.z, omniCount, overflowOmnis, spotCount, overflowSpots);
    }

    for (u32 k = 0; k < omniCount; k++) fl.index[fl.omni++] = omni[k];
    for (u32 k = 0; k < spotCount; k++) fl.index[fl.omni + fl.spot++] = spot[k];
    return fl;
}

// A scene light's multiplier changed by its level object's light modifier (MDF_Setf 1, 0x7E8750 ->
// 0x505220: the render side's +0xB0): its colour (makeLight's |multiplier|), its subtractive bit
// and its shaft's colour follow, an environment light's capture is taken again with it. The view's
// collection tests it again (setObjectPlacements).
void Renderer::Impl::staticLightMultiplierSet(size_t index, f32 multiplier) {
    LightSource& src = lightSources[index];
    if (src.multiplier == multiplier) return;
    src.multiplier = multiplier;
    GpuLight& g = lights[index];
    if (isEnvLight(g)) {
        // An environment light's capture is multiplied by its colour x multiplier (f4_EnvColor, 0x4B1CC0): the
        // next listing captures it again with the new one
        for (EnvLight& e : envLights)
            if (e.light == index && e.pool >= 0) envPool[e.pool].serial++;

        return;
    }

    if (g.misc[0] != u32(LyN::K3D::LightType::Omni) && g.misc[0] != u32(LyN::K3D::LightType::Spot)) return;
    const f32 intensity = std::fabs(multiplier);
    g.color[0] = src.rgb.x * intensity;
    g.color[1] = src.rgb.y * intensity;
    g.color[2] = src.rgb.z * intensity;
    g.misc[3] = multiplier < 0 ? 1 : 0;
    if (g.misc[2] > 0 && g.misc[2] <= shadowJobs.size()) {
        ShadowJob& s = shadowJobs[g.misc[2] - 1];
        if (s.shaft >= 0)
            for (int i = 0; i < 4; i++) s.shaftColor[i] = s.shaftPerMultiplier[i] * intensity;
    }
}

// 0x506EB0: the colour's luminance x |multiplier|, which the view's collection (0x4A93C0 -> 0x505630)
// compares with 1/255 for a light in the deferred (render mask 0x4000) or the forward (0x8000) list.
static bool bright(const LyN::K3D::Light& l) {
    const Gear::Vec3 rgb = l.rgb();
    return (0.299f * rgb.x + 0.587f * rgb.y + 0.114f * rgb.z) * std::fabs(l.multiplier) >= 1.0f / 255.0f;
}

// Whether the view's collection takes a light: in a list, and bright enough. A light driven to 0 costs
// nothing, not even a shadow map.
static bool collected(const LyN::K3D::Light& l) { return bright(l) && (l.editableRenderMask & 0xC000) != 0; }

// A light's masks, sectors and bounding volume, next to its GpuLight (the last in `lights`).
void Renderer::Impl::recordLight(const LyN::K3D::SceneLight& sl, const LyN::K3D::Light& l) {
    lightRenderMask.resize(lights.size(), 0);
    lightMaskOf.resize(lights.size(), 0);
    lightSectors.resize(lights.size());
    lightViewports.resize(lights.size(), kItemViewports);
    lightViewports.back() = l.viewportVisibility;  // 0x505910: +0x1C = +0x88
    lightRenderMask.back() = l.editableRenderMask;
    lightMaskOf.back() = l.lightMask;
    lightSectors.back() = sl.sectors;
    lightObjects.resize(lights.size(), 0);
    lightObjects.back() = sl.objectKey;
    lightSources.resize(lights.size());
    lightSources.back() = {sl.ligKey, l.rgb(), l.multiplier};
    lightBounds.resize(lights.size());
    if (l.type == LyN::K3D::LightType::Spot) {
        lightBounds.back() = coneBounds(sl.position, sl.direction, l.farRadius, l.bigAlpha);
    } else if (l.type == LyN::K3D::LightType::Omni) {
        lightBounds.back() = sphereBounds(sl.position, l.farRadius);
    }
}

// An omni or spot light placed at `sl` with the light's values `l` (the scene's .lig, or a run-time
// item's with its multiplier and flags): its GpuLight, and for a shadowed spot its shadow map, its
// projected texture and its shaft.
void Renderer::Impl::addLight(const LyN::K3D::SceneLight& sl, const LyN::K3D::Light& l, LyN::K3D::Assets& assets) {
    GpuLight g = makeLight(l, sl.position, sl.direction);
    const f32 farR = std::max(l.nearRadius + 0.0001f, l.farRadius);
    if (l.type == LyN::K3D::LightType::Spot && (l.flags & LyN::K3D::LightFlags::kCastShadows) &&
        !Gear::switchGet("ZD_NO_SHADOWS")) {
        auto axis = [&](int r) {
            return Gear::normalize(
                Gear::Vec3{sl.transform.m[r * 4], sl.transform.m[r * 4 + 1], sl.transform.m[r * 4 + 2]});
        };

        // The shadow camera (0x49D6C0, 0x4B4290): the light's X, Z and Y axes (0x506E10), so it
        // looks down the light's Y axis with its Z axis up; a square frustum of 2 x bigAlpha
        // (0xB63BA0) from far / 100 to far (the raw +0x1C, not far').
        const f32 far = std::max(l.farRadius, 0.01f);
        Gear::Mat4 view = Gear::Mat4::lookAt(sl.position, sl.position + sl.direction, axis(2));
        Gear::Mat4 proj = Gear::Mat4::perspective(std::min(2.0f * l.bigAlpha, 3.0f), 1.0f, far * 0.01f, far);
        Gear::Mat4 vp = proj * view;

        copyMatrix(vp, g.shadowViewProj);
        ShadowJob sj;
        sj.viewProj = vp;
        sj.proj = proj;
        sj.position = sl.position;
        sj.light = u32(lights.size());
        sj.lodDist = l.shadowLodDist;
        sj.maxLevel = l.b92;
        sj.biasTexels = f32(l.bAD) / 64.0f * std::tan(l.bigAlpha);
        sj.zNear = far * 0.01f;
        sj.zFar = far;
        shadowJobs.push_back(sj);
        g.misc[2] = u32(shadowJobs.size());
        g.normalAtt[1] = 0.0f;  // the resolution, per frame

        // USE_SHADOW_MASK (0x4B5060): flag 0x400 and a first texture (+0xD4) project it
        // through the shadow term
        if ((l.flags & 0x400) && l.textures[0] && spotMasks.size() < kMaxSpotMasks) {
            if (id<MTLTexture> mask = texture(l.textures[0], assets)) {
                spotMasks.push_back(mask);
                g.normalAtt[2] = f32(spotMasks.size());
            }
        }

        // A deferred spot with shadows and a shaft (0x4AEF60 gate: flags 0x240)
        if ((l.flags & (LyN::K3D::LightFlags::kCastShadows | LyN::K3D::LightFlags::kLightShaft)) ==
                (LyN::K3D::LightFlags::kCastShadows | LyN::K3D::LightFlags::kLightShaft) &&
            (l.editableRenderMask & 0x4000)) {
            ShaftJob j{};

            // 0x5063D0: the light's X and Z axes x tan(1.05 bigAlpha) x 1.05 far, Y x 1.05 far
            const f32 length = l.farRadius * 1.05f, width = std::tan(l.bigAlpha * 1.05f) * length;
            const Gear::Vec3 axes[3] = {axis(0) * width, axis(1) * length, axis(2) * width};
            Gear::Mat4 world = Gear::Mat4::identity();

            for (int r = 0; r < 3; r++)
                world.m[r * 4] = axes[r].x, world.m[r * 4 + 1] = axes[r].y, world.m[r * 4 + 2] = axes[r].z;
            world.m[12] = sl.position.x, world.m[13] = sl.position.y, world.m[14] = sl.position.z;
            copyMatrix(world, j.world);
            copyMatrix(vp, j.lightProj);
            j.lightPos[0] = sl.position.x, j.lightPos[1] = sl.position.y, j.lightPos[2] = sl.position.z;
            j.distFade[0] = -1.0f / (farR - l.nearRadius);
            j.distFade[1] = farR / (farR - l.nearRadius);

            // f4_Color: colour x luminance x |multiplier| x the shadow distance fade (+0x98, set
            // per frame) x f_ShaftIntensity x 0.05; no world light factor
            const Gear::Vec3 c = l.rgb();

            // (per |multiplier|, so a light that loads at 0 can be raised: T167)
            const f32 perMultiplier = (0.299f * c.x + 0.587f * c.y + 0.114f * c.z) * l.shaft[2] * 0.05f;
            const f32 k = perMultiplier * std::fabs(l.multiplier);
            ShadowJob& s = shadowJobs.back();

            s.shaftColor[0] = c.x * k, s.shaftColor[1] = c.y * k, s.shaftColor[2] = c.z * k;
            s.shaftColor[3] = f32(l.color >> 24) / 255.0f * k;
            s.shaftPerMultiplier[0] = c.x * perMultiplier, s.shaftPerMultiplier[1] = c.y * perMultiplier;
            s.shaftPerMultiplier[2] = c.z * perMultiplier;
            s.shaftPerMultiplier[3] = f32(l.color >> 24) / 255.0f * perMultiplier;
            s.shaft = i32(shaftJobs.size());
            j.misc[0] = u32(shadowJobs.size() - 1);

            // The shape texture (+0xD4, samp_Attenuation) picks the variant without NO_SHAPE,
            // the modulation texture (+0xD8, samp_ShaftMod) the one without NO_MODUL
            id<MTLTexture> shape = l.textures[0] ? texture(l.textures[0], assets) : nil;
            id<MTLTexture> mod = l.textures[1] ? texture(l.textures[1], assets) : nil;
            j.misc[1] = shape ? 1 : 0;
            j.misc[2] = mod ? 1 : 0;

            // f4_ModParam (0x4C8510): (clock x f_ShaftSpeedModulator (+0x2C), f_ShaftScaleModulator (+0x28) x 4)
            j.modParam[0] = l.shaft[1];
            j.modParam[1] = l.shaft[0] * 4.0f;
            shaftShapes.push_back(shape);
            shaftMods.push_back(mod);
            shaftJobs.push_back(j);
        }
    }

    if (sl.spin && l.type == LyN::K3D::LightType::Spot) {
        SpinningLight sp;
        sp.light = u32(lights.size());
        sp.shadow = g.misc[2] ? i32(g.misc[2]) - 1 : -1;
        for (int r = 0; r < 3; r++)
            sp.axes[r] = Gear::normalize({sl.transform.m[r * 4], sl.transform.m[r * 4 + 1], sl.transform.m[r * 4 + 2]});
        sp.spin = *sl.spin;
        sp.bigAlpha = l.bigAlpha;
        sp.farRadius = l.farRadius;
        spinningLights.push_back(sp);
        LOG_INFO("renderer: light %08X spins by %.4f %.4f %.4f rad every %.4f s (event track)", sl.ligKey,
                 sp.spin.step.x, sp.spin.step.y, sp.spin.step.z, sp.spin.period);
    }

    lights.push_back(g);
    lightRadius.resize(lights.size(), 0.0f);
    lightRadius.back() = farR;
    recordLight(sl, l);
}

void Renderer::Impl::setLights(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    lights.clear();
    placedOmniLights.clear();
    placedStaticLights.clear();
    sceneLightMasks.clear();
    shadowJobs.clear();
    envLights.clear();
    for (EnvCube& c : envPool) c.lastUsed = 0, c.serial++;  // every capture is stale
    lightRadius.clear();
    lightRenderMask.clear();
    lightMaskOf.clear();
    lightBounds.clear();
    lightSectors.clear();

    lightViewports.clear();
    lightObjects.clear();
    lightSources.clear();
    shaftJobs.clear();
    shaftShapes.clear();
    shaftMods.clear();
    spotMasks.clear();
    spinningLights.clear();
    sceneSuns.clear();
    size_t skipped = 0, dark = 0;
    std::vector<size_t> darkKept;  // lights in the list that the collection leaves out until they are raised
    for (const LyN::K3D::SceneLight& sl : scene.lights) {
        const LyN::K3D::Light& l = *sl.light;

        // A sun is collected every frame (sun.mm pickSun), whatever its multiplier at load: the
        // view takes the one it draws as it collects them (0x505A40)
        if (l.type == LyN::K3D::LightType::Sun) {
            sceneSuns.push_back({sl, l.multiplier, l.flags, true});
            continue;
        }

        // The exe's list holds every light with a render mask and tests 0x506EB0 each frame, so a
        // light too dark at load stays in the list (collected only while its multiplier is
        // raised, T167): it is kept with its mask off until the object's placement lights it
        const bool inList = (l.editableRenderMask & 0xC000) != 0;
        const bool kind = l.type == LyN::K3D::LightType::Omni || l.type == LyN::K3D::LightType::Spot ||
                          (l.type >= LyN::K3D::LightType::BoxEnv && l.type <= LyN::K3D::LightType::InfiniteEnv);

        if (!inList || !kind) {
            if (!collected(l)) {
                dark++;
                continue;
            }
        } else if (!bright(l)) {
            darkKept.push_back(lights.size());
            dark++;
        }

        if (l.type >= LyN::K3D::LightType::BoxEnv && l.type <= LyN::K3D::LightType::InfiniteEnv) {
            addEnvLight(sl, assets);
            recordLight(sl, l);
            continue;
        }

        if (l.type != LyN::K3D::LightType::Omni && l.type != LyN::K3D::LightType::Spot) {
            skipped++;  // box lights aren't drawn yet
            LOG_INFO("renderer: light %s (type %u) not drawn yet", assets.library().nameOf(sl.objectKey).c_str(),
                     unsigned(l.type));
            continue;
        }

        addLight(sl, l, assets);
        if (l.type == LyN::K3D::LightType::Omni) placedOmniLights[sl.objectKey].push_back(lights.size() - 1);
    }

    sceneLightMasks = lightRenderMask;
    for (size_t index : darkKept) lightRenderMask[index] = 0;
    for (size_t i = 0; i < lightObjects.size(); ++i) placedStaticLights[lightObjects[i]].push_back(i);
    lightRadius.resize(lights.size(), 0.0f);
    lightBounds.resize(lights.size());
    lightSectors.resize(lights.size());
    lightViewports.resize(lights.size(), kItemViewports);
    shadowMaps = makeShadowMaps(u32(shadowJobs.size()));
    shadowSlices = std::max<u32>(u32(shadowJobs.size()), 1);
    shadowsDirty = false;  // the first frame's updateShadowLevels picks the resolutions
    sceneLights = {lights.size(), shadowJobs.size(), spotMasks.size(), shaftJobs.size()};

    size_t deferred = 0, forward = 0, captured = 0;
    for (u32 m : lightRenderMask) deferred += (m & 0x4000) != 0, forward += (m & 0x8000) != 0;

    // The forward list's lights by the kinds 0x4CF280 takes (omni 3, spot 6, box environment 2 per draw): the
    // forward pick's order matters only for a draw that more of one kind reach (ZD_LOG_FORWARD_FULL)
    size_t forwardOmni = 0, forwardSpot = 0;
    for (size_t i = 0; i < lights.size() && i < lightRenderMask.size(); i++) {
        if (!(lightRenderMask[i] & 0x8000)) continue;
        forwardOmni += lights[i].misc[0] == 0;
        forwardSpot += lights[i].misc[0] == 4;
    }

    LOG_INFO("renderer: forward list: %zu omni, %zu spot lights", forwardOmni, forwardSpot);
    for (const EnvLight& e : envLights) captured += e.baked == nil;
    LOG_INFO("renderer: %zu lights (%zu deferred, %zu forward; %zu with shadow maps, %zu environment lights, %zu of "
             "them captured at run time), %zu too dark or in neither list (%zu of them kept for a script to raise), "
             "%zu not drawn yet",
             lights.size(), deferred, forward, shadowJobs.size(), envLights.size(), captured, dark, darkKept.size(),
             skipped);
    if (Gear::switchGet(
            "ZD_LOG_LIGHT_KINDS")) {  // T221: the .lig's +0x91 of the level's lights, and of the shadowed ones
        size_t kinds[256] = {}, shadowed[256] = {};
        for (const LyN::K3D::SceneLight& sl : scene.lights) {
            kinds[sl.light->b91]++;
            shadowed[sl.light->b91] += (sl.light->flags & LyN::K3D::LightFlags::kCastShadows) != 0;
        }

        for (int k = 0; k < 256; k++)
            if (kinds[k])
                LOG_INFO("renderer: lights with +0x91 = %d: %zu (%zu cast shadows)", k, kinds[k], shadowed[k]);
        for (size_t index : darkKept)
            LOG_INFO("renderer: dark light %zu: %s, colour %.2f %.2f %.2f x %.3f, mask %04X, shadow map %s", index,
                     index < lightObjects.size() ? assets.library().nameOf(lightObjects[index]).c_str() : "?",
                     lightSources[index].rgb.x, lightSources[index].rgb.y, lightSources[index].rgb.z,
                     lightSources[index].multiplier, sceneLightMasks[index], lights[index].misc[2] ? "yes" : "no");
    }
}

// This frame's lights of the run-time objects (setLightItems), after the scene's: the view's
// collection takes a registered item like any light when it passes the same test now, with the
// multiplier and flags the gamecode left it (the torch's other beam, at 0, isn't collected). A
// shadowed spot among them moves with its object, so its map is drawn every frame, as the game
// draws every map. [I] Only omni and spot items are drawn here (no run-time object has another
// kind); a sun item (a level sun a script renders: SUN_Thunder) is a candidate for the view's sun
// (sun.mm pickSun).
void Renderer::Impl::collectLightItems() {
    lights.resize(sceneLights.lights);
    lightRadius.resize(sceneLights.lights);
    lightRenderMask.resize(sceneLights.lights);
    lightMaskOf.resize(sceneLights.lights);
    lightBounds.resize(sceneLights.lights);
    lightSectors.resize(sceneLights.lights);
    lightViewports.resize(sceneLights.lights);
    lightObjects.resize(sceneLights.lights);

    lightSources.resize(sceneLights.lights);
    shadowJobs.resize(sceneLights.shadowJobs);
    spotMasks.resize(sceneLights.spotMasks);
    shaftJobs.resize(sceneLights.shaftJobs);
    shaftShapes.resize(sceneLights.shaftJobs);
    shaftMods.resize(sceneLights.shaftJobs);
    if (assets) {
        for (const LyN::K3D::LightItem& item : lightItems) {
            LyN::K3D::Light l = *item.placed.light;
            l.multiplier = item.multiplier;
            l.flags = item.flags;
            if (!collected(l)) continue;
            if (l.type != LyN::K3D::LightType::Omni && l.type != LyN::K3D::LightType::Spot) continue;
            addLight(item.placed, l, *assets);
        }
    }

    if (shadowJobs.size() > shadowSlices) {  // more maps than slices: every map again
        shadowSlices = u32(shadowJobs.size());
        shadowMaps = makeShadowMaps(shadowSlices);
        for (ShadowJob& s : shadowJobs) s.redraw = s.resolution > 0;
        shadowsDirty = true;
    }
}

void Renderer::Impl::swapSceneTargets(SceneTargets& t) {
    std::swap(albedoRT, t.albedo);
    std::swap(normalRT, t.normal);
    std::swap(precompRT, t.precomp);
    std::swap(lightParamsRT, t.lightParams);
    std::swap(depthRT, t.depth);
    std::swap(hdrRT, t.hdr);
    std::swap(copyRT, t.copy);
    std::swap(smogRT, t.smog);
    std::swap(shaftRT, t.shaft);
    std::swap(shaftTempRT, t.shaftTemp);
    std::swap(sceneDepthRT, t.sceneDepth);
    std::swap(stencilRT, t.stencil);
}

// The frame's environment lights (0x4B13C0, 0x4B1980): the view's deferred lights of types 6
// to 8, in list order, at most ten. A listed light without a cubemap whose capture is gone
// (never drawn, or its pool cube handed to another light since) is captured now. Lights in the
// forward list use their cubemap or a capture that's still valid (0x4CEA10).
void Renderer::Impl::prepareEnvLights(id<MTLCommandBuffer> cb, const Camera& cam, u32 w, u32 h, const ViewSettings& vs,
                                      FrameStats& stats) {
    envFrame++;
    frameEnvMaps.clear();
    envSlot.assign(lights.size(), 0);
    envCubeOf.assign(lights.size(), nil);
    auto captureOf = [&](const EnvLight& e) -> id<MTLTexture> {  // 0x505850
        if (e.baked) return e.baked;
        if (e.pool >= 0 && envPool[e.pool].serial == e.serial) return envPool[e.pool].texture;
        return nil;
    };

    // The view's deferred list (0x4A93C0): the lights that reach the view: in a reached sector
    // (lightHidden, updateSectors), then the light's volume against the frustum. The order the
    // game collects them in (sector by sector) isn't mirrored.
    const Frustum frustum(Gear::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar) *
                          cam.view());
    std::vector<EnvLight*> list, toCapture;

    for (EnvLight& e : envLights) {
        if (list.size() == kMaxEnvMaps) break;
        if (!(lightRenderMask[e.light] & 0x4000)) continue;
        if (e.light < lightHidden.size() && lightHidden[e.light]) continue;  // its sectors aren't reached (0x47D820)
        const GpuLight& g = lights[e.light];
        if (e.reach >= 0 && !frustum.overlaps({g.position[0], g.position[1], g.position[2]}, e.reach)) continue;
        list.push_back(&e);
    }

    if (debug.logSectors) {  // ZD_LOG_SECTORS: the view's environment lights after the sector test
        std::string names;
        for (const EnvLight* e : list) names += " " + e->name;
        LOG_INFO("environment lights:%s", names.c_str());
    }

    // 0x4B1980: the listed lights' captures that are still there are kept (0x4C41B0), the
    // others are drawn (0x4B13C0)
    for (EnvLight* e : list) {
        if (e->baked) continue;
        if (captureOf(*e)) {
            envPool[e->pool].lastUsed = envFrame;
        } else if (envCapture) {
            toCapture.push_back(e);
        }
    }

    for (const EnvLight& e : envLights) envCubeOf[e.light] = captureOf(e);  // for the captures' forward draws
    for (EnvLight* e : toCapture) {
        // 0x4C4310: the pool's least recently used cube (the first of equals)
        u32 slot = 0;
        for (u32 k = 1; k < kEnvPoolSize; k++)
            if (envPool[k].lastUsed < envPool[slot].lastUsed) slot = k;
        EnvCube& cube = envPool[slot];
        cube.serial++;
        cube.lastUsed = envFrame;
        if (!cube.texture) {
            MTLTextureDescriptor* d =
                [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                      size:kEnvCaptureSize
                                                                 mipmapped:YES];

            d.mipmapLevelCount = 5;
            d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            d.storageMode = MTLStorageModePrivate;
            cube.texture = [device newTextureWithDescriptor:d];
        }

        e->pool = i32(slot);
        e->serial = cube.serial;
        captureEnvLight(cb, *e, cube.texture, vs, stats);
    }

    for (const EnvLight& e : envLights) envCubeOf[e.light] = captureOf(e);
    for (EnvLight* e : list) {
        if (!envCubeOf[e->light]) continue;
        frameEnvMaps.push_back(envCubeOf[e->light]);
        envSlot[e->light] = u32(frameEnvMaps.size());
    }
}

// A face of the capture cube (0x4B1170): D3D's cube face axes, right, up and forward.
void Renderer::Impl::envFaceAxes(u32 face, Gear::Vec3& right, Gear::Vec3& up, Gear::Vec3& forward) {
    static const f32 kAxes[6][3][3] = {
        {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},  // +X
        {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}},  // -X
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},  // +Y
        {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}},  // -Y
        {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},  // +Z
        {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},  // -Z
    };
    right = {kAxes[face][0][0], kAxes[face][0][1], kAxes[face][0][2]};
    up = {kAxes[face][1][0], kAxes[face][1][1], kAxes[face][1][2]};
    forward = {kAxes[face][2][0], kAxes[face][2][1], kAxes[face][2][2]};
}

// Draws an environment light's cube (0x4B13C0): 0x4B2C90 sets the capture view up, 0x4B2ED0
// draws the scene into each face, 0x4B1CC0 blurs the smaller levels and copies them into the
// light's pool cube (lighting/environmentLight.metal).
void Renderer::Impl::captureEnvLight(id<MTLCommandBuffer> cb, const EnvLight& e, id<MTLTexture> target,
                                     const ViewSettings& vs, FrameStats& stats) {
    const LyN::K3D::Light& l = *e.data;
    if (!envCaptureLevels[0]) {
        for (u32 m = 0; m < 5; m++) {  // RenderTargetID_EnvLight: A2R10G10B10 (K3D format 0xF, 0x5BAA60)
            MTLTextureDescriptor* d =
                [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGB10A2Unorm
                                                                      size:kEnvCaptureSize >> m
                                                                 mipmapped:NO];

            d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            d.storageMode = MTLStorageModePrivate;
            envCaptureLevels[m] = [device newTextureWithDescriptor:d];
        }

        const u32 s = kEnvCaptureSize;
        captureTargets = {makeTarget(kAlbedoFormat, s, s),
                          makeTarget(kNormalFormat, s, s),
                          makeTarget(kPrecompFormat, s, s),
                          makeTarget(kLightParamsFormat, s, s),
                          makeTarget(MTLPixelFormat(kDepthFormat), s, s),
                          makeTarget(kHdrFormat, s, s),
                          makeTarget(kHdrFormat, s, s),
                          makeTarget(MTLPixelFormatRGBA16Float, s, s),
                          makeTarget(MTLPixelFormatRGB10A2Unorm, s / 4, s / 4),
                          makeTarget(MTLPixelFormatRGBA8Unorm, s / 4, s / 4),
                          makeTarget(MTLPixelFormat(kDepthFormat), s, s),
                          makeTarget(kStencilFormat, s, s)};
    }

    // 0x4B2C90: the view's background colour is the light's (+0x24, view +0x290), its object
    // distance the light's (+0x20, view +0x358), and no environment lights draw in it
    // (renderer +0x3034 = 0). The projection is 90 degrees, square, between the camera's clip
    // planes (DAT_00d94460 +0x118 / +0x11C).
    ViewSettings cvs = vs;
    for (int i = 0; i < 3; i++) cvs.fillColor[i] = f32((l.env.background >> (8 * i)) & 0xFF) / 255.0f;
    std::vector<GpuLight> captureLights = lights;
    for (const EnvLight& other : envLights) captureLights[other.light].misc[2] = 0;
    swapSceneTargets(captureTargets);

    for (u32 face = 0; face < 6; face++) {
        Gear::Vec3 right, up, forward;
        envFaceAxes(face, right, up, forward);
        Camera c;
        c.position = e.capturePosition;
        c.look = forward;
        c.up = up;
        c.fovY = 1.5707964f;
        depthCull.distance = std::min(l.env.cullDistance, clipFar - clipNear) * 1.05f;
        depthCull.origin = c.position;
        depthCull.axis = forward;
        Gear::Mat4 vp;
        encodeScene(cb, c, kEnvCaptureSize, kEnvCaptureSize, cvs, captureLights, true, stats, vp);
        depthCull.distance = 0;
        MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.colorAttachments[0].texture = envCaptureLevels[0];
        p.colorAttachments[0].slice = face;
        p.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        p.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = beginPass(cb, p, "environment capture: face");
        [enc setRenderPipelineState:envPackPass];
        [enc setFragmentTexture:hdrRT atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }

    swapSceneTargets(captureTargets);

    // 0x4B1CC0: levels 1-4 blurred from the level above, tech_EnvFilter with f4_Offset.x =
    // 2^level x 0.02 x the light's filter (+0x04); then each level into the pool cube with
    // tech_EnvCopy (and EnvBlend2/3 along the edges): f4_EnvColor = colour x multiplier (x 4
    // with the packed light buffer), f4_ContSat = (1 + contrast, -pivot x contrast, 1 + saturation)
    auto facePass = [&](id<MTLTexture> dst, u32 level, u32 face, id<MTLRenderPipelineState> pipe, id<MTLTexture> src,
                        EnvFaceUniforms& u, const char* label) {
        Gear::Vec3 right, up, forward;
        envFaceAxes(face, right, up, forward);
        const Gear::Vec3 axes[3] = {right, up, forward};
        f32* dstAxes[3] = {u.axisX, u.axisY, u.axisZ};
        for (int a = 0; a < 3; a++) dstAxes[a][0] = axes[a].x, dstAxes[a][1] = axes[a].y, dstAxes[a][2] = axes[a].z;
        u.size[0] = kEnvCaptureSize >> level;
        MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.colorAttachments[0].texture = dst;
        p.colorAttachments[0].level = dst == target ? level : 0;
        p.colorAttachments[0].slice = face;
        p.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        p.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = beginPass(cb, p, label);
        [enc setRenderPipelineState:pipe];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:0];
        [enc setFragmentTexture:src atIndex:0];
        [enc setFragmentSamplerState:clampSampler atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    };

    for (u32 m = 1; m < 5; m++) {
        EnvFaceUniforms u{};
        u.filter[0] = f32(1u << m) * 0.02f * l.env.filter;
        for (u32 face = 0; face < 6; face++)
            facePass(envCaptureLevels[m], m, face, envFilterPass, envCaptureLevels[m - 1], u,
                     "environment capture: filter");
    }

    EnvFaceUniforms cu{};
    const Gear::Vec3 rgb = l.rgb();
    const f32 multiplier = e.light < lightSources.size() ? lightSources[e.light].multiplier : l.multiplier;
    const f32 scale = multiplier * kMaxRgb10a2Range;  // 0x4B1CC0: x 4 when the view packs (+0x268, not +0x3E0)

    cu.envColor[0] = rgb.x * scale, cu.envColor[1] = rgb.y * scale, cu.envColor[2] = rgb.z * scale, cu.envColor[3] = 1;
    cu.contSat[0] = l.env.contrast + 1.0f;
    cu.contSat[1] = -(l.env.contrastPivot * l.env.contrast);
    cu.contSat[2] = l.env.saturation + 1.0f;
    for (u32 m = 0; m < 5; m++)
        for (u32 face = 0; face < 6; face++)
            facePass(target, m, face, envCopyPass, envCaptureLevels[m], cu, "environment capture: copy");
    LOG_INFO("renderer: captured the environment of %s (type %u) at %.2f %.2f %.2f", e.name.c_str(), unsigned(l.type),
             e.capturePosition.x, e.capturePosition.y, e.capturePosition.z);
}

}  // namespace Host::Render
