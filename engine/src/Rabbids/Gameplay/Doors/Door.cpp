#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Traversal/Crossable_Gen.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/Loading/LoadingKinds.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Triggers/Trigger.h"

// Door.cpp: the code of rabbids::Door (registered class "rabbids::Door", registration 0x10158460, constructor
// 0x10151840, hash 0xFB973B9B), the door of every room of the game: its reflected fields, the reset / init / start
// of its life, the per-frame update (0x10152090), the use and the open by the player (0x101569C0, 0x10156000), the
// smash, the stuck actors' placement, the locks' tests (0x10155680 ...), the navigation link and the sound-field
// door, and, at the end, the fourteen script methods the level scripts call (registered by 0x10158460, vt+0x28).
// The states' delegates, the scripted lock / break bodies, the zombies' bash and the shake are in DoorStates.cpp;
// the locks themselves (rabbids::DoorBlocker, hash 0x649C41A8) in DoorBlocker.cpp.
// Was: door.cpp (the door's lifecycle, locks, movement), door_methods.cpp (the script methods: the state and lock
// tests, the open / close / unlock / lock and the scripted break).
// Spec: docs/gpe/doors.md (3-9 the class, its states and its motion, 11 the locks and kinds of doors, stage 5 the
// script methods) and docs/gameplay/flow/streaming.md 3, 4 (the streaming objects a door asks for).
// The class's header comment (Door.h) keeps the vtable, state and field addresses.

namespace Rabbids {

namespace {

constexpr f32 kDegToRad = 0.017453292f;  // 0x1031EE38
constexpr f32 kRadToDeg = 57.295776f;    // 0x10321958

// The values of the reflected fields the code reads, by number (docs/gpe/doors.md 3.2)
constexpr i32 kDoorTypeMetal = 1;  // m_DoorType 1 (0 wood, 1 metal, 2 fake)
constexpr i32 kDoorTypeFake = 2;   // m_DoorType 2: the callback is never enabled
constexpr i32 kOpeningTypeRotation = 0;     // m_OpeningType 0
constexpr i32 kOpeningTypeTranslation = 1;  // m_OpeningType 1
constexpr i32 kRotationDirectionBackward = 0;   // m_RotationDirection 0: direction -1
constexpr i32 kRotationDirectionForward = 1;    // m_RotationDirection 1: direction +1
constexpr i32 kInitialStateClosed = 0;          // m_InitialState 0: closed
constexpr i32 kInitialStateOpened = 1;          // m_InitialState 1: opened (direction +1 by default)
constexpr i32 kInitialStateOpenedReversed = 2;  // m_InitialState 2: opened (direction -1 by default)
constexpr int kSpecialDoorFieldCount = 10;  // m_SpecialDoor1..10 (an int: the name's number is an int)
constexpr size_t kDynLoadingObjectCount = 2;  // m_DynLoadingObject's two objects (+0x670 / +0x674)

// The locks' types (m_LockType, docs/gpe/doors.md 11.1; the lock kinds' table)
constexpr i32 kLockPadlock = 3;
constexpr i32 kLockBarricade = 4;
constexpr i32 kLockCommode = 5;
constexpr i32 kLockBar = 6;
constexpr i32 kLockKeyCard = 7;
constexpr i32 kLockCardLock = 8;
constexpr i32 kLockDigicode = 9;
constexpr i32 kLockDrcHack = 10;

// One release bit per lock in the save record and in the locks' mask (0x101BFB20, 0x10155610)
constexpr size_t kLockBitCount = 32;

// The modifier classes asked of the door's object (OBJ_MDFGet / OBJ_MDFGetByID: the component class)
constexpr i64 kModifierVisual = 3;  // the visual (index 0 the door's, ID 10 the padlock)
constexpr i64 kModifierZone = 0x13;  // the zone (+0x564)
constexpr i64 kModifierCob = 0x14;  // the collision object, "the COB"
constexpr i64 kModifierDyn = 0x15;  // a puppet's DYN
constexpr i64 kModifierMotion = 0x44;  // MOTION: the door's bodies
constexpr i64 kModifierAi = 0x45;  // the AI modifiers (rabbids classes on the object)
constexpr i64 kModifierMotion81 = 0x51;  // [I] a class-81 modifier (no door has one)
constexpr i64 kPadlockVisualId = 10;  // the padlock's visual ID (0x10157F80)
constexpr i64 kSoundNavigationAiId = 6;  // the AI modifier of ID 6: the sound navigation (Crossable_Gen)

// The sounds of the door's kit (Entity::sounds_.playItem)
constexpr i32 kItemBashOpen = 3;  // a smash without a hit (0x10156930)
constexpr i32 kItemBashHit = 4;  // a smash with a hit
constexpr i32 kItemHandleShake = 10;  // Handle_Shake: the refusals' rattle (0x101567B0, 0x101569C0)
constexpr i64 kNoFlags = i64(0xFFFFFFFFu);  // the helper's play flags (0x1003A180's -1, 0)

// The navigation link's and the sound navigation's types (Crossable_Gen, 0x10156DF0) and its flags
constexpr i32 kCrossableTypeOpen = 1;  // open: the navigation passes (also the sound navigation's)
constexpr i32 kCrossableTypeShut = 0x200;  // closed, and the Crossable_Gen's type the init sets (+0x30)
constexpr u16 kNavFlagOpen = 1;  // [I] untraced: the link's flags while the door's open flag is set
constexpr u16 kNavFlagClosed = 2;  // [I] untraced: the link's flags while it isn't
constexpr u16 kNavFlagBreaking = 4;  // [I] untraced: added while the zombies hold off (+0x688)

// The interaction values forced on the callback and the locks' callbacks (0x101574C0; docs/gpe/doors.md 7.1)
constexpr f32 kPromptAllowedAngle = 30.0f;  // the angle the door must be in sight within (deg)
constexpr f32 kPromptRange = 2.5f;  // m
constexpr f32 kPromptX = 0.6f;  // the callback's local position (0.6, 0, 1.4)
constexpr f32 kPromptZ = 1.4f;
constexpr f32 kPromptZoneLowX = -0.6f;  // the zone (-0.6, 0, -0.3)..(0.6, 0, 0.5)
constexpr f32 kPromptZoneLowZ = -0.3f;
constexpr f32 kPromptZoneHighX = 0.6f;
constexpr f32 kPromptZoneHighZ = 0.5f;
constexpr i32 kBarricadeRenderParameter = 0x203;  // DOF_Barricade's render parameter (L+0x25C)
constexpr f32 kAllRoundAngle = 360.0f;  // the allowed angle while a moving or open door's prompt is shown

// The door's flags that the reset treats apart (D+0x690; the named ones are Door::Flag)
constexpr u32 kFlagUntraced0x800 = 0x800u;  // [I] untraced: cleared at reset (0x10157F80); nothing here sets it
constexpr u32 kResetAutoOpenTestMask = 0xFFFFFC7Cu;  // 0x10157F80: the flags whose bits <<8 give kFlagAutoOpen's
constexpr u32 kResetFlagsKept = 0xFFFFCC5Cu;  // 0x10157F80: the flags a reset keeps

// Timings and distances
constexpr u32 kFullUpdateAfterUpdates = 5;  // 0x10152090: within the distance only after the 6th update
constexpr f32 kNearPlayerDistanceSquared = 100.0f;  // 0x10152090: 10 m from player 0
constexpr f32 kZombiesHeldOffTime = 10.0f;  // s: the zombies' hold-off timer (+0x688)
constexpr f32 kLockedOtherSideTextTime = 1.5f;  // s: m_Text_LockedOtherSide (0x101567B0)
constexpr f32 kFieldProbeHeight = 0.5f;  // m: the sound-field bind's probe above the door (0x10156F50)
constexpr f32 kStreamingSideEpsilon = 0.0001f;  // 0x10156820: the side test's threshold
constexpr f32 kLockSideMargin = 0.1f;  // 0x101529D0, 0x10155760: the lock's side test at the door

// The bash's noise stimulus (0x10156930 -> 0x10295490)
constexpr f32 kBashNoiseLife = 5.0f;
constexpr f32 kBashNoiseRadius = 20.0f;
constexpr f32 kBashNoisePathRadius = 20.0f;
constexpr i32 kBashNoisePriority = 2;
constexpr u32 kBashNoiseType = 0x10;  // the stimulus type (docs/gpe/doors.md 6.1)

// The stuck actors' search (0x10152730): the filters queued for the zone query, how many objects at most, the
// puppets' body zone, the DYN's "ran out of iterations" flag, the offsets of the placement
constexpr i64 kFilterModifierClass = 0x10001;  // [I] untraced: SCR_AddFilter's kind that takes a modifier class
constexpr i64 kFilterModifierId = 0x90001;  // [I] untraced: SCR_AddFilter's kind that takes a modifier ID
constexpr i64 kBodyZoneId = 0xD;  // the puppets' body zone (Puppet_HM_First_1.zde), ID 13
constexpr i64 kStuckSearchMax = 8;  // ZDE_OverlapSnPBvBvGetAllObj's maximum
constexpr i64 kDynIterationsRanOut = 0x10000000;  // the DYN flags' bit: its last apply ran out of iterations
constexpr f32 kUnstickAlongLeaf = 0.6f;  // m along the leaf (X) (0x1031E214)
constexpr f32 kUnstickOutOfSight = 0.8f;  // m out on the puppet's side of the sight (0x1031AFE0)

// The digicode's number: drawn once in [0, kDigicodeRange) (0x101BDFA0)
constexpr i64 kDigicodeRange = 10000;

// The players list (DAT_103952F4, the PlayerManager): player 0 when its slot is active (0x102DBCF0,
// +0x10C4 / +0x10C8)
Player* player0() {
    PlayerManager* playerManager = PlayerManager::instance();
    return playerManager ? playerManager->slot(0) : nullptr;
}

// 0x1019A150: a player's actor's position (its object's vt+0x18). [I] The DLL dereferences the
// player without a test; without one, zero (the null vector DAT_1039A3B0 it returns for an actor-less
// player).
Gear::Vec3 playerPosition(const Player* player) {
    return player && player->actor && player->actor->object ? player->actor->object->posGet() : Gear::Vec3{};
}

// 0x10151390 / 0x101514D0 / 0x1001B0F0: the first AI instance on the object of a class (OBJ_MDFGet
// 0x45, ai::EngineInterface vt+0x2C, the class registrator's test vt+0x2C, which dereferences every
// instance: each AI modifier on a door has one, docs/gpe/doors.md 12)
template <class T>
T* aiOf(OBJ* object) {
    return instanceOf<T>(object);
}

// 0x103013A0: v projected on n's direction: n̂ = n / |n| (zero for a null n), n̂ · (v · n̂)
Gear::Vec3 projectOn(Gear::Vec3 vector, Gear::Vec3 normal) {
    const f32 normalLength = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    Gear::Vec3 unit{};
    if (normalLength != 0.0f) {
        const f32 inverseLength = 1.0f / normalLength;
        unit = {normal.x * inverseLength, normal.y * inverseLength, normal.z * inverseLength};
    }

    const f32 along = vector.y * unit.y + vector.x * unit.x + vector.z * unit.z;
    return {unit.x * along, unit.y * along, unit.z * along};
}

// The side tests of a lock against its visual (0x101529D0, 0x10155760), for a viewer at `viewer`:
// with the visual away from the door, the dot of the door-to-visual and door-to-viewer vectors
// projected on the door's sight; with the visual at the door (within 1e-7), the viewer-to-visual
// direction against the visual's own sight. Returns that value and which case it was.
f32 sideDot(const Gear::Vec3& door, const Gear::Vec3& doorSight, OBJ* blocker, const Gear::Vec3& viewer, bool& atDoor) {
    const Gear::Vec3 blockerPosition = blocker->posGet();
    const Gear::Vec3 toBlocker{blockerPosition.x - door.x, blockerPosition.y - door.y, blockerPosition.z - door.z};
    atDoor = !(1e-07f < std::fabs(toBlocker.x) || 1e-07f < std::fabs(toBlocker.y) || 1e-07f < std::fabs(toBlocker.z));
    if (!atDoor) {
        const Gear::Vec3 toViewer{viewer.x - door.x, viewer.y - door.y, viewer.z - door.z};
        const Gear::Vec3 blockerAlongSight = projectOn(toBlocker, doorSight);
        const Gear::Vec3 viewerAlongSight = projectOn(toViewer, doorSight);

        return blockerAlongSight.x * viewerAlongSight.x + blockerAlongSight.y * viewerAlongSight.y +
               blockerAlongSight.z * viewerAlongSight.z;
    }

    const Gear::Vec3 viewerToBlocker{blockerPosition.x - viewer.x, blockerPosition.y - viewer.y,
                                     blockerPosition.z - viewer.z};
    const f32 inverseLength =
        1.0f / std::sqrt(viewerToBlocker.y * viewerToBlocker.y + viewerToBlocker.x * viewerToBlocker.x +
                         viewerToBlocker.z * viewerToBlocker.z);
    const Gear::Vec3 blockerSight = blocker->sightGet();
    const f32 dotXY =
        blockerSight.y * (viewerToBlocker.y * inverseLength) + (viewerToBlocker.x * inverseLength) * blockerSight.x;

    return dotXY + blockerSight.z * (viewerToBlocker.z * inverseLength);
}

}  // namespace

void Door::saveRecord() {
    // 0x101BFB20 -> 0x10156B20: state, one release bit per blocker, digicode number.
    if (!object) return;

    if (Universe* universe = Universe::instance()) {
        SaveManager::DoorRecord record;
        record.state = m_InitialState;
        for (size_t i = 0; i < m_Locks.size() && i < kLockBitCount; i++) {
            if (m_Locks[i].saveUnlocked()) record.unlockedBlockers |= 1u << i;
            if (m_Locks[i].type() == kLockDigicode) record.digicodeUnlockNumber = m_Locks[i].digicodeUnlockNumber();
        }

        universe->saves().doorWrite(object->saveKeyGet(), record);
    }
}

Door::Door(const reflx::View& values) : Entity(values, kClassName) {
    // 0x10151840, the fields as 0x10158460 registers them over rabbids_Door.rflxi's defaults
    Tuning tuning(values, kClassName);
    m_DoorType = tuning.readInt("m_DoorType");
    m_displayVisual = tuning.readBool("m_displayVisual");
    m_OpeningType = tuning.readInt("m_OpeningType");
    m_RotationDirection = tuning.readInt("m_RotationDirection");
    m_InitialState = tuning.readInt("m_InitialState");
    m_AutoOpening = tuning.readBool("m_AutoOpening");
    m_NeededTriggers = values.arraySize("m_NeededTriggers");
    m_LogicalConnector = tuning.readInt("m_LogicalConnector");
    for (size_t i = 0; i < kDynLoadingObjectCount; i++) {
        m_DynLoadingObject[i] = values.keyElement("m_DynLoadingObject", i).value_or(0);
    }

    forceInteractionParams_ = tuning.readBool("m_ForceInteractionParams");
    for (int i = 0; i < kSpecialDoorFieldCount; i++) {
        m_SpecialDoor1[size_t(i)] = tuning.readBool(("m_SpecialDoor" + std::to_string(i + 1)).c_str());
    }

    m_RotationType = tuning.readInt("m_RotationType");
    m_RotationTime = tuning.readFloat("m_RotationTime");
    m_CurveSpeed = curveGet(tuning.readKey("m_CurveSpeed"));
    m_CurveSpeed_RotationClose = curveGet(tuning.readKey("m_CurveSpeed_RotationClose"));
    m_RotationAngle = tuning.readFloat("m_RotationAngle");
    m_TranslateCurveSpeed = curveGet(tuning.readKey("m_TranslateCurveSpeed"));
    m_TranslateDirection = tuning.readInt("m_TranslateDirection");

    m_TranslateMove = tuning.readFloat("m_TranslateMove");
    m_SmashDelay = tuning.readFloat("m_SmashDelay");
    smashRotationType_ = tuning.readInt("m_SmashRotationType");
    smashRotationTime_ = tuning.readFloat("m_SmashRotationTime");
    m_SmashCurveSpeed = curveGet(tuning.readKey("m_SmashCurveSpeed"));
    smashDestroy_ = tuning.readBool("m_SmashDestroy");
    m_Shake_Slight = curveGet(tuning.readKey("m_Shake_Slight"));
    m_Shake_Heavy = curveGet(tuning.readKey("m_Shake_Heavy"));
    breaking1_ = tuning.readFloat("m_breaking1PartTime");
    breaking2_ = tuning.readFloat("m_breaking2PartTime");
    damageToPlayer_ = tuning.readFloat("m_damageToPlayerOnZombiSmashing");
    m_OpenCloseCallback = std::make_unique<InteractiveCallback>(values.structField("m_OpenCloseCallback"));
    textOpen_ = StringStruct(values, "m_Text_Open");
    textClose_ = StringStruct(values, "m_Text_Close");
    textLockedOtherSide_ = StringStruct(values, "m_Text_LockedOtherSide");
    for (size_t i = 0, count = values.arraySize("m_Locks"); i < count; i++) {
        m_Locks.emplace_back(values.element("m_Locks", i));
    }

    m_NavlinkOffset = tuning.readVec3("m_NavlinkOffset");
    navlinkHeavyDoorDelay_ = tuning.readFloat("m_NavlinkHeavyDoorDelay");
    m_Audio_CrossableType = tuning.readInt("m_Audio_CrossableType");
    m_IsDoorImpactSoundBind = tuning.readBool("m_IsDoorImpactSoundBind");
    m_ForceFullUpdate = tuning.readBool("m_ForceFullUpdate");

    // The constructor's run-time state
    flags_ = kFlagFieldDoorUnknown;  // +0x690 = 0x8000
    machineBuild();  // 0x10152FA0
}

Door::~Door() {
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->doorRemove(this);
}

i32 Door::lockedMask() const { return locksOnMask(); }

void Door::machineBuild() {
    // 0x10152FA0: the states (0x10013CF0 the root, 0x10013D80 the others: id, parent, enter, exit,
    // update) and the transitions (0x10013F00: from, to, event, guard), in this order
    StateMachine& machine = machine_;
    machine.stateAdd(kRoot, -1);
    machine.stateAdd(kInit, kRoot);
    machine.transitionAdd(kInit, kClosed, kIsClosed);
    machine.transitionAdd(kInit, kOpened, kIsOpened);
    machine.stateAdd(
        kClosed, kRoot, [this](f32) { closedEnter(); }, [this](f32) { closedExit(); },
        [this](f32 dt) { closedUpdate(dt); });
    machine.transitionAdd(kClosed, kDestroyed, kDestroy, [this] { return gateOk(); });
    machine.stateAdd(kClosedIdle, kClosed, {}, {}, [](f32) {});  // 0x1019F8A0: nothing
    machine.transitionAdd(kClosedIdle, kOpening, kOpen, [this] { return gateOk(); });
    machine.transitionAdd(kClosedIdle, kWaitLoading, kOpen);
    machine.stateAdd(
        kWaitLoading, kClosed, {}, [this](f32) { waitLoadingExit(); }, [this](f32) { waitLoadingUpdate(); });
    machine.transitionAdd(kWaitLoading, kOpening, kTick, [this] { return gateOk(); });
    machine.transitionAdd(kWaitLoading, kClosedIdle, kTick, [this] { return waitDone(); });

    machine.stateAdd(kMoving, kRoot, [this](f32) { movingEnter(); }, [this](f32) { movingExit(); });
    machine.transitionAdd(kMoving, kClosed, kIsClosed);
    machine.transitionAdd(kMoving, kOpened, kIsOpened);
    machine.stateAdd(
        kOpening, kMoving, [this](f32) { openingEnter(); }, [this](f32) { openingExit(); },
        [this](f32 dt) { openingUpdate(dt); });
    machine.transitionAdd(kOpening, kClosing, kClose);
    machine.transitionAdd(kOpening, kClosing, kTick, [this] { return streamingClose(); });
    machine.stateAdd(
        kClosing, kMoving, [this](f32) { closingEnter(); }, [this](f32) { closingExit(); },
        [this](f32 dt) { closingUpdate(dt); });
    machine.transitionAdd(kClosing, kOpening, kOpen);
    machine.stateAdd(kOpened, kRoot, [this](f32) { openedEnter(); }, [this](f32) { openedExit(); });
    machine.transitionAdd(kOpened, kClosing, kClose);
    machine.transitionAdd(kOpened, kClosing, kTick, [this] { return streamingClose(); });
    machine.stateAdd(kDestroyed, kRoot, [this](f32) { destroyedEnter(); });
}

void Door::reset() {
    // 0x10157F80
    Entity::reset();  // 0x1025CE00
    machine_.reset();  // 0x100147A0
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
    flags_ &= ~kFlagUntraced0x800;
    damageTimerOn_ = false;
    updates_ = 0;

    // (+0x668, the broken door's template: none)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The padlock (visual ID 10), rendered while a padlock lock is active
    padlock_ = ai.OBJ_MDFGetByID(object, kModifierVisual, kPadlockVisualId);
    if (padlock_) ai.MDF_ControlRenderSet(padlock_, lockActiveOfType(kLockPadlock) ? 1 : 0);

    motion81_ = ai.OBJ_MDFGet(object, kModifierMotion81, 0);
    zone_ = ai.OBJ_MDFGet(object, kModifierZone, 0);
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
    if (MDF* soundNavigation = ai.OBJ_MDFGetByID(object, kModifierAi, kSoundNavigationAiId)) {
        soundNav_ = dynamic_cast<Crossable_Gen*>(
            g_ai_EngineInterface->modelGet(soundNavigation));  // [I] C++'s class test (T11)
        m_Audio_CrossableType = kCrossableTypeShut;
    } else {
        m_Audio_CrossableType = kCrossableTypeOpen;
    }

    damage_ = damagePrev_ = damageExtra_ = 0;

    // The two open sights (rotations only): the initial sight turned by ±m_RotationAngle about the axis
    if (m_OpeningType == kOpeningTypeRotation) {
        openSightPlus_ = rotateCW(initSight_, m_RotationAngle * kDegToRad, axis_);
        openSightMinus_ = rotateCW(initSight_, m_RotationAngle * -kDegToRad, axis_);
    }

    positionCopy_ = initPosition_;
    smashTimer_ = m_SmashDelay;
    hitEnemies_ = false;
    shaking_ = false;

    // flags = (~((f & 0xFFFFFC7C) << 8) & 0x1000) | (f & 0xFFFFCC5C) | 0x400
    flags_ = (~((flags_ & kResetAutoOpenTestMask) << 8) & kFlagAutoOpen) | (flags_ & kResetFlagsKept) | kFlagLate;
    // CallbackPaf on the object's modifier of rank 0 (0x100106E0): [I] the hits it reports (zombies)
    // aren't implemented, not hooked
}

// 0x101574C0: the callback and the locks set up, the saved state read, the gates found, the navigation link placed
// and the machine started, in the DLL's order. The steps below are its paragraphs, called in that order.
void Door::init() {
    // 0x101574C0
    Entity::init();  // 0x1025CAA0
    InteractiveCallback& openCloseCallback = *m_OpenCloseCallback;
    if (forceInteractionParams_) interactionValuesForce();

    openCloseCallback.objectSet(object, modifier);  // +0x298 = +0x20, 0x1015E270
    openCloseCallback.coopTagSet(0);                 // ours: the door's own callback, which a guest's use forwards
    openCloseCallback.reset();  // vt+0x10 (0x1015E440)
    openCloseCallback.endsAtUseSet(true);  // +0x3D8 (cb+0x160)
    openCloseCallback.activationSet([this] { use(); });  // cb+0x198: 0x101569C0
    openCloseCallback.beginCheckSet([this](Player* player) { return beginCheck(player); });  // cb+0x188: 0x101567B0
    savedAllowedAngle_ = openCloseCallback.allowedAngle();  // vt+0x84
    if (m_DoorType == kDoorTypeFake) openCloseCallback.enable(false);  // a fake door: never enabled
    callbackEnable();  // 0x10156D40
    for (DoorBlocker& lock : m_Locks) {
        lock.objectSet(object);  // +0x3D8 (0x1000B810)
        lock.init(modifier);  // vt+0x10 (0x1016E250)
    }

    savedStateRestore();
    barricadeRuleApply();
    gatesFind();
    navigationLinkPlace();
    machineStart();
    locksMask_ = locksOnMask();
    minimapFloorsFrame_ = -1;  // +0x6AC
    minimapFloor_ = -1;  // +0x6B0
}

void Door::interactionValuesForce() {
    // 0x101574C0, m_ForceInteractionParams: the callback's and the locks' interaction values forced (the locks' but
    // the commodes')
    InteractiveCallback& openCloseCallback = *m_OpenCloseCallback;
    openCloseCallback.localPositionSet({kPromptX, 0.0f, kPromptZ});
    openCloseCallback.allowedAngleSet(kPromptAllowedAngle);
    openCloseCallback.rangeSet(kPromptRange);
    openCloseCallback.globalPositionSet({});
    openCloseCallback.zoneSet({kPromptZoneLowX, 0.0f, kPromptZoneLowZ}, {kPromptZoneHighX, 0.0f, kPromptZoneHighZ});

    // The locks' callbacks but the commodes' the same; a bar's or a barricade's with the camera's
    // default mode 0 also its mode −1 (L+0x174) and DOF_Barricade's render parameter (0x203,
    // L+0x25C)
    for (DoorBlocker& lock : m_Locks) {
        if (lock.type() == kLockCommode) continue;

        InteractiveCallback& lockCallback = lock.callback();
        lockCallback.allowedAngleSet(kPromptAllowedAngle);
        lockCallback.rangeSet(kPromptRange);
        lockCallback.localPositionSet({kPromptX, 0.0f, kPromptZ});
        lockCallback.globalPositionSet({});
        lockCallback.zoneSet({kPromptZoneLowX, 0.0f, kPromptZoneLowZ}, {kPromptZoneHighX, 0.0f, kPromptZoneHighZ});
        if ((lock.type() == kLockBar || lock.type() == kLockBarricade) && lockCallback.camera().modeDefault == 0) {
            lockCallback.cameraModeSet(-1);
            lockCallback.renderParamIdSet(kBarricadeRenderParameter);
        }
    }
}

void Door::savedStateRestore() {
    // 0x101BDFA0 -> 0x10156330: the state, release bits and the digicode's number.
    bool savedCode = false;
    if (object) {
        if (Universe* universe = Universe::instance()) {
            if (auto record = universe->saves().doorRead(object->saveKeyGet())) {
                savedCode = record->digicodeUnlockNumber >= 0;
                m_InitialState = record->state;
                for (size_t i = 0; i < m_Locks.size() && i < kLockBitCount; i++) {
                    m_Locks[i].saveUnlockedRestore((record->unlockedBlockers & (1u << i)) != 0);
                    if (m_Locks[i].type() == kLockDigicode) {
                        m_Locks[i].digicodeUnlockNumberSet(record->digicodeUnlockNumber);
                    }
                }
            }
        }
    }

    // 0x101BDFA0: without a saved nonnegative code, draw once for every door, including
    // doors without a keypad. Share that number among its negative type-9 blockers and save it.
    if (!savedCode) {
        const i32 code = i32(g_AIFunctionTable->MTH_IntRand(0, kDigicodeRange));
        bool assigned = false;
        for (DoorBlocker& lock : m_Locks) {
            if (lock.type() == kLockDigicode && lock.digicodeUnlockNumber() < 0) {
                lock.digicodeUnlockNumberSet(code);
                assigned = true;
            }
        }

        if (assigned) saveRecord();
    }
}

void Door::barricadeRuleApply() {
    // The barricade rule: with two or more barricade slots (type 4), or an active key card, card
    // lock, digicode, hack or padlock (types 7, 8, 9, 10, 3), every barricade slot is enabled when
    // none of those is active (and then usable more than once). The call to 0x1016CFE0 in the
    // count's loop has its result dropped, so every barricade slot counts, active or not
    // (docs/known-bugs.md #36).
    u32 barricades = 0;
    for (const DoorBlocker& lock : m_Locks) {
        if (lock.type() == kLockBarricade) barricades++;
    }

    auto noneActive = [&](i32 type) {
        for (const DoorBlocker& lock : m_Locks) {
            if (lock.type() == type && lock.active()) return false;
        }

        return true;
    };

    const bool noPadlock = noneActive(kLockPadlock);
    const bool noKeyCard = noneActive(kLockKeyCard);
    const bool noCardLock = noneActive(kLockCardLock);
    const bool noDigicode = noneActive(kLockDigicode);
    const bool noHack = noneActive(kLockDrcHack);
    const bool free = noPadlock && noKeyCard && noCardLock && noDigicode && noHack;

    if (1 < barricades || !free) {
        for (DoorBlocker& lock : m_Locks) {
            if (lock.type() != kLockBarricade) continue;

            lock.enableSet(free ? 1 : 0);
            if (free) lock.useOneTimeSet(false);
        }
    }
}

void Door::gatesFind() {
    // The gates: a rabbids::SynchroLoading AI on the door (0x101514D0: flag 0x4000); the streaming
    // objects, each m_DynLoadingObject's object's rabbids::DynLoading (0x10151430: +0x670 / +0x674),
    // any of which makes a streaming door (+0x66C); the special doors 1 and 2 (+0x678)
    flags_ = aiOf<SynchroLoading>(object) ? (flags_ | kFlagSynchro) : (flags_ & ~kFlagSynchro);
    for (size_t i = 0; i < kDynLoadingObjectCount; i++) {
        // (the reference's object: +8 > 0, +4)
        OBJ* streamingOwner =
            m_DynLoadingObject[i] ? g_ai_EngineInterface->levelObjectGet(m_DynLoadingObject[i]) : nullptr;
        if (!streamingOwner) continue;

        dynLoadingObjects_[i] = aiOf<DynLoading>(streamingOwner);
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
        m_InitialState = kInitialStateClosed;
    }
}

void Door::navigationLinkPlace() {
    // The navigation link placed at m_NavlinkOffset through the object, with its initial sight
    if (navlink_ || soundNav_) {
        Gear::Vec3 offset;
        g_AIFunctionTable->OBJ_VecLocalToGlobal(object, &m_NavlinkOffset, &offset);
        const Gear::Vec3 at{offset.x + initPosition_.x, initPosition_.y + offset.y, initPosition_.z + offset.z};
        if (navlink_) {
            navlink_->typeStore(kCrossableTypeShut);  // +0x30 = 0x200 directly
            navlink_->placeSet(at, initSight_);
            navDelay_ = 0;
            navigationUpdate(0);
        }

        if (soundNav_) soundNav_->placeSet(at, initSight_);
    }
}

void Door::machineStart() {
    if (motion81_) g_AIFunctionTable->MDF_ControlApplySet(motion81_, 1);

    // The MOTION bodies: the kinematic body on, the door zone off
    bodiesSet(true, false);

    // The machine started, and the first event: closed (10), or opened (9) at once
    machine_.start();  // 0x10014660
    i32 event = -1;
    if (m_InitialState == kInitialStateClosed) {
        event = kIsClosed;
    } else if (m_InitialState == kInitialStateOpened || m_InitialState == kInitialStateOpenedReversed) {
        if (m_OpeningType == kOpeningTypeRotation) {
            // The direction: m_RotationDirection's when it says one, else by the initial state (2 turns
            // it back). Kept as the nested ternary: the if chain compiles to other instructions (a branch
            // and a compare of the result instead of the select).
            direction_ = m_RotationDirection == kRotationDirectionBackward  ? -1.0f
                         : m_RotationDirection == kRotationDirectionForward ? 1.0f
                         : m_InitialState == kInitialStateOpenedReversed    ? -1.0f
                                                                            : 1.0f;

            const Gear::Vec3 sight = direction_ < 0.0f ? openSightMinus_ : openSightPlus_;
            object->sightBankingSet(&sight, &axis_);  // vt+0x30
        } else if (m_OpeningType == kOpeningTypeTranslation) {
            const Gear::Vec3 direction = translateDirection();
            const Gear::Vec3 move{direction.x * m_TranslateMove, direction.y * m_TranslateMove,
                                  direction.z * m_TranslateMove};
            const Gear::Vec3 position = object->posGet();
            const Gear::Vec3 to{move.x + position.x, position.y + move.y, position.z + move.z};

            object->posSet(&to);  // vt+0x1C
        }

        event = kIsOpened;
    }

    if (event >= 0) machine_.dispatch(event);  // 0x100144F0
}

bool Door::minimapFloorShown() {
    // 0x10155D00: with the players list, the minimap's floor of its place (0x102DAE30), looked up
    // again when none is kept or the floors changed since (the list's +0x11A0); none: false. Its floor
    // plan's mb_Visible
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return false;

    if (minimapFloorsFrame_ == -1 || minimapFloor_ == -1 ||
        u32(minimapFloorsFrame_) != playerManager->minimapFloorsFrame()) {
        u32 index = 0;
        if (!playerManager->minimapFloorOf(object->posGet(), &index)) {  // vt+0x18
            minimapFloor_ = -1;
            return false;
        }

        minimapFloor_ = i32(index);
        minimapFloorsFrame_ = i32(playerManager->minimapFloorsFrame());
    }

    const std::vector<PlayerManager::MinimapFloor>& floors = playerManager->minimapFloors();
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
    const Gear::Vec3 position = object->posGet();
    const Gear::Vec3 playerPos = playerPosition(player0());
    bool nearPlayer = true;

    if (!m_ForceFullUpdate && kFullUpdateAfterUpdates < updates_) {
        const f32 dx = position.x - playerPos.x, dy = position.y - playerPos.y, dz = position.z - playerPos.z;
        nearPlayer = dy * dy + dx * dx + dz * dz < kNearPlayerDistanceSquared;
    }

    updates_++;
    triedToOpen_ = triedToOpen_ < 2 ? 0 : triedToOpen_ - 1;
    const i32 mask = locksOnMask();
    const bool locksChanged = locksMask_ != mask;
    locksMask_ = mask;

    // 0x10152090 -> 0x101BFB20: lock changes always write, including streaming doors.
    // +0x680 gates open/closed state changes only (DoorStates.cpp).
    if (locksChanged) saveRecord();

    if (nearPlayer) {
        m_OpenCloseCallback->callbackUpdate(dt);  // cb vt+0x48 (0x1015D790)

        // The commode's and the bar's side (0x101529D0), for the barricades' prompt
        bool commodeHere = false;
        bool barHere = false;
        for (DoorBlocker& lock : m_Locks) {
            if (commodeHere) break;
            if (!(lock.active() && lock.on())) continue;

            if (lock.type() == kLockCommode) {
                commodeHere = lockSideHere(lock);
            } else if (lock.type() == kLockBar) {
                barHere = lockSideHere(lock);
            }
        }

        // Each lock's update (vt+0x48, 0x1016C0C0) and whether its prompt is offered:
        // active and not used up; a commode's
        // also while on; the others only while the door is closed, a barricade's not with a commode
        // or a bar on this side
        bool commodeOn = false;
        for (DoorBlocker& lock : m_Locks) {
            lock.update(dt);
            bool offered = lock.active() && !(lock.useOneTime() && lock.usedOnce());
            if (lock.type() == kLockCommode) {
                if (lock.active()) commodeOn = commodeOn || lock.on();
            } else {
                offered = offered && (flags_ & kFlagClosed) != 0;
                if (lock.type() == kLockBarricade) offered = offered && !barHere && !commodeHere;
            }

            lock.offeredSet(offered);
        }

        // The navigation link one-way while a commode holds the door (0x1014C760: its
        // m_NavLink_IsUniDirectional)
        if (navlink_) navlink_->uniDirectionalSet(commodeOn);

        // Ours (co-op, coop.md 12.57, [I]): a shelf that came in front of a door another player opened during its pull (the pull's
        // start closes only a door open then) closes it fast, as that start does; alone it can't be: the host's, which owns the doors
        if (commodeOn && state_ == kOpened && CoopLink::active() && !CoopLink::guest()) closeFast(true);
    }

    machine_.tick(dt);  // 0x10014800

    // Unless broken: visual 0 rendered by m_displayVisual, the COB applied unless hidden and unlocked
    if (!(flags_ & kFlagBroken)) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        MDF* cob = ai.OBJ_MDFGet(object, kModifierCob, 0);
        MDF* visual = ai.OBJ_MDFGet(object, kModifierVisual, 0);
        const bool apply = m_displayVisual || locked();

        if (visual) ai.MDF_ControlRenderSet(visual, m_displayVisual ? 1 : 0);
        if (cob) ai.MDF_ControlApplySet(cob, apply ? 1 : 0);
    }

    navigationUpdate(dt);
    fieldDoorUpdate(!m_IsDoorImpactSoundBind || (flags_ & (kFlagOpening | kFlagOpen)) != 0);

    // In the players list's doors (DAT_103952F4 +0x1118) once (0x20); the damage bookkeeping
    if (!(flags_ & kFlagListed)) {
        if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->doorAdd(this);
        flags_ |= kFlagListed;
    }

    const f32 previousDamage = damagePrev_;
    damagePrev_ = damage_;
    flags_ = previousDamage != damage_ ? (flags_ | kFlagDamageChanged) : (flags_ & ~kFlagDamageChanged);
    if (damageTimerOn_) {
        damageTimer_ = damageTimer_ + dt;
        if (kZombiesHeldOffTime < damageTimer_) {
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
    for (DoorBlocker& lock : m_Locks) lock.lateUpdate();
    flags_ |= kFlagLate;
    CoopLink::doorUpdate(*this);  // ours: a session's door states (the host names them, the guests follow)
}

DoorBlocker* Door::commode() {
    // 0x100DF3C0
    for (DoorBlocker& lock : m_Locks) {
        if (lock.type() == kLockCommode) return &lock;
    }

    return nullptr;
}

void Door::callbackEnable() {
    // 0x10156D40 (the position and sight it keeps, +0x4A0 / +0x494, are the callback's +0x228 /
    // +0x21C's neighbours; nothing here reads them)
    if (m_DoorType != kDoorTypeFake) {
        m_OpenCloseCallback->enable((flags_ & kFlagIdle) != 0 && !lockPromptHere() && !hackArmed() && !pulled());
    }

    if (specialGameState()) m_OpenCloseCallback->promptShow(false);
}

void Door::closeFast(bool fast) {
    // 0x10155FE0
    // Ours (co-op, coop.md 12.57): a guest's door is the host's, which closes it (a shelf pulled in front of it on the guest)
    if (CoopLink::doorCloseForward(*this, fast)) return;
    fastClose_ = fast;
    machine_.post(kClose);  // 0x100144C0
}

bool Door::beginCheck(Player* player) {
    // 0x101567B0: a lock on the other side refuses, with m_Text_LockedOtherSide for 1.5 s to the
    // player (the callback's user set for it, then cleared) and the handle's rattle (item 10)
    triedToOpen_ = 2;
    CoopLink::doorTried(object);  // ours: every machine's copy is tried (coop.md 12.66)
    if (lockedOtherSide()) {
        m_OpenCloseCallback->userSet(player);
        m_OpenCloseCallback->timedTextShow(textLockedOtherSide_, kLockedOtherSideTextTime);
        m_OpenCloseCallback->userSet(nullptr);
        sharedSoundPlay(kItemHandleShake, false);

        return false;
    }

    return true;
}

void Door::use() {
    // 0x101569C0 (the callback's activation)
    if (!(flags_ & kFlagIdle) || !triggersOk()) {
        sharedSoundPlay(kItemHandleShake, false);  // Handle_Shake
        return;
    }

    Player* opener = m_OpenCloseCallback->user();  // cb+0xA8
    if (state_ == kClosed) {
        if (machine_.currentIs(kWaitLoading)) return;  // 0x10013B30(8)

        // Running into it (behaviour 0x2D, the run) bashes a door that isn't metal open
        if (opener && opener->actor && opener->actor->isRunning(kBehaviourRun) && m_DoorType != kDoorTypeMetal) {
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
    if (CoopLink::guest() && !CoopLink::replaying())
        return;  // ours: a guest's doors move as the host's do (CoopWorld); a script's replay opens it
    if (specialGameState()) return;
    if (!force && locked()) return;

    // The remote opener does not run PlayableActor::landing on this machine.
    // Keep the door ticking outside the local sectors without enabling a
    // SynchroLoading modifier that the mission intentionally switched off.
    if (CoopLink::active() && (streaming_ || (flags_ & kFlagSynchro))) {
        constexpr i64 kControlIgnoreSectors = 0x40000;
        g_AIFunctionTable->OBJ_ControlSet(object, kControlIgnoreSectors, 0);
    }

    flags_ = sound ? (flags_ | kFlagStartSound) : (flags_ & ~kFlagStartSound);
    i32 mode = m_RotationDirection;
    if (0 < direction) mode = direction != 1 ? kRotationDirectionForward : kRotationDirectionBackward;

    if (mode == kRotationDirectionBackward) {
        direction_ = -1.0f;
    } else if (mode == kRotationDirectionForward) {
        direction_ = 1.0f;
    } else if (opener) {
        // Away from the opener: (door − opener) · the sight; ≥ 0 → −1
        const Gear::Vec3 sight = object->sightGet();
        const Gear::Vec3 openerPosition = playerPosition(opener);
        const Gear::Vec3 position = object->posGet();
        const f32 awayDot = (position.x - openerPosition.x) * sight.x + (position.y - openerPosition.y) * sight.y +
                            (position.z - openerPosition.z) * sight.z;

        direction_ = 0.0f > awayDot ? 1.0f : -1.0f;
    } else {
        // No opener: away from a stored position (a zombie's, +0x64C, 0x10050230), which is then
        // cleared, each barricade (lock type 4) burst while the door's locked (0x10155680,
        // 0x1016D010) and its use cancelled (cb+0xA3); while it's null, from player 0 (0x102DB660)
        const Gear::Vec3 zero{};
        if (storedOpener_.x != zero.x || storedOpener_.y != zero.y || storedOpener_.z != zero.z) {
            const Gear::Vec3 sight = object->sightGet();
            const Gear::Vec3 position = object->posGet();
            const f32 awayDot = (position.y - storedOpener_.y) * sight.y + (position.x - storedOpener_.x) * sight.x +
                                (position.z - storedOpener_.z) * sight.z;

            direction_ = 0.0f <= awayDot ? -1.0f : 1.0f;
            storedOpener_ = zero;
            for (DoorBlocker& lock : m_Locks) {
                if (lock.type() != kLockBarricade) continue;

                if (locked()) lock.burst();  // 0x10155680, 0x1016D010
                lock.callback().cancelledSet(true);
            }
        } else if (Player* player = player0()) {
            const Gear::Vec3 sight = object->sightGet();
            const Gear::Vec3 playerAt = playerPosition(player);
            const Gear::Vec3 position = object->posGet();
            const f32 awayDot = (position.y - playerAt.y) * sight.y + (position.x - playerAt.x) * sight.x +
                                (position.z - playerAt.z) * sight.z;

            direction_ = 0.0f <= awayDot ? -1.0f : 1.0f;
        }

        machine_.dispatch(kOpen);
        return;
    }

    // With an opener: the streaming objects' request (0x10156820), and a SynchroLoading door's
    // opener's puppet (vt+0x94(0), then 0x102713F0(1): [I] not mirrored)
    streamingRequest(opener);
    machine_.dispatch(kOpen);
}

void Door::coopApply(i32 hostState, f32 hostDirection) {
    const bool hostOpen = hostState == kOpening || hostState == kOpened;
    const bool hostClosed = hostState == kClosing || hostState == kClosed;
    const bool openHere = state_ == kOpening || state_ == kOpened;
    const bool closedHere = state_ == kClosing || state_ == kClosed;

    if (hostOpen && closedHere) {
        // opened as a script's replay opens it, in the host's direction (open's direction 1 is backward, 2 forward)
        const bool before = CoopLink::replaying();
        CoopLink::replayingSet(true);
        open(nullptr, true, true, hostDirection < 0.0f ? 1 : 2);  // (its start's sound too: coop.md 12.41)
        CoopLink::replayingSet(before);
    } else if (hostClosed && openHere) {
        fastClose_ = false;
        machine_.post(kClose);
    }
}

void Door::scriptOpen(i32 playerId, bool force, i32 direction) {
    // 0x10153B50: the opener the player manager's slot's player (0x102DBCF0, +0x10C8), else none
    PlayerManager* playerManager = PlayerManager::instance();
    Player* opener = playerManager && 0 <= playerId ? playerManager->player(u32(playerId)) : nullptr;
    open(opener, force, true, direction);
}

bool Door::streamingLoaded() const {
    // 0x10153700: one of the streaming objects' states loaded (0x101B11F0)
    for (const DynLoading* streamingObject : dynLoadingObjects_) {
        if (streamingObject && streamingObject->loaded()) return true;
    }

    return false;
}

bool Door::streamingLoading() const {
    // 0x10153740: one of them loading (0x101B1230)
    for (const DynLoading* streamingObject : dynLoadingObjects_) {
        if (streamingObject && streamingObject->loading()) return true;
    }

    return false;
}

bool Door::streamingIdle() const {
    // 0x10153780: none loaded nor loading
    for (const DynLoading* streamingObject : dynLoadingObjects_) {
        if (streamingObject && (streamingObject->loaded() || streamingObject->loading())) return false;
    }

    return true;
}

void Door::streamingRequest(Player* opener) {
    // 0x10156820: with nothing loading, the first streaming object the opener is on the side of (the
    // opener's position from the door against the object's sight from the door, above 0.0001: the
    // sight read as a position, known-bugs #38) is asked for its state (0x101B1270) unless it has it
    if (!opener || streamingLoading()) return;

    for (DynLoading* streamingObject : dynLoadingObjects_) {
        if (!streamingObject) continue;

        const Gear::Vec3 position = object->posGet();  // vt+0x18
        const Gear::Vec3 objectSight = streamingObject->object->sightGet();  // vt+0x2C
        const Gear::Vec3 openerPosition = playerPosition(opener);  // 0x1019A150
        const f32 dot = (openerPosition.y - position.y) * (objectSight.y - position.y) +
                        (openerPosition.x - position.x) * (objectSight.x - position.x) +
                        (openerPosition.z - position.z) * (objectSight.z - position.z);

        if (kStreamingSideEpsilon < dot) {
            if (!streamingObject->loaded()) streamingObject->execLoad();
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
    sharedSoundPlay(hit ? kItemBashHit : kItemBashOpen, true);
    if (stimulus) {
        if (InterestManager* interests = InterestManager::instance()) {
            interests->emit(object->posGet(), kBashNoiseLife, kBashNoiseRadius, kBashNoisePathRadius,
                            kBashNoisePriority, false, nullptr, kBashNoiseType, nullptr);
        }
    }
}

void Door::unstick() {
    // 0x10152730: the objects whose zone of ID 13 (the puppets' body zone, Puppet_HM_First_1.zde)
    // overlaps the door's zone (SCR_AddFilter: class 0x13, ID 0xD; ZDE_OverlapSnPBvBvGetAllObj, at
    // most 8), whose puppet's DYN ran out of iterations in its last apply, are placed beside the
    // door, on their side
    if (!zone_) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.SCR_AddFilter(kFilterModifierClass, kModifierZone, 0, 0, 0);
    ai.SCR_AddFilter(kFilterModifierId, kBodyZoneId, 0, 0, 0);
    OBJ* found[kStuckSearchMax] = {};
    const i64 count = ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, kStuckSearchMax);
    unstickReport_.runs++;
    unstickReport_.found = i32(count);
    unstickReport_.placed = 0;
    for (i64 i = 0; i < count; i++) {
        // 0x10140E70: the object's first rabbids::Puppet (class hash 0x83535F61). [I] The player's
        // survivor puppets are the gamecode's only Puppets here
        HumanPuppet* puppet = aiOf<HumanPuppet>(found[i]);
        if (!puppet) continue;

        MDF* dyn = ai.OBJ_MDFGet(puppet->object, kModifierDyn, 0);
        if (!dyn || !(ai.DYN_FlagsGet(dyn) & kDynIterationsRanOut)) continue;

        // Beside the door: 0.6 m along its leaf (X) and 0.8 m out on the puppet's side of its sight
        Gear::Vec3 sight = object->sightGet();  // vt+0x2C
        const Gear::Vec3 puppetPosition = puppet->object->posGet();
        const Gear::Vec3 doorPosition = object->posGet();

        if ((puppetPosition.x - doorPosition.x) * sight.x + (puppetPosition.y - doorPosition.y) * sight.y +
                (puppetPosition.z - doorPosition.z) * sight.z <
            0.0f) {
            sight = {-sight.x, -sight.y, -sight.z};
        }

        sight = {sight.x * kUnstickOutOfSight, sight.y * kUnstickOutOfSight,
                 sight.z * kUnstickOutOfSight};  // 0x1031AFE0
        const Gear::Vec3 leafAxis = object->xAxisGet();  // vt+0x24
        const Gear::Vec3 along{leafAxis.x * kUnstickAlongLeaf, leafAxis.y * kUnstickAlongLeaf,
                               leafAxis.z * kUnstickAlongLeaf};  // 0x1031E214
        const Gear::Vec3 base = object->posGet();
        const Gear::Vec3 to{base.x + along.x + sight.x, base.y + along.y + sight.y, base.z + along.z + sight.z};

        // The puppet's actor (+0xBC), placed facing the puppet's sight, Z up (0x1035C0E8), with
        // its puppet (0x1025C8C0(to, sight, up, 1, 0, 1, 1))
        if (PlayableActor* actor = puppet->playableActor()) {
            const Gear::Vec3 puppetSight = puppet->object->sightGet();
            actor->placeAt(to, puppetSight, {0.0f, 0.0f, 1.0f}, true, false, true, true);
            unstickReport_.placed++;
        }
    }
}

bool Door::locked() const {
    for (const DoorBlocker& lock : m_Locks) {
        if (lock.active() && lock.on()) return true;
    }

    return false;
}

bool Door::lockActiveOfType(i32 type) const {
    for (const DoorBlocker& lock : m_Locks) {
        if (lock.type() == type && lock.active()) return true;
    }

    return false;
}

i32 Door::locksOnMask() const {
    i32 mask = 0;
    for (size_t i = 0; i < m_Locks.size(); i++) {
        if (m_Locks[i].active() && m_Locks[i].on()) mask += 1 << (i & (kLockBitCount - 1));
    }

    return mask;
}

bool Door::lockSideHere(const DoorBlocker& lock) const {
    // 0x101529D0: whether the player (player 0, 0x102DB660) is on the lock's side of the door. The
    // lock has no object (+0x1C): its visual (m_Visual.m_Blocker) gives the side; none, this side.
    Player* player = player0();
    if (!player) return false;

    OBJ* blocker = lock.blocker();
    if (!blocker) return true;

    bool atDoor = false;
    const f32 side = sideDot(object->posGet(), object->sightGet(), blocker, playerPosition(player), atDoor);
    if (!atDoor) return !(side < 0.0f || side == 0.0f);

    return !(-kLockSideMargin < side || side == -kLockSideMargin);
}

bool Door::lockedOtherSide() const {
    // 0x10155760: an active lock that's on, seen from the player using the callback (cb+0xA8) on
    // the other side of its visual; a lock without a visual counts as on the other side
    const Player* user = m_OpenCloseCallback->user();
    if (!user) return false;

    for (const DoorBlocker& lock : m_Locks) {
        if (!(lock.active() && lock.on())) continue;

        OBJ* blocker = lock.blocker();
        if (!blocker) return true;

        bool atDoor = false;
        const f32 side = sideDot(object->posGet(), object->sightGet(), blocker, playerPosition(user), atDoor);
        if (!atDoor ? side <= 0.0f : kLockSideMargin < side) return true;
    }

    return false;
}

bool Door::lockPromptHere() const {
    // 0x101556F0: an active lock that's on, on the player's side
    for (const DoorBlocker& lock : m_Locks) {
        if (lock.active() && lock.on() && lockSideHere(lock)) return true;
    }

    return false;
}

bool Door::hackArmed() const {
    // 0x10155DD0: a DRC hack lock (10) armed and not done
    for (const DoorBlocker& lock : m_Locks) {
        if (lock.type() == kLockDrcHack && lock.hackArmed()) return true;
    }

    return false;
}

void Door::locksOff() {
    // 0x10155F40: every lock off, a commode's only while it blocks (its visual stays); the others'
    // visuals off (0x1016D5A0) and switched off (0x1016DE80(0))
    // Ours (co-op, coop.md 12.67): on a guest every lock off here is the host's word (its script's Exec_UnlockAll replayed, a scan
    // the host passed on, the door's opening it sent), not the guest's use: none is told to the host as one, whose answer to a
    // key card's use would open the door
    const bool applyingBefore = CoopLink::applying();
    CoopLink::applyingSet(true);
    for (DoorBlocker& lock : m_Locks) {
        if (lock.type() == kLockCommode) {
            if (lock.active() && lock.on()) lock.enableSet(0);
            continue;
        }

        lock.visualOff();
        lock.onSet(false);
        lock.enableSet(0);
    }
    CoopLink::applyingSet(applyingBefore);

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
    for (const DoorBlocker& lock : m_Locks) {
        sum = (lock.used() ? lock.overtimeDrc() : 0.0f) + sum;
        if (lock.active() && lock.on()) {
            if (lock.type() != kLockBarricade || lock.overtime() < 0.0f) return -1.0f;

            sum = lock.overtime() + sum;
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
        if (!streamingLoaded() || !DynLoading::streamReady()) return refuse();

        Universe* universe = Universe::instance();
        if (universe && universe->loading().committing()) return refuse();
    }

    if (special_ && !g_ai_EngineInterface->specialDoorReady(specialId_ + 1)) return refuse();
    return true;
}

bool Door::hackGateOk() const {
    // 0x10152680
    if (streaming_) {
        if (!streamingLoaded() || !DynLoading::streamReady()) return false;

        Universe* universe = Universe::instance();
        if (universe && universe->loading().committing()) return false;
    }

    if (special_ && !g_ai_EngineInterface->specialDoorReady(specialId_ + 1)) return false;
    return true;
}

void Door::locksHackArm() {
    // 0x101E05D0
    for (DoorBlocker& lock : m_Locks) {
        if (lock.active()) lock.hackArm();
    }
}

void Door::navigationUpdate(f32 dt) {
    // 0x10156DF0
    if (navlink_) {
        const bool open = (flags_ & kFlagOpen) != 0;
        i32 type = kCrossableTypeOpen;
        u16 flags = open ? kNavFlagOpen : kNavFlagClosed;

        if (!open) {
            f32 delay = navDelay_ - dt;
            if (delay < 0.0f) delay = 0.0f;

            navDelay_ = delay;
            type = kCrossableTypeShut;
        }

        if (damageTimerOn_) flags |= kNavFlagBreaking;
        navlink_->typeSet(type);
        navlink_->flagsSet(flags);
    }

    if (soundNav_) soundNav_->typeSet((flags_ & kFlagClosed) ? m_Audio_CrossableType : kCrossableTypeOpen);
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
        AIManager* aiManager = AIManager::instance();
        if (SoundManager* soundManager = aiManager ? aiManager->sound() : nullptr) {
            for (const SoundManager::Field& field : soundManager->fields()) {
                if (!field.object || !field.field) continue;

                Gear::Vec3 probe = object->posGet();  // vt+0x18
                probe.z = probe.z + kFieldProbeHeight;
                for (u32 layer = 0; layer < 2; layer++) {
                    const i32 bind = g_snf_Interface->bindFind(field.field, layer, &probe, 1.0f);
                    fieldBind_[layer] = bind;
                    if (bind == -1) continue;

                    flags_ &= ~kFlagFieldDoorUnknown;
                    field_[layer] = field.field;
                    fieldHandle_[layer] = field.object;
                }
            }
        }
    }

    // The open level of each layer's bind: 1 open, 0 shut (vt+0x1C), while its field's object is there
    for (u32 layer = 0; layer < 2; layer++) {
        if (fieldBind_[layer] != -1 && fieldHandle_[layer]) {
            g_snf_Interface->bindOpenSet(field_[layer], layer, fieldBind_[layer], open ? 1.0f : 0.0f);
        }
    }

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
    if (m_OpenCloseCallback->allowedAngle() != kAllRoundAngle) {
        savedAllowedAngle_ = m_OpenCloseCallback->allowedAngle();
        m_OpenCloseCallback->allowedAngleSet(kAllRoundAngle);
    }
}

void Door::promptClosedSide() {
    // The text m_Text_Open, and the allowed angle back when it was 360
    m_OpenCloseCallback->textSet(textOpen_);
    if (m_OpenCloseCallback->allowedAngle() == kAllRoundAngle) {
        m_OpenCloseCallback->allowedAngleSet(savedAllowedAngle_);
    }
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
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kModifierMotion, 0);
    if (!motion) return;

    physics::Entity* entity = g_physics_Interface->entityGet(motion);
    if (!entity) return;

    const u32 bodyCount = entity->bodyCountGet();
    if (bodyCount != 0) entity->bodyGet(0)->collisionSet(body0);
    if (1 < bodyCount) entity->bodyGet(1)->collisionSet(body1);
}

// rabbids::Door's script methods (registration 0x10158460): the state and lock tests the level scripts
// and the area changes ask, the open, the close, the unlock and the locks the sequences run, and the
// scripted break (docs/gpe/doors.md stage 5; docs/gameplay/flow/streaming.md 3, 4).
namespace {
const Door* asDoor(ai::Model* instance) { return dynamic_cast<const Door*>(instance); }

i32 isOpened(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsOpened (0x10151750 -> 0x10156BF0): open (D+0x690 & 4), or its visual not displayed
    // (m_displayVisual, +0x1AC)
    const Door* door = asDoor(instance);
    return door && door->openOrHidden() ? 1 : 0;
}

i32 isOpening(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsOpening (0x10151780 -> 0x10156C20): D+0x690 & 1
    const Door* door = asDoor(instance);
    return door ? i32(door->flags() & Door::kFlagOpening) : 0;
}

i32 isClosed(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsClosed (0x101516C0 -> 0x10156BC0): (D+0x690 >> 3) & 1
    const Door* door = asDoor(instance);
    return door ? i32((door->flags() >> 3) & 1) : 0;
}

i32 isClosing(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsClosing (0x101516F0 -> 0x10156BD0): (D+0x690 >> 1) & 1
    const Door* door = asDoor(instance);
    return door ? i32((door->flags() >> 1) & 1) : 0;
}

i32 openDoor(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_OpenDoor (0x10151630 -> 0x10153B50) {m_playerID, m_ForceAction, m_OpenClockwise}: 0
    auto* door = dynamic_cast<Door*>(instance);
    const reflx::View* values = methodParams(params);
    if (door && values) {
        door->scriptOpen(values->i32Field("m_playerID").value_or(0), values->boolField("m_ForceAction").value_or(false),
                         values->i32Field("m_OpenClockwise").value_or(0));
    }

    return 0;
}

i32 closeDoor(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_CloseDoor (0x101515D0 -> 0x10153930) {m_playerID, ...}: the player's slot tested (0x102DBCF0,
    // its result unread), the fast close off (D+0x6A5) and event 7 posted; 0
    auto* door = dynamic_cast<Door*>(instance);
    if (door && methodParams(params)) door->closeFast(false);

    return 0;
}

i32 unlockAll(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_UnlockAll (0x10151690 -> 0x10153CA0): 1
    if (auto* door = dynamic_cast<Door*>(instance)) door->scriptUnlockAll();
    return 1;
}

i32 lock(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_Lock (0x10151600 -> 0x101539F0) {m_LockMode}: 1
    auto* door = dynamic_cast<Door*>(instance);
    if (!door) return 0;

    const reflx::View* values = methodParams(params);
    if (values) {
        door->scriptLock(values->i32Field("m_LockMode").value_or(0));
    } else {
        door->scriptLock(-1);  // (no parameters: the scanner's clear only)
    }

    return 1;
}

i32 realLock(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_RealLock (0x10151660 -> 0x10153C20) {m_LockId}: 1 when the door has that lock
    auto* door = dynamic_cast<Door*>(instance);
    const reflx::View* values = methodParams(params);
    if (!door || !values) return 0;

    return door->scriptRealLock(values->u32Field("m_LockId").value_or(0)) ? 1 : 0;
}

i32 doorBreak(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_Break (0x101515A0 -> 0x101537C0) {m_TimeToBreak}: 0
    auto* door = dynamic_cast<Door*>(instance);
    if (!door) return 0;

    const reflx::View* values = methodParams(params);
    door->scriptBreak(values != nullptr, values ? values->f32Field("m_TimeToBreak").value_or(0.0f) : 0.0f);

    return 0;
}

i32 playerTryToOpen(ai::Model* instance, const reflx::MethodParams*) {
    // Test_PlayerTryToOpen (0x10151810 -> 0x10156CE0 -> 0x10155EF0)
    const Door* door = asDoor(instance);
    return door && door->triedToOpen() ? 1 : 0;
}

i32 isLocked(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsLocked (0x10151720 -> 0x10156BE0 -> 0x10155680)
    const Door* door = asDoor(instance);
    return door && door->locked() ? 1 : 0;
}

i32 isUnlocked(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorIsUnlocked (0x101517B0 -> 0x10156C30): !0x10155680
    const Door* door = asDoor(instance);
    return door && !door->locked() ? 1 : 0;
}

i32 unlockFailed(ai::Model* instance, const reflx::MethodParams*) {
    // Test_DoorUnlockFailed (0x101517E0 -> 0x10156C50)
    const Door* door = asDoor(instance);
    return door && door->unlockFailed() ? 1 : 0;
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

void Door::sharedSoundPlay(i32 item, bool tracked) {
    sounds_.playItem(item, tracked, nullptr, 0, false, kNoFlags);
    CoopLink::doorSound(*this, item, tracked);
}

}  // namespace Rabbids
