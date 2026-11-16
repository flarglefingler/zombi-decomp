// The XMen trail's dynamic strips (ZOMBI.exe 0x543F40 / 0x53B300 / 0x543C50).
#include "Render/Metal/renderer_impl.h"
#include "K3D/EffectModifier.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

id<MTLBuffer> Renderer::Impl::buildTrails(const Camera& /*cam*/, std::vector<TrailVertex>& vertices,
                                          std::vector<TrailDraw>& draws) {
    if (!assets || debug.noSfx || Gear::switchGet("ZD_NO_TRAILS")) return nil;
    for (const LyN::K3D::TrailItem& item : runtimeTrails) {
        if (!item.trail) continue;
        const LyN::K3D::TrailDef& def = item.trail->def();
        const auto& points = item.trail->points();
        const auto& alpha = item.trail->alpha();

        if (points.size() < 2) continue;
        const Gear::Vec3 center = points.back();
        if (!viewSees(kItemViewports)) continue;  // the item's default viewport bits (0x47D820)
        if (debug.sectors && !sectorView.accepts(item.trail->sectors(), center, 3.0f)) continue;
        auto list = assets->materialList(def.materialKey);
        if (!list || list->empty()) continue;
        const auto material = assets->material((*list)[0]);
        if (!material) continue;
        const LyN::K3D::MaterialLayer* layer = nullptr;
        for (const auto& l : material->layers)
            if (!l.inactive && l.isClass("VertexLitTransparency")) {
                layer = &l;
                break;
            }
        if (!layer) continue;
        const std::vector<LyN::K3D::TrailEdge> edges = item.trail->smoothedEdges();

        TrailDraw d;
        d.first = u32(vertices.size());
        d.zList = def.zList;
        d.center = center;
        d.diffuse = layer->slotKey(0) ? texture(layer->slotKey(0), *assets) : white;

        // 0x4F6930 picks tech_Transparency_NoLighting for the active layer (+0x190 = 1).
        // The PC cache has only the plain VS for that technique (file 35, tech 1,
        // key 01840000000000A3); its USE_UV_TRANSFORM bit is absent even though
        // VFX_Light_Trail.mta stores a rotation modifier. Feed the unmodified UVs.
        d.uniforms.uv[0] = d.uniforms.uv[5] = 1.0f;
        std::copy(layer->vertexTransparency.color, layer->vertexTransparency.color + 4, d.uniforms.color);

        const u8 rgb[3] = {u8(def.color), u8(def.color >> 8), u8(def.color >> 16)};
        f32 distance = 0;
        auto makeVertex = [&](Gear::Vec3 p, f32 u, f32 v, f32 life) {
            TrailVertex out{
                {p.x, p.y, p.z}, {u, v}, {rgb[0], rgb[1], rgb[2], u8(std::clamp(life * 255.0f + 0.5f, 0.0f, 255.0f))}};
            vertices.push_back(out);
        };

        for (size_t i = 0; i + 1 < points.size(); i++) {
            const f32 segment = Gear::length(points[i + 1] - points[i]);

            // 0x53B300 writes four pairs for each history sample. Its alpha is the sample's
            // ring value across those four pairs; the UV follows the unsmoothed distance ring.
            for (int step = 0; step < 4; step++) {
                const size_t j = i * 4 + size_t(step);
                const f32 u0 = (distance + segment * (f32(step) * 0.25f)) * def.uvScale;
                const f32 u1 = (distance + segment * (f32(step + 1) * 0.25f)) * def.uvScale;
                const f32 a0 = alpha[j / 4], a1 = alpha[(j + 1) / 4];
                const auto& e0 = edges[j];
                const auto& e1 = edges[j + 1];

                makeVertex(e0.first, u0, 0, a0);
                makeVertex(e0.second, u0, 1, a0);
                makeVertex(e1.first, u1, 0, a1);
                makeVertex(e1.first, u1, 0, a1);
                makeVertex(e0.second, u0, 1, a0);
                makeVertex(e1.second, u1, 1, a1);
            }

            distance += segment;
        }

        d.count = u32(vertices.size()) - d.first;
        if (d.count) draws.push_back(d);
    }

    if (Gear::switchGet("ZD_LOG_TRAILS") && !runtimeTrails.empty())
        LOG_INFO("trails: %zu registered, %zu draws, %zu vertices", runtimeTrails.size(), draws.size(),
                 vertices.size());
    if (vertices.empty()) return nil;

    return frameBuffers.take(device, shFrameStamp, vertices.data(), vertices.size() * sizeof(TrailVertex));
}

id<MTLBuffer> Renderer::Impl::buildEffects(const Camera& cam, std::vector<LyN::Particles::ParticleVertex>& vertices,
                                           std::vector<EffectDraw>& draws) {
    if (!assets || debug.noSfx) return nil;
    for (const LyN::K3D::EffectModifier* modifier : runtimeEffects) {
        if (!modifier || !modifier->registered()) continue;
        const LyN::K3D::LineEffect& line = modifier->effect();
        const Gear::Vec3 a = line.vectors[0], b = line.vectors[1];
        const Gear::Vec3 axis = b - a;
        const f32 length2 = Gear::dot(axis, axis);

        if (length2 <= 0 || line.width <= 0) continue;
        const Gear::Vec3 center = (a + b) * 0.5f;
        if (!viewSees(kItemViewports)) continue;  // the item's default viewport bits (0x47D820)
        if (debug.sectors && !sectorView.accepts(modifier->sectors(), center, Gear::length(axis) * 0.5f + line.width))
            continue;
        auto list = assets->materialList(line.materialKey);
        if (!list || line.materialId >= list->size()) continue;
        const u32 mta = (*list)[line.materialId];
        const auto corners = LyN::K3D::lineEffectCorners(line, cam.position);
        const f32 uv[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
        const u8 rgba[4] = {u8(line.color), u8(line.color >> 8), u8(line.color >> 16), u8(line.color >> 24)};
        const u32 first = u32(vertices.size());

        // 0x4DAEA0: two triangles, indices 0,1,2,2,3,0.
        for (u32 corner : {0u, 1u, 2u, 2u, 3u, 0u}) {
            const Gear::Vec3 p = corners[corner];
            vertices.push_back({{p.x, p.y, p.z},
                                {uv[corner][0], uv[corner][1]},
                                {line.vectors[2].x, line.vectors[2].y, line.vectors[2].z},
                                0,
                                {rgba[0], rgba[1], rgba[2], rgba[3]}});
        }

        DrawUniforms uniforms{};
        copyMatrix(Gear::Mat4::identity(), uniforms.model);
        std::fill(uniforms.instanceColor, uniforms.instanceColor + 4, 1.0f);
        uniforms.features2[0] = 1;
        if (LyN::K3D::sampleProbeClouds(probeClouds, center, uniforms.sh)) uniforms.params[0] = 1;
        for (int layer : drawnLayers(mta, *assets)) {
            const GpuMaterial* material = gpuMaterial(mta, layer, *assets);
            if (!material->sfx || material->sfx->refraction || material->sfx->p.blendMode == 0) continue;
            draws.push_back({first, 6, line.zList, center, material, uniforms});
        }
    }

    if (vertices.empty()) return nil;
    return frameBuffers.take(device, shFrameStamp, vertices.data(),
                             vertices.size() * sizeof(LyN::Particles::ParticleVertex));
}

}  // namespace Host::Render
