#include "Rabbids/Puppet/SoftCol.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Reflection/Reflection.h"

namespace sharedLib {

using namespace Rabbids;

namespace {
constexpr i64 kZde = 0x13, kSoftColZone = 0xB;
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
    zone_ = ai.OBJ_MDFGetByID(object, kZde, kSoftColZone);
    ai.ZDE_CustomBitsSet(zone_, i64(i32(bits_)), 0);
    ai.ZDE_LayerSet(zone_, 3);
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
    ai.SCR_AddFilter(0x10001, kZde, 0, 0, 0);
    ai.SCR_AddFilter(0x90001, kSoftColZone, 0, 0, 0);
    MDF* zones[10];
    const i64 n = ai.ZDE_OverlapSnPBvBvGetAllMdf(zone_, zones, 10);

    // [I] MTH_FloatCurve has no null test in the DLL; a missing curve reads 0
    auto curve = [&](f32 x) { return curve_ ? ai.MTH_FloatCurve(curve_, x) : 0.0f; };
    if (n != 0) {
        Gear::Vec3 me;
        ai.ZDE_GlobalPosGet(zone_, &me);
        const f32 mySize = ai.ZDE_SizeGet(zone_) * scale;
        for (i64 i = 0; i < n; i++) {
            const u32 bits = u32(ai.ZDE_CustomBitsGet(zones[i]));
            if (excluded_ & bits) continue;
            Gear::Vec3 o;
            ai.ZDE_GlobalPosGet(zones[i], &o);
            const Gear::Vec3 d{o.x - me.x, o.y - me.y, o.z - me.z};
            met_ |= bits;
            f32 dist = std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
            Gear::Vec3 away;
            if (0.0001f <= dist) {
                const f32 k = 1.0f / dist;
                away = {-d.x * k, -d.y * k, -d.z * k};
            } else {
                // On top of each other: a random horizontal direction (the table, × 2π about Z)
                dist = 0.0f;
                away = rotateCW({1, 0, 0}, g_zd_RandomTable.next() * 6.2831855f, {0, 0, 1});
            }

            if ((bits & 8) == 0) {
                const f32 c = curve((dist - ai.ZDE_SizeGet(zones[i])) / mySize);
                out.x = out.x + away.x * c;
                out.y = out.y + away.y * c;
            } else {
                // A zone with bit 8 within 45° in front: straight up, and no more
                const Gear::Vec3 s = object_->sightGet();
                const f32 front = s.y * d.y + s.x * d.x + s.z * d.z;
                if (ai.MTH_FloatCos(0.78539819f) * dist < front) {
                    out = {0.0f, 0.0f, 2.0f};
                    break;
                }
            }
        }
    }

    // The total clamped to the curve at 0 (1.5)
    const f32 c0 = curve(0.0f);
    const f32 len = std::sqrt(out.y * out.y + out.x * out.x + out.z * out.z);
    if (c0 < len) {
        const f32 k = c0 / len;
        out = {k * out.x, k * out.y, k * out.z};
    }

    pushed_ = 0.0f < len;
    return out;
}

}  // namespace sharedLib
