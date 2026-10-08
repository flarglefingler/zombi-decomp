// The XMen trail's dynamic strips (ZOMBI.exe 0x543F40 / 0x53B300 / 0x543C50).
#include "render/metal/renderer_impl.h"

namespace render {

id<MTLBuffer> Renderer::Impl::buildTrails(const Camera& cam, std::vector<TrailVertex>& vertices,
                                           std::vector<TrailDraw>& draws) {
    if (!assets || debug.noSfx || std::getenv("ZD_NO_TRAILS")) return nil;
    for (const k3d::TrailItem& item : runtimeTrails) {
        if (!item.trail) continue;
        const k3d::TrailDef& def = item.trail->def();
        const auto& points = item.trail->points();
        const auto& alpha = item.trail->alpha();
        if (points.size() < 2) continue;
        const core::Vec3 center = points.back();
        if (debug.sectors && !sectorView.accepts(item.trail->sectors(), center, 3.0f)) continue;
        auto list = assets->materialList(def.materialKey);
        if (!list || list->empty()) continue;
        const auto material = assets->material((*list)[0]);
        if (!material) continue;
        const k3d::MaterialLayer* layer = nullptr;
        for (const auto& l : material->layers)
            if (!l.inactive && l.isClass("VertexLitTransparency")) { layer = &l; break; }
        if (!layer) continue;

        TrailDraw d;
        d.first = u32(vertices.size());
        d.zList = def.zList;
        d.center = center;
        d.diffuse = layer->slotKey(0) ? texture(layer->slotKey(0), *assets) : white;
        k3d::uvMatrix(layer->vertexTransparency.uv[0], uvClock, d.uniforms.uv);
        std::copy(layer->vertexTransparency.color, layer->vertexTransparency.color + 4, d.uniforms.color);

        const u8 rgb[3] = {u8(def.color), u8(def.color >> 8), u8(def.color >> 16)};
        const f32 half = def.width * 0.5f;
        f32 distance = 0;
        auto lerp = [](core::Vec3 a, core::Vec3 b, f32 t) { return a * (1 - t) + b * t; };
        auto makeVertex = [&](core::Vec3 p, f32 u, f32 v, f32 life) {
            TrailVertex out{{p.x, p.y, p.z}, {u, v},
                            {rgb[0], rgb[1], rgb[2], u8(std::clamp(life * 255.0f, 0.0f, 255.0f))}};
            vertices.push_back(out);
        };
        for (size_t i = 1; i < points.size(); i++) {
            const core::Vec3 a = points[i - 1], b = points[i];
            const f32 segment = core::length(b - a);
            if (segment < 0.00001f) continue;
            // 0x543C50 subdivides each history interval into four smoothed pairs. The exact
            // midpoint stencil is still [I]; linear subdivisions preserve the four-pair topology
            // and the endpoints without inventing curvature on a bullet's straight flight.
            for (int step = 0; step < 4; step++) {
                const f32 t0 = f32(step) * 0.25f, t1 = f32(step + 1) * 0.25f;
                const core::Vec3 p0 = lerp(a, b, t0), p1 = lerp(a, b, t1);
                // 0x5431E0 crosses the PC view axis with travel. [I] Its sign relative to the
                // host forward basis is chosen by the visible pistol_trail comparison: the other
                // sign submits the same geometry but its textured strip disappears in this view.
                core::Vec3 side = core::normalize(core::cross(b - a, cam.forward()));
                if (core::length(side) < 0.00001f) side = cam.right();
                const f32 u0 = (distance + segment * t0) * def.uvScale;
                const f32 u1 = (distance + segment * t1) * def.uvScale;
                const f32 a0 = std::lerp(alpha[i - 1], alpha[i], t0);
                const f32 a1 = std::lerp(alpha[i - 1], alpha[i], t1);
                const core::Vec3 p00 = p0 - side * half, p01 = p0 + side * half;
                const core::Vec3 p10 = p1 - side * half, p11 = p1 + side * half;
                makeVertex(p00, u0, 0, a0); makeVertex(p01, u0, 1, a0); makeVertex(p10, u1, 0, a1);
                makeVertex(p10, u1, 0, a1); makeVertex(p01, u0, 1, a0); makeVertex(p11, u1, 1, a1);
            }
            distance += segment;
        }
        d.count = u32(vertices.size()) - d.first;
        if (d.count) draws.push_back(d);
    }
    if (std::getenv("ZD_LOG_TRAILS") && !runtimeTrails.empty())
        LOG_INFO("trails: %zu registered, %zu draws, %zu vertices", runtimeTrails.size(), draws.size(), vertices.size());
    if (vertices.empty()) return nil;
    return [device newBufferWithBytes:vertices.data() length:vertices.size() * sizeof(TrailVertex)
                             options:MTLResourceStorageModeShared];
}

}  // namespace render
