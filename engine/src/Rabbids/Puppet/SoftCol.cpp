#include "Rabbids/Puppet/SoftCol.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Reflection/Reflection.h"

namespace sharedLib {

using namespace Rabbids;

namespace {

// The zone query of compute() and the zone's setup of init()
constexpr i64 kSoftColZdeClass = 0x13;             // OBJ_MDFGetByID's component class: the zones (ZDE)
constexpr i64 kSoftColZoneId = 0xB;                // the zone's ID: the bodies' soft collision zone (11)
constexpr i64 kSoftColFilterClass = 0x10001;       // SCR_AddFilter id: a modifier of class a (QueryFilters.h)
constexpr i64 kSoftColFilterId = 0x90001;          // SCR_AddFilter id: a modifier of ID a (QueryFilters.h)
constexpr i64 kSoftColLayer = 3;                   // ZDE_LayerSet's layer (0x100130E0)
constexpr i64 kSoftColMaxOverlaps = 10;            // the zones one query returns at most (0x10012D00)
constexpr u32 kSoftColUpwardBit = 8;               // a zone with this custom bit makes the push go straight up
constexpr f32 kSoftColCoincideDistance = 0.0001f;  // below it the zones sit on each other: a random direction
constexpr f32 kSoftColTwoPi = 6.2831855f;          // the random direction's angle: the table's next entry times 2 pi
constexpr f32 kSoftColQuarterPi = 0.78539819f;     // 45 degrees: the cone in front where an upward zone lifts

}  // namespace

void SoftCol::load(const reflx::View& view) {
    Tuning tuning(view, "sharedLib::SoftCol");
    bits_ = tuning.readUint("i_CBits");
    excluded_ = tuning.readUint("i_ExcludedCBits");
    curve_ = curveGet(tuning.readKey("c_SpeedByPenetration"));
}

void SoftCol::init(OBJ* object) {
    // 0x100130E0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    object_ = object;
    zone_ = ai.OBJ_MDFGetByID(object, kSoftColZdeClass, kSoftColZoneId);
    ai.ZDE_CustomBitsSet(zone_, i64(i32(bits_)), 0);
    ai.ZDE_LayerSet(zone_, kSoftColLayer);
    pushed_ = false;
    met_ = 0;
}

bool SoftCol::applied() const {
    // 0x10012C60
    return g_AIFunctionTable->MDF_IsApply(zone_) != 0;
}

void SoftCol::applySet(bool on) {
    // 0x10012C80
    g_AIFunctionTable->MDF_ControlApplySet(zone_, on ? 1 : 0);
    if (!on) {
        pushed_ = false;
        met_ = 0;
    }
}

void SoftCol::bitsSet(u32 set, u32 clear) {
    // 0x10012CC0
    bits_ = (~clear & bits_) | set;
    g_AIFunctionTable->ZDE_CustomBitsSet(zone_, i64(i32(set)), i64(i32(clear)));
}

Gear::Vec3 SoftCol::compute(f32 scale) {
    // 0x10012D00 (its dt isn't read)
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    met_ = 0;
    Gear::Vec3 out{};

    // The zones (class 0x13) of ID 11 the zone's body overlaps, at most 10
    ai.SCR_AddFilter(kSoftColFilterClass, kSoftColZdeClass, 0, 0, 0);
    ai.SCR_AddFilter(kSoftColFilterId, kSoftColZoneId, 0, 0, 0);
    MDF* zones[kSoftColMaxOverlaps];
    const i64 count = ai.ZDE_OverlapSnPBvBvGetAllMdf(zone_, zones, kSoftColMaxOverlaps);

    // [I] MTH_FloatCurve has no null test in the DLL; a missing curve reads 0
    auto speedByPenetration = [&](f32 penetration) { return curve_ ? ai.MTH_FloatCurve(curve_, penetration) : 0.0f; };
    if (count != 0) {
        Gear::Vec3 ownPosition;
        ai.ZDE_GlobalPosGet(zone_, &ownPosition);
        const f32 ownSize = ai.ZDE_SizeGet(zone_) * scale;

        for (i64 i = 0; i < count; i++) {
            const u32 bits = u32(ai.ZDE_CustomBitsGet(zones[i]));
            if (excluded_ & bits) continue;

            Gear::Vec3 otherPosition;
            ai.ZDE_GlobalPosGet(zones[i], &otherPosition);
            const Gear::Vec3 toOther{otherPosition.x - ownPosition.x, otherPosition.y - ownPosition.y,
                                     otherPosition.z - ownPosition.z};
            met_ |= bits;

            f32 distance = std::sqrt(toOther.y * toOther.y + toOther.x * toOther.x + toOther.z * toOther.z);
            Gear::Vec3 away;
            if (kSoftColCoincideDistance <= distance) {
                const f32 inverseDistance = 1.0f / distance;
                away = {-toOther.x * inverseDistance, -toOther.y * inverseDistance, -toOther.z * inverseDistance};
            } else {
                // On top of each other: a random horizontal direction (the table, x 2 pi about Z)
                distance = 0.0f;
                away = rotateCW({1, 0, 0}, g_zd_RandomTable.next() * kSoftColTwoPi, {0, 0, 1});
            }

            if ((bits & kSoftColUpwardBit) == 0) {
                const f32 speed = speedByPenetration((distance - ai.ZDE_SizeGet(zones[i])) / ownSize);
                out.x = out.x + away.x * speed;
                out.y = out.y + away.y * speed;
            } else {
                // A zone with bit 8 within 45 degrees in front: straight up, and no more
                const Gear::Vec3 sight = object_->sightGet();
                const f32 front = sight.y * toOther.y + sight.x * toOther.x + sight.z * toOther.z;
                if (ai.MTH_FloatCos(kSoftColQuarterPi) * distance < front) {
                    out = {0.0f, 0.0f, 2.0f};
                    break;
                }
            }
        }
    }

    // The total clamped to the curve at 0 (1.5)
    const f32 maxSpeed = speedByPenetration(0.0f);
    const f32 length = std::sqrt(out.y * out.y + out.x * out.x + out.z * out.z);
    if (maxSpeed < length) {
        const f32 scaleDown = maxSpeed / length;
        out = {scaleDown * out.x, scaleDown * out.y, scaleDown * out.z};
    }

    pushed_ = 0.0f < length;
    return out;
}

}  // namespace sharedLib
