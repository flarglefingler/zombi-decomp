// zd_scene <Data dir> <world key hex>...
// Builds a scene and loads every mesh, material and texture it uses, then prints totals.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "core/log.h"
#include "k3d/scene.h"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: zd_scene <Data dir> <world key hex>...\n");
        return 2;
    }
    auto t0 = std::chrono::steady_clock::now();
    big::Library lib(argv[1]);
    auto t1 = std::chrono::steady_clock::now();
    k3d::Assets assets(lib);
    std::vector<u32> worlds;
    for (int i = 2; i < argc; i++) worlds.push_back(u32(std::strtoul(argv[i], nullptr, 16)));
    k3d::Scene scene = k3d::buildScene(assets, worlds);

    std::set<u32> meshes, materials;
    size_t triangles = 0, textured = 0, untextured = 0, alpha[3] = {};
    for (const auto& inst : scene.instances) {
        if (meshes.insert(inst.meshKey).second) triangles += assets.mesh(inst.meshKey)->render.indices.size() / 3;
        for (u32 mta : inst.partMaterials) {
            if (!mta || !materials.insert(mta).second) continue;
            auto m = assets.material(mta);
            if (!m) continue;
            alpha[int(m->alpha())]++;
            (m->diffuseKey() && assets.texture(m->diffuseKey()) ? textured : untextured)++;
        }
    }
    auto t2 = std::chrono::steady_clock::now();
    auto ms = [](auto a, auto b) { return (long)std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count(); };
    std::printf("objects %zu, instances %zu, without mesh %zu, failed %zu\n", scene.objectCount, scene.instances.size(),
                scene.objectsWithoutMesh, scene.objectsFailed);
    std::printf("unique meshes %zu (%zu triangles), materials %zu: textured %zu, untextured %zu; "
                "opaque %zu, mask %zu, blend %zu\n",
                meshes.size(), triangles, materials.size(), textured, untextured, alpha[0], alpha[1], alpha[2]);
    std::printf("lightmap lists %zu, instances with a lightmap %zu of %zu\n", scene.lightmapLists,
                scene.instancesWithLightmap, scene.instances.size());
    size_t byType[16] = {}, shadowed = 0, withSh = 0;
    for (const auto& l : scene.lights) {
        byType[u8(l.light->type) & 15]++;
        if (l.light->flags & k3d::LightFlags::kCastShadows) shadowed++;
    }
    for (const auto& inst : scene.instances) withSh += inst.hasSh;
    std::printf("lights %zu (omni %zu, spot %zu, box %zu, env %zu, area %zu), casting shadows %zu, bake-only %zu; "
                "probe cloud %s, instances with SH %zu\n",
                scene.lights.size(), byType[0], byType[4], byType[5], byType[6] + byType[7] + byType[8], byType[14],
                shadowed, scene.bakeOnlyLights, scene.probeCloud ? "yes" : "no", withSh);
    if (std::getenv("ZD_LIST_LIGHTS")) {
        for (const auto& l : scene.lights) {
            const k3d::Light& L = *l.light;
            auto c = L.rgb();
            std::printf("  %-28s type %2u flags %08X pos %7.2f %7.2f %6.2f dir %5.2f %5.2f %5.2f rgb %.2f %.2f %.2f x%.2f "
                        "near %.2f far %.2f cone %.2f-%.2f nAtt %.2f\n",
                        assets.library().nameOf(l.objectKey).c_str(), unsigned(L.type), L.flags, l.position.x,
                        l.position.y, l.position.z, l.direction.x, l.direction.y, l.direction.z, c.x, c.y, c.z,
                        L.multiplier, L.nearRadius, L.farRadius, L.littleAlpha, L.bigAlpha, L.normalAttFactor);
        }
    }
    if (scene.settings) {
        const auto& st = *scene.settings;
        std::printf("render settings v%u: ambient %06X, light factor %.2f, HDR v%u luminance control %.2f %.2f\n",
                    st.version, st.ambient & 0xFFFFFF, st.lightFactor, st.hdr.version, st.hdr.luminanceControl[0],
                    st.hdr.luminanceControl[1]);
    }
    if (scene.worldRenderParams) {
        const auto& st = scene.worldRenderParams->settings;
        std::printf("world render parameters: ambient %06X, saturation %.2f, noise %.2f, vignette %s (strength %.2f, "
                    "centre %.2f, width %.2f)\n",
                    st.ambient & 0xFFFFFF, st.post.saturation, st.post.noise,
                    assets.library().nameOf(st.post.vignetteTexture).c_str(), st.post.vignetteStrength,
                    st.post.vignetteCenter, st.post.vignetteWidth);
    }
    for (const auto& rp : scene.renderParams) {
        const auto& post = rp.params.settings.post;
        std::printf("render parameters %s: ambient %06X, light factor %.2f, remap %s (%s), saturation %.2f, noise %.2f, "
                    "box near %.1f %.1f %.1f far %.1f %.1f %.1f\n",
                    assets.library().nameOf(rp.objectKey).c_str(), rp.params.settings.ambient & 0xFFFFFF,
                    rp.params.settings.lightFactor, post.remapEnabled ? "on" : "off",
                    assets.library().nameOf(post.remapCurves[3]).c_str(), post.saturation, post.noise,
                    rp.params.boxNear[0], rp.params.boxNear[1], rp.params.boxNear[2], rp.params.boxFar[0],
                    rp.params.boxFar[1], rp.params.boxFar[2]);
    }
    std::printf("focus %.1f %.1f %.1f; library %ld ms, scene + assets %ld ms\n", scene.focus.x, scene.focus.y,
                scene.focus.z, ms(t0, t1), ms(t1, t2));
    return 0;
}
