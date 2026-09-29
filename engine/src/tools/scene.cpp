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
    std::printf("focus %.1f %.1f %.1f; library %ld ms, scene + assets %ld ms\n", scene.focus.x, scene.focus.y,
                scene.focus.z, ms(t0, t1), ms(t1, t2));
    return 0;
}
