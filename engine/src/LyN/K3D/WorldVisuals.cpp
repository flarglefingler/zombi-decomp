#include "K3D/WorldVisuals.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <optional>
#include <unordered_set>
#include <bit>
#include <utility>

#include "AiNative/AiNativeModifier.h"
#include "Gear/Logging/Log.h"
#include "Objects/Object.h"
#include "Tables/TableModifier.h"
#include "World/WorldGroup.h"
#include "World/World.h"
#include "Gear/Logging/DebugSwitches.h"

// WorldVisuals (source): the visual instances a level will need (worldVisuals, stateVisuals), the renderer globals
// the AI function table's K3D_* natives set (K3D_RatioSet, K3D_ClearUncoveredScreenSet, K3D_LodOffsetSet), and the
// render list's key, depth and sort (renderListKey, renderListDepth, renderListSort: 0x4D10D0, 0x4A9F40, 0x4A6BA0).
// Was: world_visuals.h / world_visuals.cpp, natives.h / natives.cpp (the K3D_* natives of the render globals),
// render_list.h / render_list.cpp.
// Specified in docs/formats/render_order.md and docs/performance_report.md.

namespace LyN::K3D {

namespace {

constexpr int kMaxDepth = 2;  // objects named by objects' values, and what those name

// A resource file starts with a header of 0x14 bytes, then its 4-byte tag (the tag's end is the 0x18 header size)
constexpr size_t kResourceTagOffset = 0x14;
constexpr size_t kResourceTagBytes = 4;
constexpr size_t kResourceHeaderBytes = 0x18;
constexpr const char* kObjectTag = "OBJ_";
constexpr const char* kGroupTag = "GRP_";
constexpr const char* kShapeTableTag = "SHP_";

// The code of the warning logged when a world of the list can't be read
constexpr int kLogWorldUnreadable = 9010;

// The render list's depth key (0x4D10D0): the depth's float bits shifted right 3, the ZList in the top three bits
constexpr u32 kDepthKeyShift = 3;
constexpr u32 kZListKeyShift = 29;  // 0x1d

// The sort (0x4A6BA0): fewer entries than this (60, 0x3C) go through the exchange sort, the others through the radix
// sort, which has one counting pass per byte of the key (256 slots each)
constexpr size_t kRadixSortMinEntries = 60;
constexpr int kRadixByteBits = 8;
constexpr u32 kRadixByteMask = 0xFF;
constexpr size_t kRadixSlots = 256;

RenderGlobals currentGlobals;

// The tag of a resource file, without parsing it (the 4 bytes at 0x14)
bool isObject(const std::vector<u8>& bytes) {
    return bytes.size() > kResourceHeaderBytes &&
           std::string(reinterpret_cast<const char*>(bytes.data() + kResourceTagOffset), kResourceTagBytes) ==
               kObjectTag;
}

// The objects a table's shapes pick from its group: the parts of the outfits it makes (.tbl, component class 7),
// each once, in the order the shapes name them
std::vector<u32> tableParts(const LyN::BigFile::Library& library, const LyN::Resource::Resource& table) {
    std::optional<LyN::Tables::Group> group;
    std::optional<LyN::Tables::ShapeTable> shapes;
    for (const LyN::Resource::Ref& ref : table.refs()) {
        auto bytes = library.read(ref.key);
        if (!bytes || bytes->size() < kResourceHeaderBytes) continue;
        const std::string tag(reinterpret_cast<const char*>(bytes->data() + kResourceTagOffset), kResourceTagBytes);
        if (tag == kGroupTag)
            group = LyN::Tables::parseGroup(LyN::Resource::Resource(std::move(*bytes)));
        else if (tag == kShapeTableTag)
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

// 0x4A6C30: the keys and their indices as pairs; for each position, every later pair is compared
// with it and exchanged when its key is smaller. Not stable.
std::vector<u32> exchangeSort(const std::vector<u32>& keys) {
    const size_t entryCount = keys.size();
    std::vector<std::pair<u32, u32>> pairs(entryCount);
    for (size_t i = 0; i < entryCount; i++) pairs[i] = {keys[i], u32(i)};
    for (size_t i = 0; i < entryCount; i++) {
        for (size_t j = i + 1; j < entryCount; j++) {
            if (pairs[j].first < pairs[i].first) std::swap(pairs[i], pairs[j]);
        }
    }

    std::vector<u32> order(entryCount);
    for (size_t i = 0; i < entryCount; i++) order[i] = pairs[i].second;
    return order;
}

// One counting pass over byte `shift / 8` of the key (0x4A7860 for the lowest byte, 0x4A7790,
// 0x4A7930 and 0x4A7A00 for the next three): each entry goes to the slot after the entries whose
// byte is smaller, in the order it is met.
void radixPass(const std::vector<std::pair<u32, u32>>& from, std::vector<std::pair<u32, u32>>& to, int shift) {
    u32 counts[kRadixSlots] = {};
    for (const auto& entry : from) counts[(entry.first >> shift) & kRadixByteMask]++;
    u32 sum = 0;
    for (u32& count : counts) {
        const u32 here = count;
        count = sum;
        sum += here;
    }

    for (const auto& entry : from) to[counts[(entry.first >> shift) & kRadixByteMask]++] = entry;
}

// 0x4A7860, 0x4A7790, 0x4A7930, 0x4A7A00: the byte passes from the lowest to the highest, entries
// going to the scratch array and back: stable.
std::vector<u32> radixSort(const std::vector<u32>& keys) {
    const size_t entryCount = keys.size();
    std::vector<std::pair<u32, u32>> pairsA(entryCount), pairsB(entryCount);
    for (size_t i = 0; i < entryCount; i++) pairsA[i] = {keys[i], u32(i)};
    radixPass(pairsA, pairsB, 0);
    radixPass(pairsB, pairsA, kRadixByteBits);
    radixPass(pairsA, pairsB, 2 * kRadixByteBits);
    radixPass(pairsB, pairsA, 3 * kRadixByteBits);
    std::vector<u32> order(entryCount);
    for (size_t i = 0; i < entryCount; i++) order[i] = pairsA[i].second;

    return order;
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
        } catch (const std::exception& error) {
            Gear::logCoded("K3D", Gear::Severity::Warning, kLogWorldUnreadable, "world $k%08X (%s): %s", worldKey,
                           library.nameOf(worldKey).c_str(), error.what());
        }
    }

    return visuals;
}

std::vector<u32> stateVisuals(const LyN::BigFile::Library& library, u32 state) {
    static const bool outfits = Gear::switchGet("ZD_PREWARM_OUTFITS") != nullptr;
    return worldVisuals(library, LyN::World::zombieKitWorlds(library, state), outfits);
}

namespace {
thread_local const RenderGlobals* threadGlobals = nullptr;  // RenderGlobalsScope's
}

const RenderGlobals& renderGlobals() { return threadGlobals ? *threadGlobals : currentGlobals; }

RenderGlobalsScope::RenderGlobalsScope(const RenderGlobals& globals) : previous_(threadGlobals) {
    threadGlobals = &globals;
}
RenderGlobalsScope::~RenderGlobalsScope() { threadGlobals = previous_; }

void K3D_RatioSet(i64 ratio) { currentGlobals.ratio = u32(ratio); }

void K3D_ClearUncoveredScreenSet(i64 on, u32 colour) {
    currentGlobals.clearUncovered = on != 0;
    currentGlobals.clearColour = colour;
}

void K3D_LodOffsetSet(i64 offset) { currentGlobals.lodOffset = u8(offset); }

// 0x4D10D0: `(uint)fVar3 >> 3 | (uint)bVar1 << 0x1d`, the float read as its bits (MOVSS into the
// compared register, no conversion).
u32 renderListKey(f32 depth, u8 zList) {
    return (std::bit_cast<u32>(depth) >> kDepthKeyShift) | (u32(zList) << kZListKeyShift);
}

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

std::vector<u32> collectionOrder(const std::vector<u64>& ranks) {
    std::vector<u32> ranked;
    for (size_t i = 0; i < ranks.size(); i++) {
        if (ranks[i] != kNoCollectionRank) ranked.push_back(u32(i));
    }

    std::stable_sort(ranked.begin(), ranked.end(), [&](u32 left, u32 right) { return ranks[left] < ranks[right]; });

    std::vector<u32> order(ranks.size());
    size_t next = 0;
    for (size_t i = 0; i < ranks.size(); i++) order[i] = ranks[i] == kNoCollectionRank ? u32(i) : ranked[next++];

    return order;
}

// 0x4A6BA0: nothing to do below two entries, the exchange sort below 60 (0x3C), the radix sort from
// there.
std::vector<u32> renderListSort(const std::vector<u32>& keys) {
    if (keys.size() < 2) {
        std::vector<u32> order(keys.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = u32(i);
        return order;
    }

    return keys.size() < kRadixSortMinEntries ? exchangeSort(keys) : radixSort(keys);
}

}  // namespace LyN::K3D
