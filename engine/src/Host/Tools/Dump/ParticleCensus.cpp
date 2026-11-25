#include "Tools/Dump/ParticleCensus.h"

#include <strings.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "K3D/Material.h"
#include "Particles/ParticleDefinitions.h"
#include "Resource/ResourceContainer.h"

// ParticleCensus (source): the data's use of the emitter fields (docs/formats/vfx.md, "Not modelled yet"). A census is
// the proof that closes a missing piece as unreachable, or says which emitters to check a new piece against.
// Specified by docs/after-finishing/marker-sweep.md items M010 to M012.

namespace Host::Tools {
namespace {

constexpr size_t kExtensionLength = 4;  // ".pam", ".par", ".mat"
constexpr size_t kNamesShown = 6;  // the names printed after a count

// One value of a field: how many emitters hold it, how many .par elements use those emitters, and a few names.
struct Tally {
    size_t emitters = 0;
    size_t elements = 0;
    std::vector<std::string> names;
};

using Table = std::map<int, Tally>;

struct EmitterRow {
    std::string name;
    LyN::Particles::EmitterDef def;
    size_t elements = 0;  // the .par elements that name it
};

void add(Table& table, int value, const EmitterRow& row) {
    Tally& tally = table[value];
    tally.emitters++;
    tally.elements += row.elements;
    if (tally.names.size() < kNamesShown) tally.names.push_back(row.name);
}

void print(const char* title, const Table& table) {
    std::printf("%s\n", title);
    for (const auto& [value, tally] : table) {
        std::printf("  %3d (0x%X): %zu emitters, %zu .par elements:", value, unsigned(value), tally.emitters,
                    tally.elements);
        for (const std::string& name : tally.names) std::printf(" %s", name.c_str());
        std::printf("\n");
    }
}

}  // namespace

int particleCensus(const LyN::BigFile::Library& library) {
    std::unordered_map<u32, size_t> elementsOf;  // .pam key -> the .par elements that name it
    std::vector<std::pair<u32, std::string>> emitterFiles;
    std::set<u32> seenKeys;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength || !seenKeys.insert(entry.key).second) continue;

            const char* extension = entry.name.c_str() + entry.name.size() - kExtensionLength;
            try {
                if (strcasecmp(extension, ".par") == 0) {
                    const LyN::Particles::ParticleSystemDef system =
                        LyN::Particles::parseParticleSystem(LyN::Resource::Resource(archive->read(entry)));
                    for (const LyN::Particles::ParticleElement& element : system.elements) elementsOf[element.pamKey]++;
                } else if (strcasecmp(extension, ".pam") == 0) {
                    emitterFiles.emplace_back(entry.key, entry.name);
                }
            } catch (const Gear::LoadError&) {}
        }
    }

    Table speedTypes;
    Table orientations;
    Table renderTypes;
    Table shapes;
    Table flagBits;  // the bit index of each PARFlags bit set
    Table positionRings;  // the .pam's +0x54, by its value
    Table rateVsSpeed;  // 1 the emission rate has a curve against the item's speed
    Table boxes;  // box shapes: hollow * 1000 + shapeMode * 100 + surface * 10 + (centre.x != 0)
    Table materialClasses;  // 0 one SplashRabbids layer only, 1 a BasicRabbids layer too, 2 other classes
    size_t emitters = 0;
    size_t used = 0;

    for (const auto& [key, name] : emitterFiles) {
        EmitterRow row;
        row.name = name;
        row.elements = elementsOf.count(key) ? elementsOf[key] : 0;
        try {
            row.def = LyN::Particles::parseEmitter(LyN::Resource::Resource(*library.read(key)));
        } catch (const Gear::LoadError&) {
            continue;
        }

        emitters++;
        used += row.elements > 0;
        add(speedTypes, row.def.speedType, row);
        add(orientations, row.def.orientation, row);
        add(renderTypes, row.def.renderType, row);
        add(shapes, row.def.oldShape, row);
        for (int bit = 0; bit < 32; bit++)
            if (row.def.parFlags >> bit & 1) add(flagBits, bit, row);

        // The class of the layers of the sub-material the first phase uses
        int classKind = -1;
        if (row.def.materialKey && !row.def.phases.empty()) {
            try {
                const auto list =
                    LyN::K3D::parseMaterialList(LyN::Resource::Resource(*library.read(row.def.materialKey)));
                const size_t index = row.def.phases[0].subMaterial;
                if (index < list.size()) {
                    const LyN::K3D::Material material =
                        LyN::K3D::parseMaterial(LyN::Resource::Resource(*library.read(list[index])));
                    bool splash = false;
                    bool basic = false;
                    bool other = false;
                    for (const LyN::K3D::MaterialLayer& layer : material.layers) {
                        if (layer.inactive) continue;
                        if (layer.isClass("SplashRabbids"))
                            splash = true;
                        else if (layer.isClass("BasicRabbids"))
                            basic = true;
                        else
                            other = true;
                    }

                    classKind = other ? 2 : basic ? 1 : splash ? 0 : 3;
                }
            } catch (const Gear::LoadError&) {}
        }

        add(materialClasses, classKind, row);

        // Fields of the spawn that the engine takes one way for all: the emission rate against the item's speed, and the
        // box shape's hollow and its centre's x (0x4E12A0 adds it to the other axes' slabs)
        if (row.def.curveKeys[LyN::Particles::kCurveRateVsSpeed]) add(rateVsSpeed, 1, row);
        if (row.def.positionRingSize) add(positionRings, int(row.def.positionRingSize), row);
        if (row.def.shape == 1) {
            const int surface = (row.def.parFlags & LyN::Particles::ParFlags::kSurface) ? 1 : 0;
            const int centred = row.def.shapeCenter[0] != 0 ? 1 : 0;
            const int hollow = row.def.radiusMin > 0 ? 1 : 0;
            add(boxes, row.def.shapeMode * 100 + surface * 10 + centred + hollow * 1000, row);
        }

        // The rare cases in full: an emitter the engine does not model yet, or models by one example
        const bool rare = row.def.orientation == 0x10 || (row.def.parFlags & 0x40000) || row.def.renderType == 2 ||
                          row.def.speedType == 0xF;
        if (rare) {
            std::printf("  emitter %s: render %u, orientation 0x%X, speed type 0x%X, shape %u, PARFlags 0x%X, "
                        "objtFactor %g, %zu meshes, %zu .par elements, material class %d\n",
                        row.name.c_str(), unsigned(row.def.renderType), unsigned(row.def.orientation),
                        unsigned(row.def.speedType), unsigned(row.def.oldShape), unsigned(row.def.parFlags),
                        double(row.def.objtFactor), row.def.meshes.size(), row.elements, classKind);
        }
    }

    std::printf("emitters (.pam): %zu, named by a .par element: %zu\n", emitters, used);
    print("speed type (+0x58):", speedTypes);
    print("orientation (+0x60):", orientations);
    print("render type (+0x5C):", renderTypes);
    print("shape (file value, mu8_oldGenShapeType):", shapes);
    print("PARFlags bit set (0x274):", flagBits);
    print("emission rate against the item's speed (+0x208):", rateVsSpeed);
    print("spawn position ring size (+0x54), non-zero only:", positionRings);
    print("box shapes (hollow 1000 + shape mode 100 + surface 10 + centre x != 0):", boxes);
    print("material of phase 0 (-1 none, 0 SplashRabbids only, 1 BasicRabbids, 2 another class, 3 no layer):",
          materialClasses);
    return 0;
}

}  // namespace Host::Tools
