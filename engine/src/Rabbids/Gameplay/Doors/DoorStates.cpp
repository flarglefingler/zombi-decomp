#include <cmath>

#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/MsvcRuntime.h"

// DoorStates: the bodies of rabbids::Door (hash 0xFB973B9B, Door.h) that its state machine and the scripts run, in
// three parts: the states' enters, exits and updates as the definition 0x10152FA0 hooks them (Closed, WaitLoading,
// Moving, Opening, Closing, Opened, Destroyed); the door under the zombies' hits (the bash, the shake, the dust);
// and the locks as the level scripts drive them (Exec_UnlockAll, Exec_Lock, Exec_RealLock and the tests).
// Was: door_states.cpp (the states), door_zombies.cpp (the zombies' hits, shake and dust), door_locks.cpp (the locks).
// Docs: docs/gpe/doors.md 5, 6 (the states), 11.5 (the zombies' hits), 11.1 stage 5 (the locks).
// The shake carries an fp-contract pragma that holds to the end of the file: the locks that follow it are unflagged
// in the original and compile equal.

namespace Rabbids {

// rabbids::Door's states (docs/gpe/doors.md 5, 6): their enters, exits and updates, as the
// definition 0x10152FA0 hooks them (door.cpp, machineBuild).
namespace {
constexpr f32 kDegToRad = 0.017453292f;     // 0x1031EE38
constexpr f32 kRadToDeg = 57.295776f;       // 0x10321958
constexpr i64 kNoFlags = i64(0xFFFFFFFFu);  // the helper's play flags (0x1003A180's −1, 0)

// m_DoorType, m_OpeningType and m_RotationType (Door.h).
constexpr i32 kDoorTypeWood = 0;
constexpr i32 kDoorTypeMetal = 1;
constexpr i32 kOpeningRotation = 0;
constexpr i32 kOpeningTranslation = 1;
constexpr i32 kRotationByCurve = 0;  // the speed is the curve at the fraction turned
constexpr i32 kRotationByTime = 1;   // the speed is the angle over the time

// The door's sound items (sounds_.playItem), named by the kit's cue.
constexpr i32 kItemCloseStart = 0;
constexpr i32 kItemCloseStop = 1;
constexpr i32 kItemOpenStart = 2;
constexpr i32 kItemExplo = 4;
constexpr i32 kItemShake = 5;
constexpr i32 kItemBoom = 6;
constexpr i32 kItemCrac = 7;
constexpr i32 kItemOpenStop = 8;

// DoorBlocker::type() of the locks the door switches as a group (0x1016E020, 0x1016DF50).
constexpr i32 kLockTypePadlock = 3;
constexpr i32 kLockTypeBarricade = 4;

// The query the bash and the burst run on the door's zone: the modifiers of class 0x13 (the zones) with ID 0xD (the
// body zones), through SCR_AddFilter (QueryFilters.h: 0x10001 a modifier of class a, 0x90001 a modifier of ID a).
constexpr i64 kFilterModifierClass = 0x10001;
constexpr i64 kFilterModifierId = 0x90001;
constexpr i64 kModifierClassZone = 0x13;
constexpr i64 kBodyZoneId = 0xD;
constexpr i64 kModifierClassCob = 0x14;  // the object's COB (destroyedEnter)
constexpr i64 kMaxOverlapObjects = 8;    // the objects one overlap query takes

// 0x10010780's paf of the door's blows (docs/gpe/doors.md 11.5): the type word, the shove's impulse, its weapon type
// and the height above the puppet's feet the shove lands at.
constexpr u32 kPafTypeDoorBlow = 0x8020;
constexpr f32 kShoveImpulse = 40.0f;
constexpr i32 kWeaponTypeShove = 6;
constexpr f32 kShoveHeight = 1.2f;

constexpr f32 kAnyViewAngle = 360.0f;           // the prompt's allowed angle while the door is shown from any side
constexpr f32 kFastCloseFactor = 4.0f;          // the fast close turns or slides four times faster
constexpr f32 kDamageRelaxRate = 2.0f;  // how fast the damage falls back toward the first part (closedUpdate)
constexpr f32 kZombiesGiveUpDamage = 7.0f;  // the blows on a door that won't break, past which the zombies give up
constexpr f32 kZombieHitChancePercent = 20.0f;  // Exec_Break's chance (in percent) that a frame's hit lands

// The dust of each part of the damage (dustTemplate's part: VFX_Dust_*Door1_Step1..3).
constexpr int kDustStep1 = 0;
constexpr int kDustStep2 = 1;
constexpr int kDustStep3 = 2;

// Door::flags_ bit 0x800: set by a hit that starts a shake, taken when the dust is spawned at the first move
// (not in Door::Flag: it lives and dies inside the shake).
constexpr u32 kFlagDustPending = 0x800;

// The sound system's bone for the door's propagation probe (0x10156582, slib::ai vt+0x150).
constexpr u32 kDoorEmitterBone = 0xFF;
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
    const f32 locksStrength = damageNeeded();  // 0x10152ED0
    if (locksStrength < 0.0f) {
        const f32 relaxedDamage = breaking1_ - dt * kDamageRelaxRate;
        if (relaxedDamage - damage_ < 0.0f) damage_ = relaxedDamage;
    } else {
        damageExtra_ = locksStrength;
    }

    // The streaming and special gates ([I] they refuse)
    const bool gated = streaming_ || special_;
    if (!gated && breaking1_ + damageExtra_ + breaking2_ < damage_ && m_DoorType != kDoorTypeMetal) {
        // Broken by the zombies' hits (DoorStates.cpp): burst open away from the hitter (the
        // smash motion, Explo, the third part's dust and its copy, 0x10155E20) or destroyed
        if (!smashDestroy_) {
            open(nullptr, true, false, 0);
            flags_ = (flags_ & ~kFlagUsed) | kFlagSmash;
            hitEnemies_ = true;
            sounds_.playItem(kItemExplo, true, nullptr, 0, false, kNoFlags);
            dust_ = dustTemplate(kDustStep3);  // DAT_103734D8 / E4 (0x1001DD40)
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

    if (GameFlow* gameFlow = GameFlow::instance()) gameFlow->loadingTextSet(false);
}

void Door::waitLoadingUpdate() {
    // 0x10155500: the game flow's loading text on (0x101A1490(1)), whatever the distance; a special
    // door's flags with player 0 within √10 m (0x101A1470, 0x101A1500: [I] not mirrored)
    if (special_) return;

    if (GameFlow* gameFlow = GameFlow::instance()) gameFlow->loadingTextSet(true);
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
        if (m_OpenCloseCallback->allowedAngle() == kAnyViewAngle) {
            m_OpenCloseCallback->allowedAngleSet(savedAllowedAngle_);
        }
    }

    m_OpenCloseCallback->promptRefresh();  // 0x1015E020
    flags_ &= ~kFlagIdle;
    m_OpenCloseCallback->promptShow(false);  // vt+0x58(0)
    if (flags_ & kFlagStartSound) {
        sounds_.trackedStop();  // 0x1003A4B0
        sounds_.playItem(kItemOpenStart, true, nullptr, 0, false, kNoFlags);  // Open_Start
        flags_ &= ~kFlagStartSound;
    }

    if (!lockActiveOfType(kLockTypeBarricade)) locksOff();  // 0x10155F40
    if (ScannerPickable* scanner = instanceOf<ScannerPickable>(object)) scanner->retiredSet(true);  // 0x1001B0F0: +0xC3

    // With the AI manager's game manager, the door's marker out (0x102893A0(object, none))
    if (GameManager* gameManager = GameManager::instance()) gameManager->markerRemove(object, nullptr);

    if (m_OpeningType == kOpeningRotation && zone_) {
        // The objects whose body zone (class 0x13, ID 13) overlaps the door's zone; those that are
        // enemies (0x101512F0: their first rabbids::BaseEnemy_Puppet, hash 0xCC47DB34) on the side
        // the leaf swings into ((enemy - door) . -direction * sight > 0) are hit: a default body part
        // (0x1001D380(0)), then 0x10010780(the found object's modifier of rank 0, paf 0x8020, the
        // offset from the door to the enemy's puppet, damage 0, impulse 40, the door as sender, the
        // puppet's position 1.2 m up, weapon type 6, 0, 0): the zombie's pushed reaction (0x80025,
        // BunnyActor's 0x10096850), as the player's shove
        const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
        aiTable.SCR_AddFilter(kFilterModifierClass, kModifierClassZone, 0, 0, 0);
        aiTable.SCR_AddFilter(kFilterModifierId, kBodyZoneId, 0, 0, 0);
        OBJ* found[kMaxOverlapObjects] = {};
        const i64 foundCount = aiTable.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, kMaxOverlapObjects);

        for (i64 i = 0; i < foundCount && i < kMaxOverlapObjects; i++) {
            const BaseEnemy_Puppet* enemy = instanceOf<BaseEnemy_Puppet>(found[i]);
            if (!enemy) continue;

            const Gear::Vec3 doorSight = object->sightGet();  // vt+0x2C
            const f32 swingSign = -direction_;
            const Gear::Vec3 swing{doorSight.x * swingSign, doorSight.y * swingSign, doorSight.z * swingSign};
            const Gear::Vec3 enemyPosition = enemy->object->posGet();
            const Gear::Vec3 doorPosition = object->posGet();
            const Gear::Vec3 offset{enemyPosition.x - doorPosition.x, enemyPosition.y - doorPosition.y,
                                    enemyPosition.z - doorPosition.z};

            if (!(0.0f < offset.x * swing.x + offset.y * swing.y + offset.z * swing.z)) continue;

            MDF* target = aiTable.OBJ_MdfByRankGet(found[i], 0);
            const Gear::Vec3 at{enemyPosition.x, enemyPosition.y, enemyPosition.z + kShoveHeight};
            pafMessageSend(target, kPafTypeDoorBlow, offset, 0.0f, kShoveImpulse, this, at, kWeaponTypeShove, 0, 0,
                           DamageInfoBodyPart{}, nullptr);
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
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    if (m_OpeningType == kOpeningRotation) {
        Gear::Vec3 doorSight = object->sightGet();  // vt+0x2C
        const f32 angle = m_RotationAngle;
        f32 step = 0;  // the turn this frame (rad), before the direction

        // The speed: the curve at the fraction turned (type 0) or the angle over the time (type 1);
        // the smash motion's own (0x80) with its fields
        const bool smashing = (flags_ & kFlagSmash) != 0;
        const i32 rotationType = smashing ? smashRotationType_ : m_RotationType;
        MathCurve* speedCurve = smashing ? m_SmashCurveSpeed : m_CurveSpeed;
        const f32 rotationTime = smashing ? smashRotationTime_ : m_RotationTime;

        if (rotationType == kRotationByCurve) {
            const f32 angleFromStart = vecAngle(doorSight, initSight_, axis_);  // 0x10300540
            turned_ = std::fabs(angleFromStart * kRadToDeg);
            step = aiTable.MTH_FloatCurve(speedCurve, turned_ / angle) * dt;
        } else if (rotationType == kRotationByTime) {
            step = angle / rotationTime * kDegToRad * dt;
        }

        if (smashing && zone_ && hitEnemies_) {
            // A burst door's hits (+0x65D: set only when the zombies' blows burst it, not by the
            // player's bash) on the human puppets whose body zone is in the door's (0x10049530:
            // their first rabbids::HumanPuppet, hash 0xFF9082F9): a default body part (0x1001D380(0)),
            // then 0x10010780(the found object's modifier of rank 0, paf 0x8020, the offset from
            // the door to the puppet, the door's m_damageToPlayerOnZombiSmashing, impulse 0, the
            // door as sender, the door's position, weapon type -1, 0, 0), +0x65D cleared after each
            aiTable.SCR_AddFilter(kFilterModifierClass, kModifierClassZone, 0, 0, 0);
            aiTable.SCR_AddFilter(kFilterModifierId, kBodyZoneId, 0, 0, 0);
            OBJ* found[kMaxOverlapObjects] = {};
            const i64 foundCount = aiTable.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, kMaxOverlapObjects);

            for (i64 i = 0; i < foundCount && i < kMaxOverlapObjects; i++) {
                const HumanPuppet* human = instanceOf<HumanPuppet>(found[i]);
                if (!human) continue;

                MDF* target = aiTable.OBJ_MdfByRankGet(found[i], 0);
                const Gear::Vec3 humanPosition = human->object->posGet();
                const Gear::Vec3 doorPosition = object->posGet();
                const Gear::Vec3 offset{humanPosition.x - doorPosition.x, humanPosition.y - doorPosition.y,
                                        humanPosition.z - doorPosition.z};

                pafMessageSend(target, kPafTypeDoorBlow, offset, damageToPlayer_, 0.0f, this, doorPosition, -1, 0, 0,
                               DamageInfoBodyPart{}, nullptr);
                hitEnemies_ = false;
            }
        }

        const Gear::Vec3 turnedSight = rotateCW(doorSight, direction_ * step, axis_);  // 0x103016D0
        object->sightBankingSet(&turnedSight, &axis_);  // vt+0x30
        doorSight = object->sightGet();

        const f32 angleNow = vecAngle(doorSight, initSight_, axis_);
        if (std::fabs(m_RotationAngle * kDegToRad) <= std::fabs(angleNow)) {
            const Gear::Vec3& openSight = direction_ != -1.0f ? openSightPlus_ : openSightMinus_;
            object->sightBankingSet(&openSight, &axis_);
            machine_.post(kIsOpened);  // 0x100144C0
            sounds_.trackedStop();
            sounds_.playItem(kItemOpenStop, true, nullptr, 0, false, kNoFlags);  // Open_Stop
        }

        progress_ = turned_ / m_RotationAngle;
        return;
    }

    if (m_OpeningType != kOpeningTranslation) return;

    // A translation: along m_TranslateDirection, at the curve's speed by the fraction moved
    const Gear::Vec3 slideDirection = translateDirection();
    Gear::Vec3 startPosition;
    aiTable.OBJ_PosInitGet(object, &startPosition);
    if (!(0.0f < m_TranslateMove)) return;

    const Gear::Vec3 position = object->posGet();
    const f32 moveDistance = m_TranslateMove;
    const f32 dzSquared = (position.z - startPosition.z) * (position.z - startPosition.z);
    const f32 moved = std::sqrt((position.y - startPosition.y) * (position.y - startPosition.y) +
                                (position.x - startPosition.x) * (position.x - startPosition.x) + dzSquared);
    const f32 full = std::sqrt(slideDirection.y * moveDistance * slideDirection.y * moveDistance +
                               slideDirection.x * moveDistance * slideDirection.x * moveDistance +
                               slideDirection.z * moveDistance * slideDirection.z * moveDistance);
    const f32 fraction = moved / full;

    if (fraction <= 1.0f) {
        const f32 speed = aiTable.MTH_FloatCurve(m_TranslateCurveSpeed, fraction) * dt;
        const Gear::Vec3 current = object->posGet();
        const Gear::Vec3 to{slideDirection.x * speed + current.x, current.y + slideDirection.y * speed,
                            current.z + slideDirection.z * speed};

        object->posSet(&to);  // vt+0x1C
        return;
    }

    machine_.post(kIsOpened);
    sounds_.trackedStop();
    sounds_.playItem(kItemOpenStop, true, nullptr, 0, false, kNoFlags);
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
    sounds_.playItem(kItemCloseStart, true, nullptr, 0, false, kNoFlags);  // Close_Start
    progress_ = 0;
}

void Door::closingExit() {
    // 0x101546A0
    flags_ = (flags_ & ~kFlagClosing) | kFlagIdle;
}

void Door::closingUpdate(f32 dt) {
    // 0x10154080
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    if (m_OpeningType == kOpeningRotation) {
        Gear::Vec3 doorSight = object->sightGet();
        f32 step = 0;
        if (m_RotationType == kRotationByCurve) {
            const f32 angleFromStart = vecAngle(doorSight, initSight_, axis_);
            turned_ = std::fabs(angleFromStart * kRadToDeg);
            step = aiTable.MTH_FloatCurve(m_CurveSpeed_RotationClose, turned_ / m_RotationAngle) * dt;
        } else if (m_RotationType == kRotationByTime) {
            step = m_RotationAngle / m_RotationTime * kDegToRad * dt;
        }

        // Back toward the initial sight: the sign of the angle from it
        f32 sign = -1.0f;
        if (0.0f < vecAngle(initSight_, doorSight, axis_)) sign = 1.0f;
        if (fastClose_) step = step * kFastCloseFactor;

        const Gear::Vec3 turnedSight = rotateCW(doorSight, sign * step, axis_);
        object->sightBankingSet(&turnedSight, &axis_);
        doorSight = object->sightGet();

        const f32 angleNow = vecAngle(doorSight, initSight_, axis_);
        if ((sign == -1.0f && angleNow <= 0.0f) || (sign == 1.0f && 0.0f <= angleNow)) {
            fastClose_ = false;
            object->sightBankingSet(&initSight_, &axis_);
            machine_.dispatch(kIsClosed);  // 0x100144F0
            sounds_.trackedStop();
            sounds_.playItem(kItemCloseStop, true, nullptr, 0, false, kNoFlags);  // Close_Stop
        }

        progress_ = (m_RotationAngle - turned_) / m_RotationAngle;
        return;
    }

    if (m_OpeningType != kOpeningTranslation) return;

    // A translation back, the fast close ×4 too
    const Gear::Vec3 slideDirection = translateDirection();
    Gear::Vec3 startPosition;
    aiTable.OBJ_PosInitGet(object, &startPosition);
    const f32 moveDistance = m_TranslateMove;
    if (!(0.0f < moveDistance)) return;

    const Gear::Vec3 endPosition{startPosition.x + slideDirection.x * moveDistance,
                                 startPosition.y + slideDirection.y * moveDistance,
                                 startPosition.z + slideDirection.z * moveDistance};
    const Gear::Vec3 position = object->posGet();
    const f32 deltaX = position.x - endPosition.x;
    const f32 dzSquared = (position.z - endPosition.z) * (position.z - endPosition.z);
    const f32 moved =
        std::sqrt((position.y - endPosition.y) * (position.y - endPosition.y) + deltaX * deltaX + dzSquared);
    const Gear::Vec3 back{slideDirection.x * moveDistance * -1.0f, slideDirection.y * moveDistance * -1.0f,
                          slideDirection.z * moveDistance * -1.0f};
    const f32 full = std::sqrt(back.y * back.y + back.x * back.x + back.z * back.z);
    const f32 fraction = moved / full;

    if (fraction <= 1.0f) {
        f32 speed = aiTable.MTH_FloatCurve(m_TranslateCurveSpeed, fraction) * dt;
        if (fastClose_) speed = speed * kFastCloseFactor;

        const Gear::Vec3 current = object->posGet();
        const Gear::Vec3 to{slideDirection.x * speed * -1.0f + current.x, current.y + slideDirection.y * speed * -1.0f,
                            current.z + slideDirection.z * speed * -1.0f};

        object->posSet(&to);

        return;
    }

    fastClose_ = false;
    machine_.dispatch(kIsClosed);
    sounds_.trackedStop();
    sounds_.playItem(kItemCloseStop, true, nullptr, 0, false, kNoFlags);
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
        m_InitialState = (direction_ < 0.0f ? 1 : 0) + 1;  // the saved state by the sign of direction_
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
    sounds_.playItem(kItemExplo, true, nullptr, 0, false, kNoFlags);

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    aiTable.OBJ_ControlRenderSet(object, 0);
    aiTable.MDF_ControlApplySet(modifier, 0);
    if (MDF* cob = aiTable.OBJ_MDFGet(object, kModifierClassCob, 0)) aiTable.MDF_ControlApplySet(cob, 0);
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->doorRemove(this);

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

// rabbids::Door under the zombies' hits (docs/gpe/doors.md 11.5): the hits a bashing zombie
// lands (the path follower's door bash, Rabbids/Behaviours/Zombies/ZombiePathMoveLinks.cpp), the shake they
// give the closed door, and the dust of each part of the damage.
namespace {

// DAT_103734D0..E4: the wood door's three dust templates, then the metal door's
// (the sound items of the door are named at the top of the file).
constexpr int kDustTemplateCount = 6;
constexpr int kDustTemplatesPerType = 3;

// The templates' keys, in that order: VFX_Dust_WoodDoor1_Step1..3, then VFX_Dust_MetalDoor1_Step1..3.
constexpr u32 kDustKeys[kDustTemplateCount] = {0x4BD03ADA, 0x4BD03AF5, 0x4BD03AF7, 0x4BD03B3D, 0x4BD03B41, 0x4BD03B45};
OBJ* g_dust[kDustTemplateCount] = {};

}  // namespace

void Door::dustTemplatesLoad() {
    // 0x10157260: each template, while it's still null, from its key (DAT_1035C2E4 vt+0x18)
    for (int i = 0; i < kDustTemplateCount; i++) {
        if (!g_dust[i]) g_dust[i] = g_ai_EngineInterface->objectGet(kDustKeys[i]);
    }
}

OBJ* Door::dustTemplate(int part) const {
    return g_dust[(m_DoorType == kDoorTypeWood ? 0 : kDustTemplatesPerType) + part];
}

void Door::zombieHit(f32 amount, bool hit) {
    // 0x101524B0
    const f32 locksStrength = damageNeeded();  // 0x10152ED0
    if (m_DoorType != kDoorTypeWood || locksStrength < 0.0f) {
        // A metal or fake door, or a locked one: the hits only add up toward the zombies giving up
        damageBlocked_ = amount + damageBlocked_;
        if (kZombiesGiveUpDamage < damageBlocked_) damageTimerOn_ = true;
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
    for (DoorBlocker& blocker : m_Locks) blocker.damage(damage_);
}

void Door::scriptBreak(bool hasTime, f32 timeToBreak) {
    // 0x101537C0 (Exec_Break): the hitter a metre in front of the door (its object's position plus its
    // sight, vt+0x18 and vt+0x2C), the frame's shake and hit scaled by the damage the door takes over
    // the time given (none or not positive: the frame's, and no damage)
    const f32 needed = damageExtra_ + breaking1_ + breaking2_;
    const f32 breakTime = hasTime ? timeToBreak : needed;
    const Gear::Vec3 position = object->posGet();
    const Gear::Vec3 doorSight = object->sightGet();

    storedOpener_ = Gear::Vec3{doorSight.x + position.x, doorSight.y + position.y, doorSight.z + position.z};  // +0x64C

    const f32 scale = breakTime <= 0.0f ? 1.0f : needed / breakTime;
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    shake(aiTable.TIME_GetDT() * scale);  // 0x101563C0

    const f32 amount = 0.0f < breakTime ? aiTable.TIME_GetDT() * scale : 0.0f;
    zombieHit(amount, g_zd_RandomTable.next() * 100.0f < kZombieHitChancePercent);  // 0x101524B0
}

void Door::shake(f32 dt) {
    // 0x101563C0
#pragma clang fp contract(off)
    const f32 currentDamage = damage_;
    if (breaking1_ < currentDamage) {
        const f32 firstPartEnd = damageExtra_ + breaking1_;
        if (firstPartEnd < currentDamage) {
            if (!(breaking2_ + firstPartEnd < currentDamage)) {
                shakeCurve_ = m_Shake_Heavy;  // +0x264
                dust_ = dustTemplate(kDustStep2);  // DAT_103734D4 / E0
            }
        } else {
            shakeCurve_ = m_Shake_Slight;  // +0x254
            dust_ = dustTemplate(kDustStep1);  // DAT_103734D0 / DC
        }
    } else {
        shakeCurve_ = m_Shake_Slight;
        dust_ = dustTemplate(kDustStep1);
    }

    // A hit starts a shake, with the Shake sound (tracked) and the dust at its first move (0x800)
    if (hitLatch_ && !shaking_) {
        flags_ |= kFlagDustPending;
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
            g_slib_ai->emitterRegister(object, kDoorEmitterBone);
        }

        shakeTimer_ = shakeTimer_ + dt;
        offset = shakeCurve_ ? g_AIFunctionTable->MTH_FloatCurve(shakeCurve_, shakeTimer_) : 0.0f;  // 0x10011490

        const f32 curveEnd = shakeCurve_ ? g_AIFunctionTable->MTH_FloatCurveMaxXGet(shakeCurve_) : 0.0f;
        if (curveEnd <= shakeTimer_) {
            shaking_ = false;
            hitLatch_ = false;
        }
    }

    const Gear::Vec3 zero{};
    if (1e-07f < std::fabs(offset) &&
        (storedOpener_.x != zero.x || storedOpener_.y != zero.y || storedOpener_.z != zero.z)) {
        // Along its sight, away from the hitter, from its initial position
        const Gear::Vec3 doorSight = object->sightGet();
        const Gear::Vec3 position = object->posGet();
        if ((position.y - storedOpener_.y) * doorSight.y + (position.x - storedOpener_.x) * doorSight.x +
                (position.z - storedOpener_.z) * doorSight.z <
            0.0f)
            side = -1.0f;

        const Gear::Vec3 sightAgain = object->sightGet();
        const Gear::Vec3 to{sightAgain.x * offset * side + initPosition_.x,
                            initPosition_.y + sightAgain.y * offset * side,
                            initPosition_.z + sightAgain.z * offset * side};

        object->posSet(&to);  // vt+0x1C
        if (flags_ & kFlagDustPending) {
            dustSpawn(dust_);
            flags_ &= ~kFlagDustPending;
        }
    }
}

void Door::dustSpawn(OBJ* dust) {
    // 0x10155E20: at the door's position, its sight the initial X reversed and its banking the
    // rotation axis
    if (!dust) return;

    OBJ* copy = g_AIFunctionTable->OBJ_Duplicate(dust);
    if (!copy) return;

    const Gear::Vec3 at = object->posGet();
    copy->posSet(&at);  // vt+0x1C

    const Gear::Vec3 sight{-initX_.x, -initX_.y, -initX_.z};
    copy->sightBankingSet(&sight, &axis_);  // vt+0x30
    g_AIFunctionTable->OBJ_ControlApplySet(copy, 1);
    g_AIFunctionTable->OBJ_ControlRenderSet(copy, 1);
}

// rabbids::Door's locks as the level scripts drive them (docs/gpe/doors.md 11.1, stage 5): the
// unlock, the locks a sequence switches back on, the tests of a failed unlock and of a try, and what a
// lock's switch asks of its door's other locks.
void Door::scannerClear() {
    // 0x1001B0F0 (the object's rabbids::ScannerPickable), 0x101E0620
    if (ScannerPickable* scanner = instanceOf<ScannerPickable>(object)) scanner->typeRefresh();
}

void Door::scriptUnlockAll() {
    // 0x10153CA0
    locksOff();  // 0x10155F40
    scannerClear();
}

void Door::scriptLock(i32 mode) {
    // 0x101539F0: each lock of the mode that the door has (m_Locks' count, D+0x53C) enabled, and
    // switched on when it's off; whatever the mode, the scanner cleared
    auto lock = [this](size_t index) {
        if (m_Locks.size() <= index) return;

        DoorBlocker& blocker = m_Locks[index];
        blocker.enableSet(1);  // +0x30
        if (!blocker.on()) blocker.useEnd(true);  // 0x1016E110(1)
    };

    switch (mode) {
        case 0:
            lock(2);
            lock(3);
            break;
        case 1:
            lock(4);
            lock(5);
            break;
        case 2:
            lock(0);
            break;
        default:
            break;
    }

    scannerClear();
}

bool Door::scriptRealLock(u32 id) {
    // 0x10153C20
    if (m_Locks.size() <= id) return false;

    DoorBlocker& blocker = m_Locks[id];
    blocker.enableSet(1);
    if (!blocker.on()) blocker.useEnd(true);
    scannerClear();

    return true;
}

bool Door::unlockFailed() const {
    // 0x10156C50: the counter is a byte (the loop stops at 256 locks)
    for (const DoorBlocker& blocker : m_Locks) {
        if (blocker.active() && -1.0f < blocker.callback().timedTextLeft()) return true;  // 0x1016CFE0, cb vt+0xE0
    }

    return false;
}

bool Door::triedToOpen() const {
    // 0x10155EF0
    if (triedToOpen_ != 0) return true;

    for (const DoorBlocker& blocker : m_Locks) {
        if (blocker.tries() != 0) return true;
    }

    return false;
}

void Door::padlocksSet(bool on) {
    // 0x1016E020
    for (DoorBlocker& blocker : m_Locks) {
        if (blocker.type() == kLockTypePadlock) blocker.onSet(on);
    }
}

void Door::barricadesSet(bool on) {
    // 0x1016DF50
    for (DoorBlocker& blocker : m_Locks) {
        if (blocker.type() != kLockTypeBarricade) continue;

        if (on)
            blocker.barricadeShow();  // 0x1016CE60
        else
            blocker.visualOff();  // (0x1016D5A0's body, inline)

        blocker.onSet(on);
    }
}

}  // namespace Rabbids
