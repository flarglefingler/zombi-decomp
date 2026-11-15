// rabbids::Door under the zombies' hits (docs/gpe/doors.md 11.5): the hits a bashing zombie
// lands (the path follower's door bash, rabbids/behaviours/bunny/behaviour_path_move_links.cpp), the shake they
// give the closed door, and the dust of each part of the damage.
#include <cmath>

#include "rabbids/gpe/door.h"
#include "rabbids/interfaces.h"
#include "rabbids/random.h"

namespace rabbids {

namespace {

constexpr i64 kNoFlags = i64(0xFFFFFFFFu);  // the helper's play flags (0x1003A180's −1, 0)
constexpr i32 kItemExplo = 4, kItemShake = 5, kItemBoom = 6, kItemCrac = 7;

// DAT_103734D0..E4: the wood door's three dust templates, then the metal door's
constexpr u32 kDustKeys[6] = {0x4BD03ADA, 0x4BD03AF5, 0x4BD03AF7, 0x4BD03B3D, 0x4BD03B41, 0x4BD03B45};
zd_OBJ* g_dust[6] = {};

}  // namespace

void Door::dustTemplatesLoad() {
    // 0x10157260: each template, while it's still null, from its key (DAT_1035C2E4 vt+0x18)
    for (int i = 0; i < 6; i++)
        if (!g_dust[i]) g_dust[i] = g_ai_EngineInterface->zd_ObjectGet(kDustKeys[i]);
}

zd_OBJ* Door::dustTemplate(int part) const { return g_dust[(doorType_ == 0 ? 0 : 3) + part]; }

void Door::zombieHit(f32 amount, bool hit) {
    // 0x101524B0
    const f32 needed = damageNeeded();  // 0x10152ED0
    if (doorType_ != 0 || needed < 0.0f) {
        // A metal or fake door, or a locked one: the hits only add up toward the zombies giving up
        damageBlocked_ = amount + damageBlocked_;
        if (7.0f < damageBlocked_) damageTimerOn_ = true;
        if (!hit) {
            hitLatch_ = false;
            return;
        }

        if (!hitLatch_) {
            hitLatch_ = true;
            sounds_.playItem(kItemBoom, false, nullptr, 0, false, kNoFlags);  // 0x1003A180(6, 0, ...)
        }

        return;
    }

    if (!(flags_ & kFlagLate)) return;  // once a frame (the late update sets it)
    if (!hit) {
        hitLatch_ = false;
    } else if (!hitLatch_) {
        hitLatch_ = true;

        // Boom through its first part (with the locks' strength), Crac past it
        sounds_.playItem(damage_ <= damageExtra_ + breaking1_ ? kItemBoom : kItemCrac, false, nullptr, 0, false,
                         kNoFlags);
    }

    flags_ &= ~kFlagLate;
    damage_ = amount + damage_;

    // Each lock's damage (0x1016D1D0: the barricades' boards)
    for (DoorBlocker& l : locks_) l.damage(damage_);
}

void Door::scriptBreak(bool hasTime, f32 timeToBreak) {
    // 0x101537C0 (Exec_Break): the hitter a metre in front of the door (its object's position plus its
    // sight, vt+0x18 and vt+0x2C), the frame's shake and hit scaled by the damage the door takes over
    // the time given (none or not positive: the frame's, and no damage)
    const f32 needed = damageExtra_ + breaking1_ + breaking2_;
    const f32 t = hasTime ? timeToBreak : needed;
    const core::Vec3 p = object->zd_PosGet(), y = object->zd_SightGet();

    storedOpener_ = core::Vec3{y.x + p.x, y.y + p.y, y.z + p.z};  // +0x64C
    const f32 scale = t <= 0.0f ? 1.0f : needed / t;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    shake(ai.TIME_GetDT() * scale);  // 0x101563C0
    const f32 amount = 0.0f < t ? ai.TIME_GetDT() * scale : 0.0f;
    zombieHit(amount, g_zd_RandomTable.next() * 100.0f < 20.0f);  // 0x101524B0
}

void Door::shake(f32 dt) {
    // 0x101563C0
#pragma clang fp contract(off)
    const f32 dmg = damage_;
    if (breaking1_ < dmg) {
        const f32 part1 = damageExtra_ + breaking1_;
        if (part1 < dmg) {
            if (!(breaking2_ + part1 < dmg)) {
                shakeCurve_ = shakeHeavy_;  // +0x264
                dust_ = dustTemplate(1);    // DAT_103734D4 / E0
            }
        } else {
            shakeCurve_ = shakeSlight_;  // +0x254
            dust_ = dustTemplate(0);     // DAT_103734D0 / DC
        }
    } else {
        shakeCurve_ = shakeSlight_;
        dust_ = dustTemplate(0);
    }

    // A hit starts a shake, with the Shake sound (tracked) and the dust at its first move (0x800)
    if (hitLatch_ && !shaking_) {
        flags_ |= 0x800;
        shakeTimer_ = 0.0f;
        shaking_ = true;
        sounds_.playItem(kItemShake, true, nullptr, 0, false, kNoFlags);
    }

    f32 offset = 0.0f;
    f32 side = 1.0f;
    if (shaking_) {
        if (!shakeSoundOnce_) {
            // 0x10156582: the latch (+0x61C, a float, 0 until the door's first shake and again after its reset) set
            // to 1, and the sound system makes the door's propagation probe ahead (slib::ai vt+0x150 =
            // 0xC33640 -> 0x5CD200, bone 0xFF), so that the sounds of the door's bangs find it warm
            shakeSoundOnce_ = true;
            g_slib_ai->zd_EmitterRegister(object, 0xFF);
        }

        shakeTimer_ = shakeTimer_ + dt;
        offset = shakeCurve_ ? g_AIFunctionTable->MTH_FloatCurve(shakeCurve_, shakeTimer_) : 0.0f;  // 0x10011490
        const f32 maxX = shakeCurve_ ? g_AIFunctionTable->MTH_FloatCurveMaxXGet(shakeCurve_) : 0.0f;
        if (maxX <= shakeTimer_) {
            shaking_ = false;
            hitLatch_ = false;
        }
    }

    const core::Vec3 zero{};
    if (1e-07f < std::fabs(offset) &&
        (storedOpener_.x != zero.x || storedOpener_.y != zero.y || storedOpener_.z != zero.z)) {
        // Along its sight, away from the hitter, from its initial position
        const core::Vec3 s = object->zd_SightGet();
        const core::Vec3 p = object->zd_PosGet();
        if ((p.y - storedOpener_.y) * s.y + (p.x - storedOpener_.x) * s.x + (p.z - storedOpener_.z) * s.z < 0.0f)
            side = -1.0f;
        const core::Vec3 s2 = object->zd_SightGet();
        const core::Vec3 to{s2.x * offset * side + initPosition_.x, initPosition_.y + s2.y * offset * side,
                            initPosition_.z + s2.z * offset * side};

        object->zd_PosSet(&to);  // vt+0x1C
        if (flags_ & 0x800) {
            dustSpawn(dust_);
            flags_ &= ~0x800u;
        }
    }
}

void Door::dustSpawn(zd_OBJ* dust) {
    // 0x10155E20: at the door's position, its sight the initial X reversed and its banking the
    // rotation axis
    if (!dust) return;
    zd_OBJ* copy = g_AIFunctionTable->OBJ_Duplicate(dust);
    if (!copy) return;
    const core::Vec3 at = object->zd_PosGet();
    copy->zd_PosSet(&at);  // vt+0x1C
    const core::Vec3 sight{-initX_.x, -initX_.y, -initX_.z};
    copy->zd_SightBankingSet(&sight, &axis_);  // vt+0x30
    g_AIFunctionTable->OBJ_ControlApplySet(copy, 1);
    g_AIFunctionTable->OBJ_ControlRenderSet(copy, 1);
}

}  // namespace rabbids
