// rabbids::Door's states (docs/gpe/doors.md 5, 6): their enters, exits and updates, as the
// definition 0x10152FA0 hooks them (door.cpp, machineBuild).

#include <cmath>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Math/Vector.h"

namespace rabbids {

namespace {
constexpr f32 kDegToRad = 0.017453292f;  // 0x1031EE38
constexpr f32 kRadToDeg = 57.295776f;    // 0x10321958
constexpr i64 kNoFlags = i64(0xFFFFFFFFu);  // the helper's play flags (0x1003A180's −1, 0)
}  // namespace

void Door::closedEnter() {
    // 0x10153F50
    previousState_ = state_;
    flags_ = (flags_ & ~kFlagOpen) | kFlagClosed;
    state_ = kClosed;
    damage_ = damagePrev_ = 0;
    damageBlocked_ = 0;
    navDelay_ = navlinkHeavyDoorDelay_;
    if (motion81_) g_AIFunctionTable->MDF_ControlApplySet(motion81_, 1);
    promptClosedSide();
    m_OpenCloseCallback->promptRefresh();  // 0x1015E020
    damage_ = 0;
    damageBlocked_ = 0;
    unstick();  // 0x10152730
    if (saveOnState_ && m_InitialState != 0) {
        m_InitialState = 0;
        saveRecord();
    }
}

void Door::closedExit() {
    // 0x10154070
    flags_ &= ~kFlagClosed;
}

void Door::closedUpdate(f32 dt) {
    // 0x10153D40 with the tick's dt
    if (m_AutoOpening) {
        if ((flags_ & kFlagAutoOpen) && (flags_ & kFlagIdle)) open(nullptr, false, false, 0);
        flags_ = (flags_ & ~kFlagAutoOpen) | ((flags_ & kFlagIdle) ? 0u : kFlagAutoOpen);  // 0x1000 = not idle
    }

    damageExtra_ = 0;
    const f32 needed = damageNeeded();  // 0x10152ED0
    if (needed < 0.0f) {
        const f32 f = breaking1_ - dt * 2.0f;
        if (f - damage_ < 0.0f) damage_ = f;
    } else {
        damageExtra_ = needed;
    }

    // The streaming and special gates ([I] they refuse)
    const bool gated = streaming_ || special_;
    if (!gated && breaking1_ + damageExtra_ + breaking2_ < damage_ && m_DoorType != 1) {
        // Broken by the zombies' hits (door_zombies.cpp): burst open away from the hitter (the
        // smash motion, Explo, the third part's dust and its copy, 0x10155E20) or destroyed
        if (!smashDestroy_) {
            open(nullptr, true, false, 0);
            flags_ = (flags_ & ~kFlagUsed) | kFlagSmash;
            hitEnemies_ = true;
            sounds_.playItem(4, true, nullptr, 0, false, kNoFlags);
            dust_ = dustTemplate(2);  // DAT_103734D8 / E4 (0x1001DD40)
            dustSpawn(dust_);
        } else {
            machine_.post(kDestroy);
        }
    }

    shake(dt);  // 0x101563C0
}

void Door::waitLoadingExit() {
    // 0x101555D0: the game flow's loading text off (0x101A1490(0)); a special door's flags
    // (0x101A1470(0, 0), 0x101A1500(0): [I] the special doors aren't mirrored)
    if (special_) return;
    if (GameFlow* gf = GameFlow::instance()) gf->loadingTextSet(false);
}

void Door::waitLoadingUpdate() {
    // 0x10155500: the game flow's loading text on (0x101A1490(1)), whatever the distance; a special
    // door's flags with player 0 within √10 m (0x101A1470, 0x101A1500: [I] not mirrored)
    if (special_) return;
    if (GameFlow* gf = GameFlow::instance()) gf->loadingTextSet(true);
}

void Door::movingEnter() {
    // 0x101547F0: a shaken door put back at its position; MOTION's kinematic body off, its door
    // zone on
    if (shaking_) {
        shaking_ = false;
        object->posSet(&initPosition_);
    }

    bodiesSet(false, true);
}

void Door::movingExit() {
    // 0x10154890
    bodiesSet(true, false);
}

void Door::openingEnter() {
    // 0x10155140
    flags_ |= kFlagOpening;
    previousState_ = state_;
    state_ = kOpening;
    if (motion81_) g_AIFunctionTable->MDF_ControlApplySet(motion81_, 0);

    // The prompt: CLOSE and any view direction, or (after a use: 0x100, set after this enter) OPEN
    if (!(flags_ & kFlagUsed)) {
        promptOpenSide();
    } else {
        m_OpenCloseCallback->textSet(textOpen_);
        if (m_OpenCloseCallback->allowedAngle() == 360.0f) m_OpenCloseCallback->allowedAngleSet(savedAllowedAngle_);
    }

    m_OpenCloseCallback->promptRefresh();  // 0x1015E020
    flags_ &= ~kFlagIdle;
    m_OpenCloseCallback->promptShow(false);  // vt+0x58(0)
    if (flags_ & kFlagStartSound) {
        sounds_.trackedStop();                                   // 0x1003A4B0
        sounds_.playItem(2, true, nullptr, 0, false, kNoFlags);  // Open_Start
        flags_ &= ~kFlagStartSound;
    }

    if (!lockActiveOfType(4)) locksOff();  // 0x10155F40
    if (ScannerPickable* s = instanceOf<ScannerPickable>(object)) s->retiredSet(true);  // 0x1001B0F0: +0xC3

    // With the AI manager's game manager, the door's marker out (0x102893A0(object, none))
    if (GameManager* gm = GameManager::instance()) gm->markerRemove(object, nullptr);
    if (m_OpeningType == 0 && zone_) {
        // The objects whose body zone (class 0x13, ID 13) overlaps the door's zone; those that are
        // enemies (0x101512F0: their first rabbids::BaseEnemy_Puppet, hash 0xCC47DB34) on the side
        // the leaf swings into ((enemy - door) . -direction * sight > 0) are hit: a default body part
        // (0x1001D380(0)), then 0x10010780(the found object's modifier of rank 0, paf 0x8020, the
        // offset from the door to the enemy's puppet, damage 0, impulse 40, the door as sender, the
        // puppet's position 1.2 m up, weapon type 6, 0, 0): the zombie's pushed reaction (0x80025,
        // BunnyActor's 0x10096850), as the player's shove
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        ai.SCR_AddFilter(0x10001, 0x13, 0, 0, 0);
        ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
        OBJ* found[8] = {};
        const i64 n = ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, 8);
        for (i64 i = 0; i < n && i < 8; i++) {
            const BaseEnemy_Puppet* enemy = instanceOf<BaseEnemy_Puppet>(found[i]);
            if (!enemy) continue;
            const Gear::Vec3 y = object->sightGet();  // vt+0x2C
            const f32 k = -direction_;
            const Gear::Vec3 swing{y.x * k, y.y * k, y.z * k};
            const Gear::Vec3 e = enemy->object->posGet(), d = object->posGet();
            const Gear::Vec3 off{e.x - d.x, e.y - d.y, e.z - d.z};

            if (!(0.0f < off.x * swing.x + off.y * swing.y + off.z * swing.z)) continue;
            MDF* target = ai.OBJ_MdfByRankGet(found[i], 0);
            const Gear::Vec3 at{e.x, e.y, e.z + 1.2f};
            pafMessageSend(target, 0x8020, off, 0.0f, 40.0f, this, at, 6, 0, 0, DamageInfoBodyPart{}, nullptr);
        }
    }

    progress_ = 0;
}

void Door::openingExit() {
    // 0x101554E0
    flags_ = (flags_ & ~(kFlagOpening | kFlagSmash | kFlagUsed)) | kFlagIdle;
    hitEnemies_ = false;
}

void Door::openingUpdate(f32 dt) {
    // 0x10154A90
    smashDelayUpdate(dt);  // 0x10156EA0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (m_OpeningType == 0) {
        Gear::Vec3 y = object->sightGet();  // vt+0x2C
        const f32 angle = m_RotationAngle;
        f32 step = 0;  // the turn this frame (rad), before the direction

        // The speed: the curve at the fraction turned (type 0) or the angle over the time (type 1);
        // the smash motion's own (0x80) with its fields
        const bool smashing = (flags_ & kFlagSmash) != 0;
        const i32 type = smashing ? smashRotationType_ : m_RotationType;
        MathCurve* curve = smashing ? m_SmashCurveSpeed : m_CurveSpeed;
        const f32 time = smashing ? smashRotationTime_ : m_RotationTime;

        if (type == 0) {
            const f32 a = vecAngle(y, initSight_, axis_);  // 0x10300540
            turned_ = std::fabs(a * kRadToDeg);
            step = ai.MTH_FloatCurve(curve, turned_ / angle) * dt;
        } else if (type == 1) {
            step = angle / time * kDegToRad * dt;
        }

        if (smashing && zone_ && hitEnemies_) {
            // A burst door's hits (+0x65D: set only when the zombies' blows burst it, not by the
            // player's bash) on the human puppets whose body zone is in the door's (0x10049530:
            // their first rabbids::HumanPuppet, hash 0xFF9082F9): a default body part (0x1001D380(0)),
            // then 0x10010780(the found object's modifier of rank 0, paf 0x8020, the offset from
            // the door to the puppet, the door's m_damageToPlayerOnZombiSmashing, impulse 0, the
            // door as sender, the door's position, weapon type -1, 0, 0), +0x65D cleared after each
            ai.SCR_AddFilter(0x10001, 0x13, 0, 0, 0);
            ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
            OBJ* found[8] = {};
            const i64 n = ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, 8);
            for (i64 i = 0; i < n && i < 8; i++) {
                const HumanPuppet* human = instanceOf<HumanPuppet>(found[i]);
                if (!human) continue;
                MDF* target = ai.OBJ_MdfByRankGet(found[i], 0);
                const Gear::Vec3 h = human->object->posGet(), d = object->posGet();
                const Gear::Vec3 off{h.x - d.x, h.y - d.y, h.z - d.z};

                pafMessageSend(target, 0x8020, off, damageToPlayer_, 0.0f, this, d, -1, 0, 0, DamageInfoBodyPart{},
                               nullptr);
                hitEnemies_ = false;
            }
        }

        const Gear::Vec3 turnedY = rotateCW(y, direction_ * step, axis_);  // 0x103016D0
        object->sightBankingSet(&turnedY, &axis_);                        // vt+0x30
        y = object->sightGet();
        const f32 now = vecAngle(y, initSight_, axis_);
        if (std::fabs(m_RotationAngle * kDegToRad) <= std::fabs(now)) {
            const Gear::Vec3& open = direction_ != -1.0f ? openSightPlus_ : openSightMinus_;
            object->sightBankingSet(&open, &axis_);
            machine_.post(kIsOpened);  // 0x100144C0
            sounds_.trackedStop();
            sounds_.playItem(8, true, nullptr, 0, false, kNoFlags);  // Open_Stop
        }

        progress_ = turned_ / m_RotationAngle;
        return;
    }

    if (m_OpeningType != 1) return;

    // A translation: along m_TranslateDirection, at the curve's speed by the fraction moved
    const Gear::Vec3 d = translateDirection();
    Gear::Vec3 init;
    ai.OBJ_PosInitGet(object, &init);
    if (!(0.0f < m_TranslateMove)) return;
    const Gear::Vec3 p = object->posGet();
    const f32 m = m_TranslateMove;
    const f32 dz2 = (p.z - init.z) * (p.z - init.z);
    const f32 moved = std::sqrt((p.y - init.y) * (p.y - init.y) + (p.x - init.x) * (p.x - init.x) + dz2);
    const f32 full = std::sqrt(d.y * m * d.y * m + d.x * m * d.x * m + d.z * m * d.z * m);
    const f32 r = moved / full;

    if (r <= 1.0f) {
        const f32 speed = ai.MTH_FloatCurve(m_TranslateCurveSpeed, r) * dt;
        const Gear::Vec3 q = object->posGet();
        const Gear::Vec3 to{d.x * speed + q.x, q.y + d.y * speed, q.z + d.z * speed};

        object->posSet(&to);  // vt+0x1C
        return;
    }

    machine_.post(kIsOpened);
    sounds_.trackedStop();
    sounds_.playItem(8, true, nullptr, 0, false, kNoFlags);
}

void Door::closingEnter() {
    // 0x101545C0
    flags_ |= kFlagClosing;
    previousState_ = state_;
    state_ = kClosing;
    if (motion81_) g_AIFunctionTable->MDF_ControlApplySet(motion81_, 0);
    flags_ &= ~(kFlagSmash | kFlagUsed);
    promptClosedSide();
    m_OpenCloseCallback->promptRefresh();
    flags_ &= ~kFlagIdle;
    m_OpenCloseCallback->promptShow(false);
    sounds_.trackedStop();
    sounds_.playItem(0, true, nullptr, 0, false, kNoFlags);  // Close_Start
    progress_ = 0;
}

void Door::closingExit() {
    // 0x101546A0
    flags_ = (flags_ & ~kFlagClosing) | kFlagIdle;
}

void Door::closingUpdate(f32 dt) {
    // 0x10154080
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (m_OpeningType == 0) {
        Gear::Vec3 y = object->sightGet();
        f32 step = 0;
        if (m_RotationType == 0) {
            const f32 a = vecAngle(y, initSight_, axis_);
            turned_ = std::fabs(a * kRadToDeg);
            step = ai.MTH_FloatCurve(m_CurveSpeed_RotationClose, turned_ / m_RotationAngle) * dt;
        } else if (m_RotationType == 1) {
            step = m_RotationAngle / m_RotationTime * kDegToRad * dt;
        }

        // Back toward the initial sight: the sign of the angle from it
        f32 sign = -1.0f;
        if (0.0f < vecAngle(initSight_, y, axis_)) sign = 1.0f;
        if (fastClose_) step = step * 4.0f;
        const Gear::Vec3 turnedY = rotateCW(y, sign * step, axis_);
        object->sightBankingSet(&turnedY, &axis_);
        y = object->sightGet();
        const f32 now = vecAngle(y, initSight_, axis_);
        if ((sign == -1.0f && now <= 0.0f) || (sign == 1.0f && 0.0f <= now)) {
            fastClose_ = false;
            object->sightBankingSet(&initSight_, &axis_);
            machine_.dispatch(kIsClosed);  // 0x100144F0
            sounds_.trackedStop();
            sounds_.playItem(1, true, nullptr, 0, false, kNoFlags);  // Close_Stop
        }

        progress_ = (m_RotationAngle - turned_) / m_RotationAngle;
        return;
    }

    if (m_OpeningType != 1) return;

    // A translation back, the fast close ×4 too
    const Gear::Vec3 d = translateDirection();
    Gear::Vec3 init;
    ai.OBJ_PosInitGet(object, &init);
    const f32 m = m_TranslateMove;
    if (!(0.0f < m)) return;
    const Gear::Vec3 end{init.x + d.x * m, init.y + d.y * m, init.z + d.z * m};
    const Gear::Vec3 p = object->posGet();
    const f32 ex = p.x - end.x;
    const f32 dz2 = (p.z - end.z) * (p.z - end.z);
    const f32 moved = std::sqrt((p.y - end.y) * (p.y - end.y) + ex * ex + dz2);
    const Gear::Vec3 back{d.x * m * -1.0f, d.y * m * -1.0f, d.z * m * -1.0f};
    const f32 full = std::sqrt(back.y * back.y + back.x * back.x + back.z * back.z);
    const f32 r = moved / full;

    if (r <= 1.0f) {
        f32 speed = ai.MTH_FloatCurve(m_TranslateCurveSpeed, r) * dt;
        if (fastClose_) speed = speed * 4.0f;
        const Gear::Vec3 q = object->posGet();
        const Gear::Vec3 to{d.x * speed * -1.0f + q.x, q.y + d.y * speed * -1.0f, q.z + d.z * speed * -1.0f};
        object->posSet(&to);

        return;
    }

    fastClose_ = false;
    machine_.dispatch(kIsClosed);
    sounds_.trackedStop();
    sounds_.playItem(1, true, nullptr, 0, false, kNoFlags);
}

void Door::openedEnter() {
    // 0x10154930
    previousState_ = state_;
    flags_ = (flags_ & ~kFlagClosed) | kFlagOpen;
    state_ = kOpened;
    damage_ = damagePrev_ = 0;
    navDelay_ = 0;
    if (motion81_) g_AIFunctionTable->MDF_ControlApplySet(motion81_, 1);
    promptOpenSide();
    m_OpenCloseCallback->promptRefresh();
    unstick();
    if (saveOnState_ && m_InitialState == 0) {
        m_InitialState = (direction_ < 0.0f ? 1 : 0) + 1;
        saveRecord();
    }
}

void Door::openedExit() {
    // 0x10154A50
    flags_ = (flags_ & ~kFlagClosed) | kFlagOpen;
    damage_ = damagePrev_ = 0;
    navDelay_ = 0;
}

void Door::destroyedEnter() {
    // 0x101546C0: broken (0x204), item 4 (Explo), not rendered, its AI and its COB off, out of the
    // doors list
    flags_ = (flags_ & ~kFlagClosed) | kFlagBroken | kFlagOpen;
    damage_ = damagePrev_ = 0;
    navDelay_ = 0;
    sounds_.playItem(4, true, nullptr, 0, false, kNoFlags);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_ControlRenderSet(object, 0);
    ai.MDF_ControlApplySet(modifier, 0);
    if (MDF* cob = ai.OBJ_MDFGet(object, 0x14, 0)) ai.MDF_ControlApplySet(cob, 0);
    if (PlayerManager* pm = PlayerManager::instance()) pm->doorRemove(this);
    flags_ &= ~kFlagListed;
}

bool Door::waitDone() const {
    // 0x101547C0: a streaming door whose objects are neither loading (0x10153740) nor ready (0x10153700)
    return streaming_ && !streamingLoading() && !streamingLoaded();
}

bool Door::streamingClose() const {
    // 0x10154910: a streaming door whose objects have neither their state loaded nor loading
    // (0x10153780): another state has taken over, and it closes
    return streaming_ && streamingIdle();
}

}  // namespace rabbids
