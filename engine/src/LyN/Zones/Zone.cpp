#include "Zones/Zone.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Math/Trmatrix.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "World/WorldNatives.h"
#include "Zones/ZoneModifier.h"
#include "Gear/Logging/Trace.h"

// The zone file reader and its tests, and the zones' overlap queries (Zones/Zone.h). In this order:
//   Zone   parse (the .zde file, 0x80B220), contains, worldCenter, size (the random point is Zones/ZonePoint.cpp)
//   World  overlapObjects, overlapObjectsAt, overlapModifiers over the zone body's overlap reports (0x7752E0)
// Was: zone.cpp (the zone), world.cpp (the overlap queries).
// Specified by docs/formats/physics.md 3.3 and A.4, docs/formats/motion.md 4.8.

namespace LyN::Zones {

namespace {

// The .zde file (0x80B220): the modifier header (0x6ECBB0), then the zone's own fields, gated by the file's version
constexpr u32 kModifierHeaderMagic = 0xC0DEC0DEu;  // the modifier header's magic
constexpr u16 kHeaderVersionExtraBytes = 3;        // the header version with two more bytes
constexpr size_t kHeaderExtraBytesSize = 2;
constexpr size_t kHeaderIdsSize = 2 + 2 + 4;       // the class, the ID, the prefab reference
constexpr size_t kDiscardedWordSize = 4;           // a word the loader reads past without keeping it

constexpr u32 kVersionNoLayer = 0;                 // version 0 has no layer bitfield
constexpr u32 kVersionOldBoxShapes = 1;            // version 1 moves the box shape ids down (parse)
constexpr u32 kVersionExtraWord = 3;               // versions 3 and 4 carry a discarded word after the design flags
constexpr u32 kVersionByte35 = 4;                  // the first version with +0x35
constexpr u32 kVersionConfigIndex = 5;             // the first version with m_configIndex
constexpr u32 kVersionNavmesh = 6;                 // the first version with the navmesh fields
constexpr u32 kVersionNoTrailingWord = 7;          // the versions before this carry a discarded word after the shape

constexpr u32 kLayerBitfieldMask = 0xFF;           // the bitfield's low byte: the layers
constexpr size_t kNavmeshDiscardedSize = 4 + 1 + 1 + 1;  // the navmesh layer mask, area type mask, operation, priority

// The object's control flag that keeps an object out of the zones' overlap lists (0x602FE0: [I] the object is active
// when kControlApplied is set and this one is not, deviations.md #5)
constexpr u32 kControlExcluded = 0x20000000u;

constexpr size_t kKeyTextSize = 16;  // the object key as 8 hex digits and the terminator

}  // namespace

Zone parse(const LyN::Resource::Resource& resource) {
    // 0x80B220
    resource.expectTag("ZDE");
    const u32 version = resource.version();
    LyN::Resource::Reader reader(resource.data());

    // The modifier header (0x6ECBB0): magic, version (3: two more bytes), flags, type, ID, the
    // prefab reference
    if (reader.readU32() != kModifierHeaderMagic) throw Gear::LoadError(".zde: no modifier header");

    const u16 headerVersion = reader.readU16();
    if (headerVersion == kHeaderVersionExtraBytes) reader.skip(kHeaderExtraBytesSize);

    Zone zone;
    zone.headerFlags = reader.readU32();  // mu32_Flags
    reader.skip(kHeaderIdsSize);  // the class, the ID, the prefab reference

    if (version != kVersionNoLayer) {
        const u32 bitfield = reader.readU32();

        if ((bitfield & kLayerBitfieldMask) == 0) {
            zone.layer = 0;
        } else {
            u8 bit = 0;
            while (((1u << bit) & bitfield) == 0) bit++;
            zone.layer = bit;
        }

        if (Zone::kLayerLast < zone.layer) zone.layer = Zone::kLayerDefault;
    }

    u8 shape = reader.readU8();
    if (version == kVersionOldBoxShapes) {
        if (shape == Zone::kShapeBoxIdentity) shape = Zone::kShapeBoxAtPosition;
        if (shape == Zone::kShapeBoxAtPosition) shape = Zone::kShapeBox;
    }

    zone.flags = reader.readU8();
    zone.byte35 = version < kVersionByte35 ? 0 : reader.readU8();
    zone.designFlags = reader.readU32();
    if (kVersionExtraWord <= version && version < kVersionConfigIndex) reader.skip(kDiscardedWordSize);
    if (kVersionConfigIndex <= version) zone.configIndex = reader.readU32();

    zone.shape = shape;  // 0x75DBD0

    auto readVec3 = [&] {
        Gear::Vec3 point;
        point.x = reader.readF32();
        point.y = reader.readF32();
        point.z = reader.readF32();

        return point;
    };

    if (shape == Zone::kShapeSphere) {  // 0x548850
        zone.radius = reader.readF32();
        zone.center = readVec3();
        reader.skip(kDiscardedWordSize);
    } else if (shape < Zone::kShapeCount) {  // 0x548740
        zone.min = readVec3();
        zone.max = readVec3();
        zone.center = readVec3();
        reader.skip(kDiscardedWordSize);
    }

    if (version < kVersionNoTrailingWord) reader.skip(kDiscardedWordSize);

    if (kVersionNavmesh <= version) {
        zone.affectsNavmesh = reader.readU32() != 0;
        reader.skip(kNavmeshDiscardedSize);  // the navmesh layer mask, area type mask, operation, priority: discarded
    }

    return zone;
}

bool Zone::contains(const Gear::Mat4& objectWorld, Gear::Vec3 point) const {
    const LyN::Math::TrMatrix transform = LyN::Math::TrMatrix::fromMat4(objectWorld);
    const Gear::Vec3 offset = point - transform.t;
    Gear::Vec3 local{LyN::Math::dot(offset, {transform.r[0], transform.r[1], transform.r[2]}),
                     LyN::Math::dot(offset, {transform.r[4], transform.r[5], transform.r[6]}),
                     LyN::Math::dot(offset, {transform.r[8], transform.r[9], transform.r[10]})};

    if (transform.scaled() && !(flags & kFlagScaleNotApplied)) {
        const Gear::Vec3 scale = LyN::Math::scaleOf(transform);
        local = {local.x / scale.x, local.y / scale.y, local.z / scale.z};
    }

    if (shape == kShapeSphere) {
        const Gear::Vec3 fromCenter = local - center;

        return LyN::Math::lengthSq(fromCenter) <= radius * radius;
    }

    if (shape < kShapeCount) {
        // 0x75E6E0: the half-extents and the box's own centre
        const Gear::Vec3 half{(max.x - min.x) * 0.5f, (max.y - min.y) * 0.5f, (max.z - min.z) * 0.5f};
        const Gear::Vec3 boxCenter{center.x + half.x + min.x, center.y + half.y + min.y, center.z + half.z + min.z};

        return std::fabs(local.x - boxCenter.x) <= half.x && std::fabs(local.y - boxCenter.y) <= half.y &&
               std::fabs(local.z - boxCenter.z) <= half.z;
    }

    return false;
}

Gear::Vec3 Zone::worldCenter(const Gear::Mat4& objectWorld) const {
    // 0x75CFA0: 0x75D090 (the centre, (0, 0, 0) without a shape), through 0x75CEA0's matrix (the
    // object's, scaled unless flag 1: 0x479230), plus its translation (0x498AD0)
    if (shape >= kShapeCount) return {};

    const LyN::Math::TrMatrix transform = LyN::Math::TrMatrix::fromMat4(objectWorld);
    if (transform.scaled() && !(flags & kFlagScaleNotApplied)) return LyN::Math::mulPoint(transform, center);

    return Gear::Vec3{transform.t.x + center.x * transform.r[0] + center.y * transform.r[4] + center.z * transform.r[8],
                      transform.t.y + center.x * transform.r[1] + center.y * transform.r[5] + center.z * transform.r[9],
                      transform.t.z + center.x * transform.r[2] + center.y * transform.r[6] +
                          center.z * transform.r[10]};
}

f32 Zone::size() const {
    // 0x75D390: a sphere's radius; a box's largest of (max − min)'s components
    if (shape == kShapeSphere) return radius;
    if (shape >= kShapeCount) return 0.0f;

    f32 extentX = max.x - min.x;
    f32 largestXY = max.y - min.y;
    const f32 extentZ = max.z - min.z;

    if (0.0f <= extentX - largestXY) largestXY = extentX;
    if (0.0f <= largestXY - extentZ) return largestXY;

    return extentZ;
}

namespace {

// Tools: ZD_ZONE_TRACE=<text> prints, to stderr, each query of the zones whose object's key (8 hex digits) contains
// the text ("1" every zone): the physics frame it ran in (the steps done), the zone's body and object positions
// (the body is where the last pre-frame left it) and the pairs the library's step left for it, per report
// {state, the other's object key}. For tools/check_zone_pairs.py
void traceQuery(const Modifier& zone, const LyN::Motion::PhysicsBody& body) {
    const char* filter = Gear::traceText(Gear::Channel::Zone);
    if (!filter || !zone.owner()) return;

    char key[kKeyTextSize];
    std::snprintf(key, sizeof key, "%08X", zone.owner()->key());
    if (std::strcmp(filter, "1") != 0 && !std::strstr(key, filter)) return;

    const Gear::Vec3 bodyPosition = body.position();
    const Gear::Mat4& objectMatrix = zone.owner()->matrix;
    Gear::trace(Gear::Channel::Zone, "zone-query %s frame %u body %.4f,%.4f,%.4f object %.4f,%.4f,%.4f reports", key,
                LyN::Motion::Physics::instance() ? LyN::Motion::Physics::instance()->frame() : 0u, bodyPosition.x,
                bodyPosition.y, bodyPosition.z, objectMatrix.at(0, 3), objectMatrix.at(1, 3), objectMatrix.at(2, 3));

    for (size_t i = 0; i < body.overlapCount(); i++) {
        const LyN::Motion::OverlapReport& report = body.overlap(i);
        const LyN::Zones::Modifier* other = report.other ? report.other->entity().zone : nullptr;
        Gear::trace(Gear::Channel::Zone, " %u:%08X", report.state,
                    other && other->owner() ? other->owner()->key() : 0u);
    }

    Gear::trace(Gear::Channel::Zone, "\n");
}

}  // namespace

template <typename F>
void World::pairs(const Modifier& zone, F visit) {
    // 0x7752E0: the zone active (0x775DE0) and its shape wrapper there (0x75D330). The reports of body 0 (vt+0x28(0)'s
    // +0x6C, count +0x70), each but type 3 (a deactivated body): the report's other body's modifier (vt+0x20) and
    // object (vt+0x14), kept when the object is active (0x602FE0) and passes the object and modifier filters
    // (0x63CDB0, 0x63CBF0)
    LyN::Motion::PhysicsEntity* entity = zone.entity();
    if (!zone.active() || !zone.owner() || !entity || !entity->inWorld()) return;

    LyN::Motion::PhysicsBody& body = entity->body(0);
    if (body.shapes().empty()) return;

    traceQuery(zone, body);

    const LyN::World::QueryFilters& filters = LyN::World::queryFilters();

    for (size_t i = 0; i < body.overlapCount(); i++) {
        const LyN::Motion::OverlapReport& report = body.overlap(i);
        if (report.state == 3 || !report.other) continue;

        Modifier* other = report.other->entity().zone;
        if (!other || !other->owner()) continue;

        LyN::Objects::GameObject& object = *other->owner();

        // 0x602FE0, 0x63CDB0, 0x63CBF0
        if (!(object.control & LyN::Objects::GameObject::kControlApplied) || (object.control & kControlExcluded))
            continue;
        if (!filters.objectPasses(object) || !filters.modifierPasses(*other)) continue;
        if (!visit(*other)) return;
    }
}

size_t World::overlapObjects(const Modifier& zone, OBJ** out, size_t maxCount) {
    // 0x7752E0 (objects)
    if (!out) return 0;

    size_t count = 0;

    pairs(zone, [&](Modifier& other) {
        OBJ* object = other.owner();
        if (std::find(out, out + count, object) != out + count) return true;

        out[count++] = object;

        return count != maxCount;
    });

    return count;
}

size_t World::overlapObjectsAt(const Modifier& zone, OBJ** out, size_t maxCount) {
    // 0x7752E0 (objects, the point test before the list's)
    if (!out) return 0;

    size_t count = 0;

    pairs(zone, [&](Modifier& other) {
        LyN::Objects::GameObject& owner = *other.owner();
        const Gear::Vec3 at{owner.matrix.at(0, 3), owner.matrix.at(1, 3), owner.matrix.at(2, 3)};
        if (!zone.overlapPos(at)) return true;

        OBJ* object = other.owner();
        if (std::find(out, out + count, object) != out + count) return true;

        out[count++] = object;

        return count != maxCount;
    });

    return count;
}

size_t World::overlapModifiers(const Modifier& zone, MDF** out, size_t maxCount) {
    // 0x7752E0 (modifiers)
    if (!out) return 0;

    size_t count = 0;

    pairs(zone, [&](Modifier& other) {
        MDF* modifierHandle = other.handle();
        if (std::find(out, out + count, modifierHandle) != out + count) return true;

        out[count++] = modifierHandle;

        return count != maxCount;
    });

    return count;
}

}  // namespace LyN::Zones
