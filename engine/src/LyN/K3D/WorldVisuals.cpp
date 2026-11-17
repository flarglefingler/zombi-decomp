#include "K3D/WorldVisuals.h"

#include <cstdlib>
#include <functional>
#include <optional>
#include <unordered_set>
#include <bit>
#include <utility>

#include "AiNative/Instance.h"
#include "Gear/Logging/Log.h"
#include "Objects/Object.h"
#include "Tables/group.h"
#include "Tables/TableModifier.h"
#include "Tables/shape.h"
#include "World/WorldGroup.h"
#include "World/World.h"
#include "Gear/Logging/DebugSwitches.h"

// WorldVisuals (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   world_visuals.cpp                  (no class of its own)
//   natives.cpp                        (no class of its own)
//   render_list.cpp                    (no class of its own)

namespace LyN::K3D {

namespace {

constexpr int kMaxDepth = 2;  // objects named by objects' values, and what those name

// The tag of a resource file, without parsing it (the 4 bytes at 0x14)
bool isObject(const std::vector<u8>& bytes) {
    return bytes.size() > 0x18 && std::string(reinterpret_cast<const char*>(bytes.data() + 0x14), 4) == "OBJ_";
}

// The objects a table's shapes pick from its group: the parts of the outfits it makes (.tbl, component class 7),
// each once, in the order the shapes name them
std::vector<u32> tableParts(const LyN::BigFile::Library& library, const LyN::Resource::Resource& table) {
    std::optional<LyN::Tables::Group> group;
    std::optional<LyN::Tables::ShapeTable> shapes;
    for (const LyN::Resource::Ref& ref : table.refs()) {
        auto bytes = library.read(ref.key);
        if (!bytes || bytes->size() < 0x18) continue;
        const std::string tag(reinterpret_cast<const char*>(bytes->data() + 0x14), 4);
        if (tag == "GRP_")
            group = LyN::Tables::parseGroup(LyN::Resource::Resource(std::move(*bytes)));
        else if (tag == "SHP_")
            shapes = LyN::Tables::parseShapeTable(LyN::Resource::Resource(std::move(*bytes)));
    }

    std::vector<u32> parts;
    if (!group) return parts;
    std::unordered_set<u32> seen;
    auto add = [&](u32 id) {
        const int at = group->find(id);
        if (at >= 0 && seen.insert(group->objects[size_t(at)].key).second)
            parts.push_back(group->objects[size_t(at)].key);
    };

    if (shapes) {
        for (const LyN::Tables::Shape& shape : shapes->shapes)
            for (const LyN::Tables::Shape::Entry& entry : shape.entries) add(entry.object);
    } else {
        for (const LyN::Tables::Group::Object& object : group->objects) add(object.id);
    }

    return parts;
}

}  // namespace

std::vector<u32> worldVisuals(const LyN::BigFile::Library& library, const std::vector<u32>& worldKeys,
                              bool withOutfits) {
    std::vector<u32> visuals;
    std::unordered_set<u32> seen, visited;

    // An object's visuals, then those of the objects its gamecode instance's values name: the .reflx of a
    // manager lists the objects it spawns from (the heads, the accessories, the templates, which name theirs)
    std::function<void(u32, int)> visit = [&](u32 key, int depth) {
        if (!visited.insert(key).second) return;
        try {
            auto bytes = library.read(key);
            if (!bytes || !isObject(*bytes)) return;
            const LyN::Objects::Object object = LyN::Objects::parse(LyN::Resource::Resource(*bytes));
            for (const LyN::Resource::Ref* visual : object.components(LyN::Objects::kComponentVisual))
                if (seen.insert(visual->key).second) visuals.push_back(visual->key);

            // An outfit's parts: the visuals of the objects its table's shapes name
            if (withOutfits) {
                for (const LyN::Resource::Ref* table : object.components(LyN::Tables::kComponent)) {
                    auto tableBytes = library.read(table->key);
                    if (!tableBytes) continue;
                    for (u32 partKey : tableParts(library, LyN::Resource::Resource(std::move(*tableBytes)))) {
                        auto partBytes = library.read(partKey);
                        if (!partBytes || !isObject(*partBytes)) continue;
                        const LyN::Objects::Object part = LyN::Objects::parse(LyN::Resource::Resource(*partBytes));
                        for (const LyN::Resource::Ref* visual : part.components(LyN::Objects::kComponentVisual))
                            if (seen.insert(visual->key).second) visuals.push_back(visual->key);
                    }
                }
            }

            if (depth >= kMaxDepth) return;
            const auto component = LyN::AiNative::findComponent(library, key);
            auto reflx = component && component->reflxKey ? library.read(component->reflxKey) : std::nullopt;
            if (!reflx) return;
            const LyN::Resource::Resource values(std::move(*reflx));
            for (const LyN::Resource::Ref& ref : values.refs()) visit(ref.key, depth + 1);
        } catch (const std::exception&) {
            // (a file that doesn't parse is reported when something loads it)
        }
    };

    for (u32 worldKey : worldKeys) {
        try {
            auto bytes = library.read(worldKey);
            if (!bytes) throw Gear::LoadError("not in any archive");
            const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
            for (u32 objectKey : world.objectKeys) visit(objectKey, 0);
        } catch (const std::exception& e) {
            Gear::logCoded("K3D", Gear::Severity::Warning, 9010, "world $k%08X (%s): %s", worldKey,
                           library.nameOf(worldKey).c_str(), e.what());
        }
    }

    return visuals;
}

std::vector<u32> stateVisuals(const LyN::BigFile::Library& library, u32 state) {
    static const bool outfits = Gear::switchGet("ZD_PREWARM_OUTFITS") != nullptr;
    return worldVisuals(library, LyN::World::zombieKitWorlds(library, state), outfits);
}

namespace {
RenderGlobals g_globals;
}  // namespace

const RenderGlobals& renderGlobals() { return g_globals; }

void K3D_RatioSet(i64 ratio) { g_globals.ratio = u32(ratio); }

void K3D_ClearUncoveredScreenSet(i64 on, u32 colour) {
    g_globals.clearUncovered = on != 0;
    g_globals.clearColour = colour;
}

void K3D_LodOffsetSet(i64 offset) { g_globals.lodOffset = u8(offset); }

// 0x4D10D0: `(uint)fVar3 >> 3 | (uint)bVar1 << 0x1d`, the float read as its bits (MOVSS into the
// compared register, no conversion).
u32 renderListKey(f32 depth, u8 zList) { return (std::bit_cast<u32>(depth) >> 3) | (u32(zList) << 29); }

f32 renderListDepth(Gear::Vec3 centre, Gear::Vec3 forward, f32 translation, bool backToFront, f32 farTwice) {
    // 0x4D10D0: MULSS e8 * x, MULSS f8 * y, ADDSS, MULSS 108 * z, ADDSS, ADDSS 118
    volatile f32 byX = forward.x * centre.x;
    volatile f32 byY = forward.y * centre.y;
    volatile f32 sum = byY + byX;
    volatile f32 byZ = forward.z * centre.z;

    sum = sum + byZ;
    f32 depth = sum + translation;
    if (backToFront) depth = farTwice - depth;
    return depth;
}

namespace {

// 0x4A6C30: the keys and their indices as pairs; for each position, every later pair is compared
// with it and exchanged when its key is smaller. Not stable.
std::vector<u32> exchangeSort(const std::vector<u32>& keys) {
    const size_t n = keys.size();
    std::vector<std::pair<u32, u32>> pairs(n);
    for (size_t i = 0; i < n; i++) pairs[i] = {keys[i], u32(i)};
    for (size_t i = 0; i < n; i++) {
        for (size_t j = i + 1; j < n; j++) {
            if (pairs[j].first < pairs[i].first) std::swap(pairs[i], pairs[j]);
        }
    }

    std::vector<u32> order(n);
    for (size_t i = 0; i < n; i++) order[i] = pairs[i].second;
    return order;
}

// One counting pass over byte `shift / 8` of the key (0x4A7860 for the lowest byte, 0x4A7790,
// 0x4A7930 and 0x4A7A00 for the next three): each entry goes to the slot after the entries whose
// byte is smaller, in the order it is met.
void radixPass(const std::vector<std::pair<u32, u32>>& from, std::vector<std::pair<u32, u32>>& to, int shift) {
    u32 counts[256] = {};
    for (const auto& e : from) counts[(e.first >> shift) & 0xFF]++;
    u32 sum = 0;
    for (u32& c : counts) {
        const u32 here = c;
        c = sum;
        sum += here;
    }

    for (const auto& e : from) to[counts[(e.first >> shift) & 0xFF]++] = e;
}

// 0x4A7860, 0x4A7790, 0x4A7930, 0x4A7A00: the byte passes from the lowest to the highest, entries
// going to the scratch array and back: stable.
std::vector<u32> radixSort(const std::vector<u32>& keys) {
    const size_t n = keys.size();
    std::vector<std::pair<u32, u32>> a(n), b(n);
    for (size_t i = 0; i < n; i++) a[i] = {keys[i], u32(i)};
    radixPass(a, b, 0);
    radixPass(b, a, 8);
    radixPass(a, b, 16);
    radixPass(b, a, 24);
    std::vector<u32> order(n);
    for (size_t i = 0; i < n; i++) order[i] = a[i].second;

    return order;
}

}  // namespace

// 0x4A6BA0: nothing to do below two entries, the exchange sort below 60 (0x3C), the radix sort from
// there.
std::vector<u32> renderListSort(const std::vector<u32>& keys) {
    if (keys.size() < 2) {
        std::vector<u32> order(keys.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = u32(i);
        return order;
    }

    return keys.size() < 60 ? exchangeSort(keys) : radixSort(keys);
}

}  // namespace LyN::K3D
