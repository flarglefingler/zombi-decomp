#include "Rabbids/Gameplay/Doors/Door.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Traversal/Crossable_Gen.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/Loading/dyn_loading.h"
#include "Rabbids/Flow/Loading/synchro_loading.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Triggers/methods.h"

// Door (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   door.cpp                           (no class of its own)
//   door_methods.cpp                 (no class of its own)

namespace Rabbids {

void Door::saveRecord() {
    // 0x101BFB20 -> 0x10156B20: state, one release bit per blocker, digicode number.
    if (!object) return;
    if (Universe* u = Universe::instance()) {
        SaveManager::DoorRecord r;
        r.state = m_InitialState;
        for (size_t i = 0; i < m_Locks.size() && i < 32; i++) {
            if (m_Locks[i].saveUnlocked()) r.unlockedBlockers |= 1u << i;
            if (m_Locks[i].type() == 9) r.digicodeUnlockNumber = m_Locks[i].digicodeUnlockNumber();
        }

        u->saves().doorWrite(object->saveKeyGet(), r);
    }
}

namespace {

constexpr f32 kDegToRad = 0.017453292f;  // 0x1031EE38
constexpr f32 kRadToDeg = 57.295776f;    // 0x10321958

// The players list (DAT_103952F4, the PlayerManager): player 0 when its slot is active (0x102DBCF0,
// +0x10C4 / +0x10C8)
Player* player0() {
    PlayerManager* pm = PlayerManager::instance();
    return pm ? pm->slot(0) : nullptr;
}

// 0x1019A150: a player's actor's position (its object's vt+0x18). [I] The DLL dereferences the
// player without a test; without one, zero (the null vector DAT_1039A3B0 it returns for an actor-less
// player).
Gear::Vec3 playerPosition(const Player* p) {
    return p && p->actor && p->actor->object ? p->actor->object->posGet() : Gear::Vec3{};
}

// 0x10151390 / 0x101514D0 / 0x1001B0F0: the first AI instance on the object of a class (OBJ_MDFGet
// 0x45, ai::EngineInterface vt+0x2C, the class registrator's test vt+0x2C, which dereferences every
// instance: each AI modifier on a door has one, docs/gpe/doors.md 12)
template <class T>
T* aiOf(OBJ* o) {
    return instanceOf<T>(o);
}

// 0x103013A0: v projected on n's direction: n̂ = n / |n| (zero for a null n), n̂ · (v · n̂)
Gear::Vec3 projectOn(Gear::Vec3 v, Gear::Vec3 n) {
    const f32 len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    Gear::Vec3 u{};
    if (len != 0.0f) {
        const f32 inv = 1.0f / len;
        u = {n.x * inv, n.y * inv, n.z * inv};
    }

    const f32 d = v.y * u.y + v.x * u.x + v.z * u.z;
    return {u.x * d, u.y * d, u.z * d};
}

// The side tests of a lock against its visual (0x101529D0, 0x10155760), for a viewer at `viewer`:
// with the visual away from the door, the dot of the door-to-visual and door-to-viewer vectors
// projected on the door's sight; with the visual at the door (within 1e-7), the viewer-to-visual
// direction against the visual's own sight. Returns that value and which case it was.
f32 sideDot(const Gear::Vec3& door, const Gear::Vec3& doorSight, OBJ* blocker, const Gear::Vec3& viewer, bool& atDoor) {
    const Gear::Vec3 bp = blocker->posGet();
    const Gear::Vec3 toBlocker{bp.x - door.x, bp.y - door.y, bp.z - door.z};
    atDoor = !(1e-07f < std::fabs(toBlocker.x) || 1e-07f < std::fabs(toBlocker.y) || 1e-07f < std::fabs(toBlocker.z));
    if (!atDoor) {
        const Gear::Vec3 toViewer{viewer.x - door.x, viewer.y - door.y, viewer.z - door.z};
        const Gear::Vec3 a = projectOn(toBlocker, doorSight), b = projectOn(toViewer, doorSight);
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    const Gear::Vec3 to{bp.x - viewer.x, bp.y - viewer.y, bp.z - viewer.z};
    const f32 inv = 1.0f / std::sqrt(to.y * to.y + to.x * to.x + to.z * to.z);
    const Gear::Vec3 s = blocker->sightGet();
    const f32 xy = s.y * (to.y * inv) + (to.x * inv) * s.x;

    return xy + s.z * (to.z * inv);
}

}  // namespace

Door::Door(const reflx::View& values) : Entity(values, kClassName) {
    // 0x10151840, the fields as 0x10158460 registers them over rabbids_Door.rflxi's defaults
    Tuning t(values, kClassName);
    m_DoorType = t.i("m_DoorType");
    m_displayVisual = t.b("m_displayVisual");
    m_OpeningType = t.i("m_OpeningType");
    m_RotationDirection = t.i("m_RotationDirection");
    m_InitialState = t.i("m_InitialState");
    m_AutoOpening = t.b("m_AutoOpening");
    m_NeededTriggers = values.arraySize("m_NeededTriggers");
    m_LogicalConnector = t.i("m_LogicalConnector");
    for (size_t i = 0; i < 2; i++) m_DynLoadingObject[i] = values.keyElement("m_DynLoadingObject", i).value_or(0);
    forceInteractionParams_ = t.b("m_ForceInteractionParams");
    for (int i = 0; i < 10; i++) m_SpecialDoor1[size_t(i)] = t.b(("m_SpecialDoor" + std::to_string(i + 1)).c_str());
    m_RotationType = t.i("m_RotationType");
    m_RotationTime = t.f("m_RotationTime");
    m_CurveSpeed = curveGet(t.key("m_CurveSpeed"));
    m_CurveSpeed_RotationClose = curveGet(t.key("m_CurveSpeed_RotationClose"));
    m_RotationAngle = t.f("m_RotationAngle");
    m_TranslateCurveSpeed = curveGet(t.key("m_TranslateCurveSpeed"));
    m_TranslateDirection = t.i("m_TranslateDirection");

    m_TranslateMove = t.f("m_TranslateMove");
    m_SmashDelay = t.f("m_SmashDelay");
    smashRotationType_ = t.i("m_SmashRotationType");
    smashRotationTime_ = t.f("m_SmashRotationTime");
    m_SmashCurveSpeed = curveGet(t.key("m_SmashCurveSpeed"));
    smashDestroy_ = t.b("m_SmashDestroy");
    m_Shake_Slight = curveGet(t.key("m_Shake_Slight"));
    m_Shake_Heavy = curveGet(t.key("m_Shake_Heavy"));
    breaking1_ = t.f("m_breaking1PartTime");
    breaking2_ = t.f("m_breaking2PartTime");
    damageToPlayer_ = t.f("m_damageToPlayerOnZombiSmashing");
    m_OpenCloseCallback = std::make_unique<InteractiveCallback>(values.structField("m_OpenCloseCallback"));
    textOpen_ = StringStruct(values, "m_Text_Open");
    textClose_ = StringStruct(values, "m_Text_Close");
    textLockedOtherSide_ = StringStruct(values, "m_Text_LockedOtherSide");
    for (size_t i = 0, n = values.arraySize("m_Locks"); i < n; i++) m_Locks.emplace_back(values.element("m_Locks", i));
    m_NavlinkOffset = t.v("m_NavlinkOffset");
    navlinkHeavyDoorDelay_ = t.f("m_NavlinkHeavyDoorDelay");
    m_Audio_CrossableType = t.i("m_Audio_CrossableType");
    m_IsDoorImpactSoundBind = t.b("m_IsDoorImpactSoundBind");
    m_ForceFullUpdate = t.b("m_ForceFullUpdate");

    // The constructor's run-time state
    flags_ = kFlagFieldDoorUnknown;  // +0x690 = 0x8000
    machineBuild();                  // 0x10152FA0
}

Door::~Door() {
    if (PlayerManager* pm = PlayerManager::instance()) pm->doorRemove(this);
}

i32 Door::lockedMask() const { return locksOnMask(); }

void Door::machineBuild() {
    // 0x10152FA0: the states (0x10013CF0 the root, 0x10013D80 the others: id, parent, enter, exit,
    // update) and the transitions (0x10013F00: from, to, event, guard), in this order
    StateMachine& m = machine_;
    m.stateAdd(kRoot, -1);
    m.stateAdd(kInit, kRoot);
    m.transitionAdd(kInit, kClosed, kIsClosed);
    m.transitionAdd(kInit, kOpened, kIsOpened);
    m.stateAdd(
        kClosed, kRoot, [this](f32) { closedEnter(); }, [this](f32) { closedExit(); },
        [this](f32 dt) { closedUpdate(dt); });
    m.transitionAdd(kClosed, kDestroyed, kDestroy, [this] { return gateOk(); });
    m.stateAdd(kClosedIdle, kClosed, {}, {}, [](f32) {});  // 0x1019F8A0: nothing
    m.transitionAdd(kClosedIdle, kOpening, kOpen, [this] { return gateOk(); });
    m.transitionAdd(kClosedIdle, kWaitLoading, kOpen);
    m.stateAdd(kWaitLoading, kClosed, {}, [this](f32) { waitLoadingExit(); }, [this](f32) { waitLoadingUpdate(); });
    m.transitionAdd(kWaitLoading, kOpening, kTick, [this] { return gateOk(); });
    m.transitionAdd(kWaitLoading, kClosedIdle, kTick, [this] { return waitDone(); });

    m.stateAdd(kMoving, kRoot, [this](f32) { movingEnter(); }, [this](f32) { movingExit(); });
    m.transitionAdd(kMoving, kClosed, kIsClosed);
    m.transitionAdd(kMoving, kOpened, kIsOpened);
    m.stateAdd(
        kOpening, kMoving, [this](f32) { openingEnter(); }, [this](f32) { openingExit(); },
        [this](f32 dt) { openingUpdate(dt); });
    m.transitionAdd(kOpening, kClosing, kClose);
    m.transitionAdd(kOpening, kClosing, kTick, [this] { return streamingClose(); });
    m.stateAdd(
        kClosing, kMoving, [this](f32) { closingEnter(); }, [this](f32) { closingExit(); },
        [this](f32 dt) { closingUpdate(dt); });
    m.transitionAdd(kClosing, kOpening, kOpen);
    m.stateAdd(kOpened, kRoot, [this](f32) { openedEnter(); }, [this](f32) { openedExit(); });
    m.transitionAdd(kOpened, kClosing, kClose);
    m.transitionAdd(kOpened, kClosing, kTick, [this] { return streamingClose(); });
    m.stateAdd(kDestroyed, kRoot, [this](f32) { destroyedEnter(); });
}

void Door::reset() {
    // 0x10157F80
    Entity::reset();  // 0x1025CE00
    machine_.reset();    // 0x100147A0
    flags_ |= kFlagIdle;
    previousState_ = state_ = kInit;
    triedToOpen_ = 0;
    fastClose_ = false;
    shakeSoundOnce_ = false;  // +0x61C (0x10157FCC), the shake's probe latch (DoorStates.cpp)
    turned_ = 0;
    direction_ = 1.0f;

    // The initial frame (vt+0x2C the sight, vt+0x34 the rotation axis, vt+0x24 X, vt+0x18 the position)
    initSight_ = object->sightGet();
    axis_ = object->bankingGet();
    initX_ = object->xAxisGet();
    initPosition_ = object->posGet();
    storedOpener_ = {};
    flags_ &= ~0x800u;
    damageTimerOn_ = false;
    updates_ = 0;

    // (+0x668, the broken door's template: none)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The padlock (visual ID 10), rendered while a padlock lock is active
    padlock_ = ai.OBJ_MDFGetByID(object, 3, 10);
    if (padlock_) ai.MDF_ControlRenderSet(padlock_, lockActiveOfType(3) ? 1 : 0);
    motion81_ = ai.OBJ_MDFGet(object, 0x51, 0);
    zone_ = ai.OBJ_MDFGet(object, 0x13, 0);
    flags_ &= ~kFlagSynchro;
    streaming_ = false;
    special_ = false;
    specialId_ = -1;
    saveOnState_ = true;

    // The navigation link: the object's first rabbids::Crossable_Gen (0x10151390)
    navlink_ = aiOf<Crossable_Gen>(object);
    flags_ = (flags_ & ~kFlagFieldDoorOpen) | kFlagFieldDoorUnknown;
    fieldBind_[0] = fieldBind_[1] = -1;
    field_[0] = field_[1] = nullptr;  // (+0x628..+0x634, the handles released)
    fieldHandle_[0] = fieldHandle_[1] = nullptr;

    // The sound navigation: the AI modifier of ID 6, if it's a rabbids::Crossable_Gen
    soundNav_ = nullptr;
    if (MDF* m = ai.OBJ_MDFGetByID(object, 0x45, 6)) {
        soundNav_ = dynamic_cast<Crossable_Gen*>(g_ai_EngineInterface->modelGet(m));  // [I] C++'s class test (T11)
        m_Audio_CrossableType = 0x200;
    } else {
        m_Audio_CrossableType = 1;
    }

    damage_ = damagePrev_ = damageExtra_ = 0;

    // The two open sights (rotations only): the initial sight turned by ±m_RotationAngle about the axis
    if (m_OpeningType == 0) {
        openSightPlus_ = rotateCW(initSight_, m_RotationAngle * kDegToRad, axis_);
        openSightMinus_ = rotateCW(initSight_, m_RotationAngle * -kDegToRad, axis_);
    }

    positionCopy_ = initPosition_;
    smashTimer_ = m_SmashDelay;
    hitEnemies_ = false;
    shaking_ = false;

    // flags = (~((f & 0xFFFFFC7C) << 8) & 0x1000) | (f & 0xFFFFCC5C) | 0x400
    flags_ = (~((flags_ & 0xFFFFFC7Cu) << 8) & 0x1000u) | (flags_ & 0xFFFFCC5Cu) | 0x400u;
    // CallbackPaf on the object's modifier of rank 0 (0x100106E0): [I] the hits it reports (zombies)
    // aren't implemented, not hooked
}

void Door::init() {
    // 0x101574C0
    Entity::init();  // 0x1025CAA0
    InteractiveCallback& cb = *m_OpenCloseCallback;
    if (forceInteractionParams_) {
        // The callback's and the locks' interaction values forced (the locks' but the commodes')
        cb.localPositionSet({0.6f, 0.0f, 1.4f});
        cb.allowedAngleSet(30.0f);
        cb.rangeSet(2.5f);
        cb.globalPositionSet({});
        cb.zoneSet({-0.6f, 0.0f, -0.3f}, {0.6f, 0.0f, 0.5f});

        // The locks' callbacks but the commodes' the same; a bar's or a barricade's with the camera's
        // default mode 0 also its mode −1 (L+0x174) and DOF_Barricade's render parameter (0x203,
        // L+0x25C)
        for (DoorBlocker& l : m_Locks) {
            if (l.type() == 5) continue;
            InteractiveCallback& lc = l.callback();
            lc.allowedAngleSet(30.0f);
            lc.rangeSet(2.5f);
            lc.localPositionSet({0.6f, 0.0f, 1.4f});
            lc.globalPositionSet({});
            lc.zoneSet({-0.6f, 0.0f, -0.3f}, {0.6f, 0.0f, 0.5f});
            if ((l.type() == 6 || l.type() == 4) && lc.camera().modeDefault == 0) {
                lc.cameraModeSet(-1);
                lc.renderParamIdSet(0x203);
            }
        }
    }

    cb.objectSet(object, modifier);  // +0x298 = +0x20, 0x1015E270
    cb.reset();  // vt+0x10 (0x1015E440)
    cb.endsAtUseSet(true);  // +0x3D8 (cb+0x160)
    cb.activationSet([this] { use(); });  // cb+0x198: 0x101569C0
    cb.beginCheckSet([this](Player* p) { return beginCheck(p); });  // cb+0x188: 0x101567B0
    savedAllowedAngle_ = cb.allowedAngle();  // vt+0x84
    if (m_DoorType == 2) cb.enable(false);  // a fake door: never enabled
    callbackEnable();  // 0x10156D40
    for (DoorBlocker& l : m_Locks) {
        l.objectSet(object);  // +0x3D8 (0x1000B810)
        l.init(modifier);  // vt+0x10 (0x1016E250)
    }

    // 0x101BDFA0 -> 0x10156330: the state, release bits and the digicode's number.
    bool savedCode = false;
    if (object)
        if (Universe* u = Universe::instance())
            if (auto r = u->saves().doorRead(object->saveKeyGet())) {
                savedCode = r->digicodeUnlockNumber >= 0;
                m_InitialState = r->state;
                for (size_t i = 0; i < m_Locks.size() && i < 32; i++) {
                    m_Locks[i].saveUnlockedRestore((r->unlockedBlockers & (1u << i)) != 0);
                    if (m_Locks[i].type() == 9) m_Locks[i].digicodeUnlockNumberSet(r->digicodeUnlockNumber);
                }
            }

    // 0x101BDFA0: without a saved nonnegative code, draw once for every door, including
    // doors without a keypad. Share that number among its negative type-9 blockers and save it.
    if (!savedCode) {
        const i32 code = i32(g_AIFunctionTable->MTH_IntRand(0, 10000));
        bool assigned = false;
        for (DoorBlocker& lock : m_Locks) {
            if (lock.type() == 9 && lock.digicodeUnlockNumber() < 0) {
                lock.digicodeUnlockNumberSet(code);
                assigned = true;
            }
        }

        if (assigned) saveRecord();
    }

    // The barricade rule: with two or more barricade slots (type 4), or an active key card, card
    // lock, digicode, hack or padlock (types 7, 8, 9, 10, 3), every barricade slot is enabled when
    // none of those is active (and then usable more than once). The call to 0x1016CFE0 in the
    // count's loop has its result dropped, so every barricade slot counts, active or not
    // (docs/known-bugs.md #36).
    u32 barricades = 0;
    for (const DoorBlocker& l : m_Locks)
        if (l.type() == 4) barricades++;
    auto noneActive = [&](i32 type) {
        for (const DoorBlocker& l : m_Locks)
            if (l.type() == type && l.active()) return false;
        return true;
    };

    const bool none3 = noneActive(3), none7 = noneActive(7), none8 = noneActive(8), none9 = noneActive(9),
               none10 = noneActive(10);
    const bool free = none3 && none7 && none8 && none9 && none10;

    if (1 < barricades || !free) {
        for (DoorBlocker& l : m_Locks) {
            if (l.type() != 4) continue;
            l.enableSet(free ? 1 : 0);
            if (free) l.useOneTimeSet(false);
        }
    }

    // The gates: a rabbids::SynchroLoading AI on the door (0x101514D0: flag 0x4000); the streaming
    // objects, each m_DynLoadingObject's object's rabbids::DynLoading (0x10151430: +0x670 / +0x674),
    // any of which makes a streaming door (+0x66C); the special doors 1 and 2 (+0x678)
    flags_ = aiOf<SynchroLoading>(object) ? (flags_ | kFlagSynchro) : (flags_ & ~kFlagSynchro);
    for (size_t i = 0; i < 2; i++) {
        // (the reference's object: +8 > 0, +4)
        OBJ* o = m_DynLoadingObject[i] ? g_ai_EngineInterface->levelObjectGet(m_DynLoadingObject[i]) : nullptr;
        if (!o) continue;
        dynLoadingObjects_[i] = aiOf<DynLoading>(o);
        if (dynLoadingObjects_[i]) streaming_ = true;
    }

    if (m_SpecialDoor1[0] || m_SpecialDoor1[1]) {
        special_ = true;
        specialId_ = 0;
    } else {
        special_ = false;
    }

    if (streaming_ || (flags_ & kFlagSynchro) || special_) {
        saveOnState_ = false;
        m_InitialState = 0;
    }

    // The navigation link placed at m_NavlinkOffset through the object, with its initial sight
    if (navlink_ || soundNav_) {
        Gear::Vec3 off;
        g_AIFunctionTable->OBJ_VecLocalToGlobal(object, &m_NavlinkOffset, &off);
        const Gear::Vec3 at{off.x + initPosition_.x, initPosition_.y + off.y, initPosition_.z + off.z};
        if (navlink_) {
            navlink_->typeStore(0x200);  // +0x30 = 0x200 directly
            navlink_->placeSet(at, initSight_);
            navDelay_ = 0;
            navigationUpdate(0);
        }

        if (soundNav_) soundNav_->placeSet(at, initSight_);
    }

    if (motion81_) g_AIFunctionTable->MDF_ControlApplySet(motion81_, 1);

    // The MOTION bodies: the kinematic body on, the door zone off
    bodiesSet(true, false);

    // The machine started, and the first event: closed (10), or opened (9) at once
    machine_.start();  // 0x10014660
    i32 event = -1;
    if (m_InitialState == 0) {
        event = kIsClosed;
    } else if (m_InitialState == 1 || m_InitialState == 2) {
        if (m_OpeningType == 0) {
            direction_ = m_RotationDirection == 0   ? -1.0f
                         : m_RotationDirection == 1 ? 1.0f
                         : m_InitialState == 2      ? -1.0f
                                                    : 1.0f;
            const Gear::Vec3 sight = direction_ < 0.0f ? openSightMinus_ : openSightPlus_;
            object->sightBankingSet(&sight, &axis_);  // vt+0x30
        } else if (m_OpeningType == 1) {
            const Gear::Vec3 d = translateDirection();
            const Gear::Vec3 move{d.x * m_TranslateMove, d.y * m_TranslateMove, d.z * m_TranslateMove};
            const Gear::Vec3 p = object->posGet();
            const Gear::Vec3 to{move.x + p.x, p.y + move.y, p.z + move.z};

            object->posSet(&to);  // vt+0x1C
        }

        event = kIsOpened;
    }

    if (event >= 0) machine_.dispatch(event);  // 0x100144F0
    locksMask_ = locksOnMask();
    minimapFloorsFrame_ = -1;  // +0x6AC
    minimapFloor_ = -1;  // +0x6B0
}

bool Door::minimapFloorShown() {
    // 0x10155D00: with the players list, the minimap's floor of its place (0x102DAE30), looked up
    // again when none is kept or the floors changed since (the list's +0x11A0); none: false. Its floor
    // plan's mb_Visible
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return false;
    if (minimapFloorsFrame_ == -1 || minimapFloor_ == -1 || u32(minimapFloorsFrame_) != pm->minimapFloorsFrame()) {
        u32 index = 0;
        if (!pm->minimapFloorOf(object->posGet(), &index)) {  // vt+0x18
            minimapFloor_ = -1;
            return false;
        }

        minimapFloor_ = i32(index);
        minimapFloorsFrame_ = i32(pm->minimapFloorsFrame());
    }

    const std::vector<PlayerManager::MinimapFloor>& floors = pm->minimapFloors();
    if (minimapFloor_ < 0 || size_t(minimapFloor_) >= floors.size()) return false;
    const NavGeometryGhost* ghost = floors[size_t(minimapFloor_)].instance;
    return ghost && ghost->visible();  // its +0x38
}

void Door::start() {
    // 0x10157260: the Entity's (0x1025CA20), then the six dust templates (DoorStates.cpp), each
    // looked up once by its key
    Entity::start();
    dustTemplatesLoad();
}

void Door::update1(f32 dt) {
    // 0x10152090
    entityUpdate(dt);  // 0x1025B790

    // Within 10 m of player 0 (after the 6th update), or always with m_ForceFullUpdate
    const Gear::Vec3 p = object->posGet();
    const Gear::Vec3 q = playerPosition(player0());
    bool near = true;

    if (!m_ForceFullUpdate && 5 < updates_) {
        const f32 dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
        near = dy * dy + dx * dx + dz * dz < 100.0f;
    }

    updates_++;
    triedToOpen_ = triedToOpen_ < 2 ? 0 : triedToOpen_ - 1;
    const i32 mask = locksOnMask();
    const bool locksChanged = locksMask_ != mask;
    locksMask_ = mask;

    // 0x10152090 -> 0x101BFB20: lock changes always write, including streaming doors.
    // +0x680 gates open/closed state changes only (DoorStates.cpp).
    if (locksChanged) saveRecord();
    if (near) {
        m_OpenCloseCallback->callbackUpdate(dt);  // cb vt+0x48 (0x1015D790)

        // The commode's and the bar's side (0x101529D0), for the barricades' prompt
        bool commodeHere = false, barHere = false;
        for (DoorBlocker& l : m_Locks) {
            if (commodeHere) break;
            if (!(l.active() && l.on())) continue;
            if (l.type() == 5)
                commodeHere = lockSideHere(l);
            else if (l.type() == 6)
                barHere = lockSideHere(l);
        }

        // Each lock's update (vt+0x48, 0x1016C0C0) and whether its prompt is offered:
        // active and not used up; a commode's
        // also while on; the others only while the door is closed, a barricade's not with a commode
        // or a bar on this side
        bool commodeOn = false;
        for (DoorBlocker& l : m_Locks) {
            l.update(dt);
            bool offered = l.active() && !(l.useOneTime() && l.usedOnce());
            if (l.type() == 5) {
                if (l.active()) commodeOn = commodeOn || l.on();
            } else {
                offered = offered && (flags_ & kFlagClosed) != 0;
                if (l.type() == 4) offered = offered && !barHere && !commodeHere;
            }

            l.offeredSet(offered);
        }

        // The navigation link one-way while a commode holds the door (0x1014C760: its
        // m_NavLink_IsUniDirectional)
        if (navlink_) navlink_->uniDirectionalSet(commodeOn);
    }

    machine_.tick(dt);  // 0x10014800

    // Unless broken: visual 0 rendered by m_displayVisual, the COB applied unless hidden and unlocked
    if (!(flags_ & kFlagBroken)) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        MDF* cob = ai.OBJ_MDFGet(object, 0x14, 0);
        MDF* visual = ai.OBJ_MDFGet(object, 3, 0);
        const bool apply = m_displayVisual || locked();

        if (visual) ai.MDF_ControlRenderSet(visual, m_displayVisual ? 1 : 0);
        if (cob) ai.MDF_ControlApplySet(cob, apply ? 1 : 0);
    }

    navigationUpdate(dt);
    fieldDoorUpdate(!m_IsDoorImpactSoundBind || (flags_ & (kFlagOpening | kFlagOpen)) != 0);

    // In the players list's doors (DAT_103952F4 +0x1118) once (0x20); the damage bookkeeping
    if (!(flags_ & kFlagListed)) {
        if (PlayerManager* pm = PlayerManager::instance()) pm->doorAdd(this);
        flags_ |= kFlagListed;
    }

    const f32 prev = damagePrev_;
    damagePrev_ = damage_;
    flags_ = prev != damage_ ? (flags_ | kFlagDamageChanged) : (flags_ & ~kFlagDamageChanged);
    if (damageTimerOn_) {
        damageTimer_ = damageTimer_ + dt;
        if (10.0f < damageTimer_) {
            damageTimer_ = 0;
            damageTimerOn_ = false;
            damageBlocked_ = 0;
        }
    }
}

void Door::update3(f32) {
    // 0x10152040: the callback's enable, each lock's late update (0x1016E060: every type's), flag
    // 0x400
    callbackEnable();
    for (DoorBlocker& l : m_Locks) l.lateUpdate();
    flags_ |= kFlagLate;
}

DoorBlocker* Door::commode() {
    // 0x100DF3C0
    for (DoorBlocker& l : m_Locks)
        if (l.type() == 5) return &l;
    return nullptr;
}

void Door::callbackEnable() {
    // 0x10156D40 (the position and sight it keeps, +0x4A0 / +0x494, are the callback's +0x228 /
    // +0x21C's neighbours; nothing here reads them)
    if (m_DoorType != 2) m_OpenCloseCallback->enable((flags_ & kFlagIdle) != 0 && !lockPromptHere() && !hackArmed());
    if (specialGameState()) m_OpenCloseCallback->promptShow(false);
}

bool Door::beginCheck(Player* player) {
    // 0x101567B0: a lock on the other side refuses, with m_Text_LockedOtherSide for 1.5 s to the
    // player (the callback's user set for it, then cleared) and the handle's rattle (item 10)
    triedToOpen_ = 2;
    if (lockedOtherSide()) {
        m_OpenCloseCallback->userSet(player);
        m_OpenCloseCallback->timedTextShow(textLockedOtherSide_, 1.5f);
        m_OpenCloseCallback->userSet(nullptr);
        sounds_.playItem(10, false, nullptr, 0, false, i64(0xFFFFFFFFu));

        return false;
    }

    return true;
}

void Door::use() {
    // 0x101569C0 (the callback's activation)
    if (!(flags_ & kFlagIdle) || !triggersOk()) {
        sounds_.playItem(10, false, nullptr, 0, false, i64(0xFFFFFFFFu));  // Handle_Shake
        return;
    }

    Player* opener = m_OpenCloseCallback->user();  // cb+0xA8
    if (state_ == kClosed) {
        if (machine_.currentIs(kWaitLoading)) return;  // 0x10013B30(8)

        // Running into it (behaviour 0x2D, the run) bashes a door that isn't metal open
        if (opener && opener->actor && opener->actor->isRunning(0x2D) && m_DoorType != 1) {
            open(opener, true, false, 0);
            smash(true, false);
            return;
        }

        const bool lockedNow = locked();
        const u32 before = flags_;
        open(opener, !lockedNow, true, 0);
        if (before & kFlagClosed) {
            flags_ |= kFlagUsed;
            smashTimer_ = m_SmashDelay;
        }

        return;
    }

    if (state_ == kOpened) {
        fastClose_ = false;
        machine_.post(kClose);  // 0x100144C0
        return;
    }

    // Moving, half way or more: reversed. (Unreachable from the callback: disabled while moving.)
    if (0.5f <= progress_) {
        if ((flags_ & kFlagOpening) && previousState_ == kClosed) {
            fastClose_ = false;
            machine_.post(kClose);  // 0x100144C0
        } else if ((flags_ & kFlagClosing) && previousState_ == kOpened) {
            open(opener, true, false, 0);
        }
    }
}

void Door::open(Player* opener, bool force, bool sound, i32 direction) {
    // 0x10156000
    if (specialGameState()) return;
    if (!force && locked()) return;
    flags_ = sound ? (flags_ | kFlagStartSound) : (flags_ & ~kFlagStartSound);
    i32 mode = m_RotationDirection;
    if (0 < direction) mode = direction != 1 ? 1 : 0;
    if (mode == 0) {
        direction_ = -1.0f;
    } else if (mode == 1) {
        direction_ = 1.0f;
    } else if (opener) {
        // Away from the opener: (door − opener) · the sight; ≥ 0 → −1
        const Gear::Vec3 s = object->sightGet();
        const Gear::Vec3 o = playerPosition(opener);
        const Gear::Vec3 p = object->posGet();
        const f32 d = (p.x - o.x) * s.x + (p.y - o.y) * s.y + (p.z - o.z) * s.z;

        direction_ = 0.0f > d ? 1.0f : -1.0f;
    } else {
        // No opener: away from a stored position (a zombie's, +0x64C, 0x10050230), which is then
        // cleared, each barricade (lock type 4) burst while the door's locked (0x10155680,
        // 0x1016D010) and its use cancelled (cb+0xA3); while it's null, from player 0 (0x102DB660)
        const Gear::Vec3 zero{};
        if (storedOpener_.x != zero.x || storedOpener_.y != zero.y || storedOpener_.z != zero.z) {
            const Gear::Vec3 s = object->sightGet();
            const Gear::Vec3 p = object->posGet();
            const f32 d = (p.y - storedOpener_.y) * s.y + (p.x - storedOpener_.x) * s.x + (p.z - storedOpener_.z) * s.z;

            direction_ = 0.0f <= d ? -1.0f : 1.0f;
            storedOpener_ = zero;
            for (DoorBlocker& l : m_Locks) {
                if (l.type() != 4) continue;
                if (locked()) l.burst();  // 0x10155680, 0x1016D010
                l.callback().cancelledSet(true);
            }
        } else if (Player* p0 = player0()) {
            const Gear::Vec3 s = object->sightGet();
            const Gear::Vec3 o = playerPosition(p0);
            const Gear::Vec3 p = object->posGet();
            const f32 d = (p.y - o.y) * s.y + (p.x - o.x) * s.x + (p.z - o.z) * s.z;

            direction_ = 0.0f <= d ? -1.0f : 1.0f;
        }

        machine_.dispatch(kOpen);
        return;
    }

    // With an opener: the streaming objects' request (0x10156820), and a SynchroLoading door's
    // opener's puppet (vt+0x94(0), then 0x102713F0(1): [I] not mirrored)
    streamingRequest(opener);
    machine_.dispatch(kOpen);
}

void Door::scriptOpen(i32 playerId, bool force, i32 direction) {
    // 0x10153B50: the opener the player manager's slot's player (0x102DBCF0, +0x10C8), else none
    PlayerManager* pm = PlayerManager::instance();
    Player* opener = pm && 0 <= playerId ? pm->player(u32(playerId)) : nullptr;
    open(opener, force, true, direction);
}

bool Door::streamingLoaded() const {
    // 0x10153700: one of the streaming objects' states loaded (0x101B11F0)
    for (const DynLoading* d : dynLoadingObjects_)
        if (d && d->loaded()) return true;
    return false;
}

bool Door::streamingLoading() const {
    // 0x10153740: one of them loading (0x101B1230)
    for (const DynLoading* d : dynLoadingObjects_)
        if (d && d->loading()) return true;
    return false;
}

bool Door::streamingIdle() const {
    // 0x10153780: none loaded nor loading
    for (const DynLoading* d : dynLoadingObjects_)
        if (d && (d->loaded() || d->loading())) return false;
    return true;
}

void Door::streamingRequest(Player* opener) {
    // 0x10156820: with nothing loading, the first streaming object the opener is on the side of (the
    // opener's position from the door against the object's sight from the door, above 0.0001: the
    // sight read as a position, known-bugs #38) is asked for its state (0x101B1270) unless it has it
    if (!opener || streamingLoading()) return;
    for (DynLoading* d : dynLoadingObjects_) {
        if (!d) continue;
        const Gear::Vec3 p = object->posGet();  // vt+0x18
        const Gear::Vec3 s = d->object->sightGet();  // vt+0x2C
        const Gear::Vec3 o = playerPosition(opener);  // 0x1019A150
        const f32 dot = (o.y - p.y) * (s.y - p.y) + (o.x - p.x) * (s.x - p.x) + (o.z - p.z) * (s.z - p.z);

        if (0.0001f < dot) {
            if (!d->loaded()) d->execLoad();
            return;
        }
    }
}

void Door::smash(bool stimulus, bool hit) {
    // 0x10156930: the smash motion (0x80, not 0x100), item 3 (4 with a hit), and with `stimulus`
    // the noise (the interest manager's 0x10295490(the object's position (vt+0x18), life 5, radius 20,
    // path radius 20, priority 2, follow 0, no emitter, type 0x10, for all))
    flags_ = (flags_ & ~kFlagUsed) | kFlagSmash;
    hitEnemies_ = hit;
    sounds_.playItem(hit ? 4 : 3, true, nullptr, 0, false, i64(0xFFFFFFFFu));
    if (stimulus)
        if (InterestManager* interests = InterestManager::instance())
            interests->emit(object->posGet(), 5.0f, 20.0f, 20.0f, 2, false, nullptr, 0x10, nullptr);
}

void Door::unstick() {
    // 0x10152730: the objects whose zone of ID 13 (the puppets' body zone, Puppet_HM_First_1.zde)
    // overlaps the door's zone (SCR_AddFilter: class 0x13, ID 0xD; ZDE_OverlapSnPBvBvGetAllObj, at
    // most 8), whose puppet's DYN ran out of iterations in its last apply, are placed beside the
    // door, on their side
    if (!zone_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.SCR_AddFilter(0x10001, 0x13, 0, 0, 0);
    ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
    OBJ* found[8] = {};
    const i64 n = ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, 8);
    unstickReport_.runs++;
    unstickReport_.found = i32(n);
    unstickReport_.placed = 0;
    for (i64 i = 0; i < n; i++) {
        // 0x10140E70: the object's first rabbids::Puppet (class hash 0x83535F61). [I] The player's
        // survivor puppets are the gamecode's only Puppets here
        HumanPuppet* puppet = aiOf<HumanPuppet>(found[i]);
        if (!puppet) continue;
        MDF* dyn = ai.OBJ_MDFGet(puppet->object, 0x15, 0);
        if (!dyn || !(ai.DYN_FlagsGet(dyn) & 0x10000000)) continue;

        // Beside the door: 0.6 m along its leaf (X) and 0.8 m out on the puppet's side of its sight
        Gear::Vec3 s = object->sightGet();  // vt+0x2C
        const Gear::Vec3 pp = puppet->object->posGet(), dp = object->posGet();
        if ((pp.x - dp.x) * s.x + (pp.y - dp.y) * s.y + (pp.z - dp.z) * s.z < 0.0f) s = {-s.x, -s.y, -s.z};
        s = {s.x * 0.8f, s.y * 0.8f, s.z * 0.8f};  // 0x1031AFE0
        const Gear::Vec3 x = object->xAxisGet();  // vt+0x24
        const Gear::Vec3 a{x.x * 0.6f, x.y * 0.6f, x.z * 0.6f};  // 0x1031E214
        const Gear::Vec3 p = object->posGet();
        const Gear::Vec3 to{p.x + a.x + s.x, p.y + a.y + s.y, p.z + a.z + s.z};

        // The puppet's actor (+0xBC), placed facing the puppet's sight, Z up (0x1035C0E8), with
        // its puppet (0x1025C8C0(to, sight, up, 1, 0, 1, 1))
        if (PlayableActor* actor = puppet->playableActor()) {
            const Gear::Vec3 sight = puppet->object->sightGet();
            actor->placeAt(to, sight, {0.0f, 0.0f, 1.0f}, true, false, true, true);
            unstickReport_.placed++;
        }
    }
}

bool Door::locked() const {
    for (const DoorBlocker& l : m_Locks)
        if (l.active() && l.on()) return true;
    return false;
}

bool Door::lockActiveOfType(i32 type) const {
    for (const DoorBlocker& l : m_Locks)
        if (l.type() == type && l.active()) return true;
    return false;
}

i32 Door::locksOnMask() const {
    i32 mask = 0;
    for (size_t i = 0; i < m_Locks.size(); i++)
        if (m_Locks[i].active() && m_Locks[i].on()) mask += 1 << (i & 31);
    return mask;
}

bool Door::lockSideHere(const DoorBlocker& l) const {
    // 0x101529D0: whether the player (player 0, 0x102DB660) is on the lock's side of the door. The
    // lock has no object (+0x1C): its visual (m_Visual.m_Blocker) gives the side; none, this side.
    Player* p0 = player0();
    if (!p0) return false;
    OBJ* b = l.blocker();
    if (!b) return true;
    bool atDoor = false;
    const f32 d = sideDot(object->posGet(), object->sightGet(), b, playerPosition(p0), atDoor);
    if (!atDoor) return !(d < 0.0f || d == 0.0f);

    return !(-0.1f < d || d == -0.1f);
}

bool Door::lockedOtherSide() const {
    // 0x10155760: an active lock that's on, seen from the player using the callback (cb+0xA8) on
    // the other side of its visual; a lock without a visual counts as on the other side
    const Player* user = m_OpenCloseCallback->user();
    if (!user) return false;
    for (const DoorBlocker& l : m_Locks) {
        if (!(l.active() && l.on())) continue;
        OBJ* b = l.blocker();
        if (!b) return true;
        bool atDoor = false;
        const f32 d = sideDot(object->posGet(), object->sightGet(), b, playerPosition(user), atDoor);
        if (!atDoor ? d <= 0.0f : 0.1f < d) return true;
    }

    return false;
}

bool Door::lockPromptHere() const {
    // 0x101556F0: an active lock that's on, on the player's side
    for (const DoorBlocker& l : m_Locks)
        if (l.active() && l.on() && lockSideHere(l)) return true;
    return false;
}

bool Door::hackArmed() const {
    // 0x10155DD0: a DRC hack lock (10) armed and not done
    for (const DoorBlocker& l : m_Locks)
        if (l.type() == 10 && l.hackArmed()) return true;
    return false;
}

void Door::locksOff() {
    // 0x10155F40: every lock off, a commode's only while it blocks (its visual stays); the others'
    // visuals off (0x1016D5A0) and switched off (0x1016DE80(0))
    for (DoorBlocker& l : m_Locks) {
        if (l.type() == 5) {
            if (l.active() && l.on()) l.enableSet(0);
            continue;
        }

        l.visualOff();
        l.onSet(false);
        l.enableSet(0);
    }

    // 0x10155FC8: the door's record is written here, at once (0x101BFB20), not at the next update's comparison of the
    // locks' mask: a door scanned with the door hacking device, or opened by a script, whose update doesn't come
    // before its state is left must still be saved unlocked
    saveRecord();
}

f32 Door::damageNeeded() const {
    // 0x10152ED0: the locks' strength: each one in use (+0x3E1) its m_OvertimeApplicationDRC
    // (+0x104), each active nailed barricade its m_Overtime (+0x100); −1 with an active lock that's
    // on and isn't a barricade, or a barricade without a strength
    f32 sum = 0;
    for (const DoorBlocker& l : m_Locks) {
        sum = (l.used() ? l.overtimeDrc() : 0.0f) + sum;
        if (l.active() && l.on()) {
            if (l.type() != 4 || l.overtime() < 0.0f) return -1.0f;
            sum = l.overtime() + sum;
        }
    }

    return sum;
}

bool Door::triggersOk() const {
    // 0x10152E60: m_NeededTriggers with m_LogicalConnector (0 all, 1 any). [I] The triggers
    // (0x102FE8D0) aren't implemented: none holds. No door has any.
    const size_t held = 0;
    if (m_LogicalConnector == 0) return held == m_NeededTriggers;

    return m_LogicalConnector == 1 && held != 0;
}

bool Door::specialGameState() const {
    // 0x10155C90: game state 5 (0x102E6B80 / 0x102E6C10 / 0x102E6ED0) while m_SpecialDoor3.
    // [I] The game states aren't implemented: it doesn't hold.
    return false;
}

bool Door::gateOk() {
    // 0x10153CD0: a streaming door's objects, one of them loaded (0x10153700), and the loader not
    // committing (the loading manager's 0x101B1FD0); a special door's engine state (ai::EngineInterface
    // vt+0x80 with +0x67C + 1). Refused: the prompt hidden (cb vt+0x58(0)).
    auto refuse = [this] {
        m_OpenCloseCallback->promptShow(false);
        return false;
    };

    if (streaming_) {
        if (!streamingLoaded()) return refuse();
        Universe* u = Universe::instance();
        if (u && u->loading().committing()) return refuse();
    }

    if (special_ && !g_ai_EngineInterface->specialDoorReady(specialId_ + 1)) return refuse();
    return true;
}

bool Door::hackGateOk() const {
    // 0x10152680
    if (streaming_) {
        if (!streamingLoaded()) return false;
        Universe* u = Universe::instance();
        if (u && u->loading().committing()) return false;
    }

    if (special_ && !g_ai_EngineInterface->specialDoorReady(specialId_ + 1)) return false;
    return true;
}

void Door::locksHackArm() {
    // 0x101E05D0
    for (DoorBlocker& l : m_Locks)
        if (l.active()) l.hackArm();
}

void Door::navigationUpdate(f32 dt) {
    // 0x10156DF0
    if (navlink_) {
        const bool open = (flags_ & kFlagOpen) != 0;
        i32 type = 1;
        u16 flags = open ? 1 : 2;

        if (!open) {
            f32 d = navDelay_ - dt;
            if (d < 0.0f) d = 0.0f;
            navDelay_ = d;
            type = 0x200;
        }

        if (damageTimerOn_) flags |= 4;
        navlink_->typeSet(type);
        navlink_->flagsSet(flags);
    }

    if (soundNav_) soundNav_->typeSet((flags_ & kFlagClosed) ? m_Audio_CrossableType : 1);
}

void Door::fieldDoorUpdate(bool open) {
    // 0x10156F50: on a change of the open state, or while the door's bind isn't found (0x8000)
    const bool was = (flags_ & kFlagFieldDoorOpen) != 0;
    if (was == open && !(flags_ & kFlagFieldDoorUnknown)) return;

    if (flags_ & kFlagFieldDoorUnknown) {
        // Every field of the sound manager (the AI manager's +0x40, its list +0x74, no null checks:
        // [I] a session without it searches nothing) whose object is still there: the bind of each
        // layer at the door's position 0.5 m up (snf::Interface vt+0x28, a box 1 m higher). The
        // bind of each search is kept, found or not, so a field after the door's in the list
        // takes it back to −1 (docs/known-bugs.md #37); a found one keeps its field and clears 0x8000.
        AIManager* m = AIManager::instance();
        if (SoundManager* sm = m ? m->sound() : nullptr) {
            for (const SoundManager::Field& f : sm->fields()) {
                if (!f.object || !f.field) continue;
                Gear::Vec3 p = object->posGet();  // vt+0x18
                p.z = p.z + 0.5f;
                for (u32 layer = 0; layer < 2; layer++) {
                    const i32 bind = g_snf_Interface->bindFind(f.field, layer, &p, 1.0f);
                    fieldBind_[layer] = bind;
                    if (bind == -1) continue;
                    flags_ &= ~kFlagFieldDoorUnknown;
                    field_[layer] = f.field;
                    fieldHandle_[layer] = f.object;
                }
            }
        }
    }

    // The open level of each layer's bind: 1 open, 0 shut (vt+0x1C), while its field's object is there
    for (u32 layer = 0; layer < 2; layer++)
        if (fieldBind_[layer] != -1 && fieldHandle_[layer])
            g_snf_Interface->bindOpenSet(field_[layer], layer, fieldBind_[layer], open ? 1.0f : 0.0f);
    flags_ = open ? (flags_ | kFlagFieldDoorOpen) : (flags_ & ~kFlagFieldDoorOpen);
}

void Door::smashDelayUpdate(f32 dt) {
    // 0x10156EA0: after a use (0x100), m_SmashDelay counts down; past it, the opening's prompt
    // (as the Opening's enter set it)
    if (!(flags_ & kFlagUsed)) return;
    if (0.0f <= smashTimer_) {
        smashTimer_ = smashTimer_ - dt;
        return;
    }

    flags_ &= ~(kFlagSmash | kFlagUsed);
    promptOpenSide();
    m_OpenCloseCallback->promptRefresh();
}

void Door::promptOpenSide() {
    // The text m_Text_Close, and the allowed angle 360 (the old one kept) unless it is already
    m_OpenCloseCallback->textSet(textClose_);
    if (m_OpenCloseCallback->allowedAngle() != 360.0f) {
        savedAllowedAngle_ = m_OpenCloseCallback->allowedAngle();
        m_OpenCloseCallback->allowedAngleSet(360.0f);
    }
}

void Door::promptClosedSide() {
    // The text m_Text_Open, and the allowed angle back when it was 360
    m_OpenCloseCallback->textSet(textOpen_);
    if (m_OpenCloseCallback->allowedAngle() == 360.0f) m_OpenCloseCallback->allowedAngleSet(savedAllowedAngle_);
}

f32 Door::openAngle() const { return std::fabs(vecAngle(object->sightGet(), initSight_, axis_)) * kRadToDeg; }

Gear::Vec3 Door::translateDirection() const {
    // m_TranslateDirection: 0 +Z, 1 −Z, 2 +Y, 3 −Y, 4 +X, 5 −X of the object's current axes
    switch (m_TranslateDirection) {
        case 0:
            return object->bankingGet();
        case 1:
            return object->bankingGet() * -1.0f;
        case 2:
            return object->sightGet();
        case 3:
            return object->sightGet() * -1.0f;
        case 4:
            return object->xAxisGet();
        case 5:
            return object->xAxisGet() * -1.0f;
        default:
            return {};
    }
}

void Door::bodiesSet(bool body0, bool body1) {
    // The MOTION entity (OBJ_MDFGet 0x44, physics::Interface vt+0x2C): body 0's collision (vt+0xAC),
    // then body 1's
    MDF* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x44, 0);
    if (!m) return;
    physics::Entity* e = g_physics_Interface->entityGet(m);
    if (!e) return;
    const u32 n = e->bodyCountGet();
    if (n != 0) e->bodyGet(0)->collisionSet(body0);
    if (1 < n) e->bodyGet(1)->collisionSet(body1);
}

// rabbids::Door's script methods (registration 0x10158460): the state and lock tests the level scripts
// and the area changes ask, the open, the close, the unlock and the locks the sequences run, and the
// scripted break (docs/gpe/doors.md stage 5; docs/gameplay/flow/streaming.md 3, 4).
namespace {
const Door* door(ai::Model* instance) { return dynamic_cast<const Door*>(instance); }

i32 isOpened(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsOpened (0x10151750 -> 0x10156BF0): open (D+0x690 & 4), or its visual not displayed
    // (m_displayVisual, +0x1AC)
    const Door* d = door(instance);
    return d && d->openOrHidden() ? 1 : 0;
}

i32 isOpening(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsOpening (0x10151780 -> 0x10156C20): D+0x690 & 1
    const Door* d = door(instance);
    return d ? i32(d->flags() & Door::kFlagOpening) : 0;
}

i32 isClosed(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsClosed (0x101516C0 -> 0x10156BC0): (D+0x690 >> 3) & 1
    const Door* d = door(instance);
    return d ? i32((d->flags() >> 3) & 1) : 0;
}

i32 isClosing(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsClosing (0x101516F0 -> 0x10156BD0): (D+0x690 >> 1) & 1
    const Door* d = door(instance);
    return d ? i32((d->flags() >> 1) & 1) : 0;
}

i32 openDoor(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_OpenDoor (0x10151630 -> 0x10153B50) {m_playerID, m_ForceAction, m_OpenClockwise}: 0
    auto* d = dynamic_cast<Door*>(instance);
    const reflx::View* v = methodParams(p);
    if (d && v)
        d->scriptOpen(v->i32Field("m_playerID").value_or(0), v->boolField("m_ForceAction").value_or(false),
                      v->i32Field("m_OpenClockwise").value_or(0));

    return 0;
}

i32 closeDoor(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_CloseDoor (0x101515D0 -> 0x10153930) {m_playerID, ...}: the player's slot tested (0x102DBCF0,
    // its result unread), the fast close off (D+0x6A5) and event 7 posted; 0
    auto* d = dynamic_cast<Door*>(instance);
    if (d && methodParams(p)) d->closeFast(false);

    return 0;
}

i32 unlockAll(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_UnlockAll (0x10151690 -> 0x10153CA0): 1
    if (auto* d = dynamic_cast<Door*>(instance)) d->scriptUnlockAll();
    return 1;
}

i32 lock(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_Lock (0x10151600 -> 0x101539F0) {m_LockMode}: 1
    auto* d = dynamic_cast<Door*>(instance);
    if (!d) return 0;
    const reflx::View* v = methodParams(p);
    if (v)
        d->scriptLock(v->i32Field("m_LockMode").value_or(0));
    else
        d->scriptLock(-1);  // (no parameters: the scanner's clear only)

    return 1;
}

i32 realLock(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_RealLock (0x10151660 -> 0x10153C20) {m_LockId}: 1 when the door has that lock
    auto* d = dynamic_cast<Door*>(instance);
    const reflx::View* v = methodParams(p);
    if (!d || !v) return 0;

    return d->scriptRealLock(v->u32Field("m_LockId").value_or(0)) ? 1 : 0;
}

i32 doorBreak(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_Break (0x101515A0 -> 0x101537C0) {m_TimeToBreak}: 0
    auto* d = dynamic_cast<Door*>(instance);
    if (!d) return 0;
    const reflx::View* v = methodParams(p);
    d->scriptBreak(v != nullptr, v ? v->f32Field("m_TimeToBreak").value_or(0.0f) : 0.0f);

    return 0;
}

i32 playerTryToOpen(ai::Model* instance, const reflx::MethodParams*) {
    // Test_PlayerTryToOpen (0x10151810 -> 0x10156CE0 -> 0x10155EF0)
    const Door* d = door(instance);
    return d && d->triedToOpen() ? 1 : 0;
}

i32 isLocked(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsLocked (0x10151720 -> 0x10156BE0 -> 0x10155680)
    const Door* d = door(instance);
    return d && d->locked() ? 1 : 0;
}

i32 isUnlocked(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsUnlocked (0x101517B0 -> 0x10156C30): !0x10155680
    const Door* d = door(instance);
    return d && !d->locked() ? 1 : 0;
}

i32 unlockFailed(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorUnlockFailed (0x101517E0 -> 0x10156C50)
    const Door* d = door(instance);
    return d && d->unlockFailed() ? 1 : 0;
}

// The registration's order (0x10158460), without CallbackPaf and BeforeDestroy_InteractiveTemplate_CB
reflx::Method g_methods[] = {
    {"Exec_OpenDoor", 0, 0, &openDoor},
    {"Exec_CloseDoor", 0, 0, &closeDoor},
    {"Exec_UnlockAll", 0, 0, &unlockAll},
    {"Exec_Lock", 0, 0, &lock},
    {"Exec_RealLock", 0, 0, &realLock},
    {"Test_PlayerTryToOpen", 0, 0, &playerTryToOpen},
    {"Test_DoorIsOpened", 0, 0, &isOpened},
    {"Test_DoorIsOpening", 0, 0, &isOpening},
    {"Test_DoorIsClosed", 0, 0, &isClosed},
    {"Test_DoorIsClosing", 0, 0, &isClosing},
    {"Test_DoorIsLocked", 0, 0, &isLocked},
    {"Test_DoorIsUnlocked", 0, 0, &isUnlocked},
    {"Test_DoorUnlockFailed", 0, 0, &unlockFailed},
    {"Exec_Break", 0, 0, &doorBreak},
};
}  // namespace

void Door::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace Rabbids
