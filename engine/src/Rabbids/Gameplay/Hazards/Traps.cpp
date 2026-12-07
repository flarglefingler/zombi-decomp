#include "Rabbids/Gameplay/Hazards/Traps.h"

#include "Abi/Physics.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"

// Traps (source): the placed-trap family of the gamecode. AI_MineTrap (rabbids::AI_MineTrap, registrar 0x10167CE0)
// is the proximity mine: arming, the armed zone test with its line-of-sight check, the beeps, the halo, the fuse and
// the explosion; its Exec_ActivateTrap script method is registered at the end of that part. AI_Trap (rabbids::AI_Trap,
// registrar 0x101642F0) follows with the base class's constructor, init and update (the trap state machine,
// 0x10163DB0). The mine comes first in this file, as in the original files.
// Was: mine_trap.cpp (AI_MineTrap), trap.cpp (AI_Trap).
// Docs: docs/gameplay/throwables.md, Mines.

namespace Rabbids {

namespace {

// The modifier types the mine asks its object for (OBJ_MDFGet's type argument).
constexpr i64 kZoneModifierType = 0x13;  // the detection zone (zone_)
constexpr i64 kSoundModifierType = 0x16; // the sound kit (sound_)

// The object key of the shipped halo (0x10165340).
constexpr u32 kHaloObjectKey = 0xAF001315;

// The SCR filter queued before a zone query, "the queued SCR filter" of 0x101655F0 and 0x10167080
// (docs/gameplay/throwables.md, Proximity). [I] untraced: the filter id's meaning (it excludes the mine there).
constexpr i64 kOverlapFilter = 0x90000;

// A zone modifier is a candidate only with this ZDE custom bit (0x10167080). [I] untraced: the bit's meaning.
constexpr i64 kCandidateCustomBit = 0x20;

// The paf's type bit that triggers the mine (0x10166220: bit 0x100, the bullets' bit, DamageInfo::type).
constexpr u32 kPafBulletBit = 0x100;

// The physics query mask of the line-of-sight test (0x10165B70). [I] untraced: which layers the bits are.
constexpr u32 kLineOfSightMask = 0x803;

// The weapon type the explosion is applied with (0x10166380): the mine, type 303 (docs/gameplay/throwables.md).
constexpr i32 kMineWeaponType = 0x12F;

// The overlap queries sample at most four objects or modifiers (0x101655F0, 0x10167080).
constexpr i64 kMaxOverlaps = 4;

// The mine's sound kit items (docs/gameplay/throwables.md, Proximity, warning and explosion).
constexpr i32 kSoundArming = 10;      // 0x101655F0
constexpr i32 kSoundTriggered = 15;   // 0x10165A40
constexpr i32 kSoundBeepNear = 13;    // the beep in the near zone (0x10166B20)
constexpr i32 kSoundBeepMedium = 12;  // the beep in the medium zone
constexpr i32 kSoundBeepFar = 11;     // the beep in the far zone

// The x positions where the zone curve (m_Curve_Zone) is sampled in init (0x10167670).
constexpr f32 kZoneCurveFar = 3.5f;
constexpr f32 kZoneCurveMedium = 2.5f;
constexpr f32 kZoneCurveNear = 1.5f;
constexpr f32 kZoneCurveSize = 0.5f;  // its value sizes the detection zone

// A remembered object counts as moved after half a metre and as near within 0.6 m (0x10166E10), both squared.
constexpr f32 kMovedDistanceSquared = 0.25f;
constexpr f32 kNearDistanceSquared = 0.36f;

// The line-of-sight test lifts both ends by 0.6 m (0x10165B70).
constexpr f32 kLineOfSightLift = .6f;

// The beep distance measured from the mine is the real one scaled by 1.4 (0x10166B20: d * .4 + d).
constexpr f32 kBeepDistanceExtra = .4f;

// The warning between the trigger and the explosion (0x10165A40, 0x10165840): 0.75 s, skipped after a paf.
constexpr f32 kWarningFuse = .75f;

// The action category that keeps a puppet from counting as an enemy (0x102720B0: the action category, not a
// collision flag).
constexpr i32 kExcludedActionCategory = 6;

f32 squaredDistance(Gear::Vec3 first, Gear::Vec3 second) {
    return (first.y - second.y) * (first.y - second.y) + (first.x - second.x) * (first.x - second.x) +
           (first.z - second.z) * (first.z - second.z);
}

// 0x101661B0: 0x1002DCE0 finds a BunnyPuppet, whose +0xBC must be a live BunnyActor.
bool liveEnemy(OBJ* candidate) {
    const auto* puppet = instanceOf<BunnyPuppet>(candidate);
    const auto* actor = puppet ? dynamic_cast<const BunnyActor*>(puppet->entity()) : nullptr;

    return actor && actor->health() > 0;
}

bool category6(OBJ* candidate) {
    const auto* puppet = instanceOf<BunnyPuppet>(candidate);

    return puppet &&
           puppet->category(kExcludedActionCategory); // 0x102720B0: the action category, not a collision flag.
}

OBJ* playerObject() {
    const auto* manager = PlayerManager::instance();
    const auto* player = manager ? manager->player(0) : nullptr;

    return player && player->actor ? player->actor->object : nullptr;
}
}  // namespace

AI_MineTrap::AI_MineTrap(const reflx::View& values) : AI_Trap(values.base(AI_Trap::kClassName), kClassName) {
    Tuning tuning(values, kClassName); // 0x10164B20 / 0x10167CE0
    explosion_ = tuning.readKey("m_EffectExplosion");
    leaveZone_ = tuning.readBool("m_ActParam_ActifWhenPlayerLeaveZone");
    safeRadius_ = tuning.readFloat("m_Radius_SafeDetectionPlayerAfterPosing");
    haloDuration_ = tuning.readFloat("m_Halo_TimerDisplay");
    haloPeriod_ = tuning.readFloat("m_Halo_FrequenceNotInZone");
    curve_ = tuning.readKey("m_Curve_Zone");
    beepNear_ = tuning.readFloat("m_BipFrequenceBySeconde_ZoneNearActivationMine");
    beepMedium_ = tuning.readFloat("m_BipFrequenceBySeconde_ZoneMedium");
    beepFar_ = tuning.readFloat("m_BipFrequenceBySeconde_ZoneLight");
}

u32 AI_MineTrap::pafRecords() const {
    return pafTarget_ ? u32(pafListenerCount(pafTarget_, const_cast<AI_MineTrap*>(this), &onPaf)) : 0;
}

AI_MineTrap::~AI_MineTrap() {
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
}

void AI_MineTrap::reset() {
    // 0x10167BF0: the file object supplies a runtime copy, then is switched off by
    // OBJ_DestroyRequest. PickableObject's reset clears m_Save on the copy (0x1016A0B0).
    PickableObject::reset();
    pafTarget_ = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (pafTarget_) pafListenerAdd(pafTarget_, this, &onPaf);

    if (!g_AIFunctionTable->OBJ_IsDuplicated(object)) {
        g_AIFunctionTable->OBJ_Duplicate(object);
        g_AIFunctionTable->OBJ_DestroyRequest(object);
    }
}

void AI_MineTrap::init() {
    AI_Trap::init(); // 0x10167670
    scriptActivation_ = paffed_ = false;
    zone_ = g_AIFunctionTable->OBJ_MDFGet(object, kZoneModifierType, 0);
    sound_ = g_AIFunctionTable->OBJ_MDFGet(object, kSoundModifierType, 0);
    beepTimer_ = 0;
    halo_ = nullptr;

    if (beepNear_ == 0) beepNear_ = 1;
    if (beepMedium_ == 0) beepMedium_ = 1;
    if (beepFar_ == 0) beepFar_ = 1;

    scanner_ = instanceOf<ScannerPickable>(object);

    if (auto* curve = curveGet(curve_)) {
        far_ = g_AIFunctionTable->MTH_FloatCurve(curve, kZoneCurveFar);
        medium_ = g_AIFunctionTable->MTH_FloatCurve(curve, kZoneCurveMedium);
        near_ = g_AIFunctionTable->MTH_FloatCurve(curve, kZoneCurveNear);
        const f32 zoneRadius = g_AIFunctionTable->MTH_FloatCurve(curve, kZoneCurveSize);
        const Gear::Vec3 size{zoneRadius, zoneRadius, zoneRadius};
        if (zone_) g_AIFunctionTable->ZDE_SizeSet(zone_, &size);
    }
}

void AI_MineTrap::refresh() {
    PickableObject::refresh(); // 0x10166D30
    pickupCallback().enable(machine_.currentIs(kStatePickup));
}

void AI_MineTrap::scriptActivate() {
    scriptActivation_ = true; // 0x10166060
    activate();
}

void AI_MineTrap::onPaf(ai::Model* model, const DamageInfo& paf) {
    auto& mine = *static_cast<AI_MineTrap*>(model);
    mine.paffed_ = true; // 0x10166220: even a paf without bit 0x100 sets +0x691.
    if (paf.type & kPafBulletBit) mine.machine_.post(kEventTrigger);
}

void AI_MineTrap::idleEnter() {
    // 0x101660B0
    if (auto* danger = instanceOf<MiniMap_Danger>(object)) {
        g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 0);
    }
}

void AI_MineTrap::armingEnter() {
    // 0x101655F0: at most four initial overlappers, the same queued SCR filter as the armed pass.
    if (leaveZone_ && zone_) {
        g_AIFunctionTable->SCR_AddFilter(kOverlapFilter, reinterpret_cast<i64>(object), 0, 0, 0);
        OBJ* overlaps[kMaxOverlaps]{};
        const i64 overlapCount = g_AIFunctionTable->ZDE_OverlapSnPBvBvGetAllObj(zone_, overlaps, kMaxOverlaps);

        for (i64 i = 0; i < overlapCount; ++i) {
            if (OBJ* overlapped = overlaps[i]) {
                if (instanceOf<HumanPuppet>(overlapped)) {
                    playerSafe_ = true;
                } else if (!liveEnemy(overlapped) || category6(overlapped)) {
                    moved(overlapped, true);
                }
            }
        }
    }

    if (!scriptActivation_ && !activeAtInit_) sound(kSoundArming);
}

void AI_MineTrap::armedEnter() {
    // 0x10167440. The global statistics counter 0x17 remains T71.
    if (auto* danger = instanceOf<MiniMap_Danger>(object)) {
        g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 1);
    }
}

bool AI_MineTrap::moved(OBJ* candidate, bool initial) {
    // 0x10166E10: remembered objects must move half a metre AND come within 0.6 m.
    for (const Initial& remembered : initial_) {
        if (g_AIFunctionTable->SCR_ObjRefResolve(remembered.object) == candidate) {
            return squaredDistance(remembered.position, candidate->posGet()) >= kMovedDistanceSquared &&
                   squaredDistance(candidate->posGet(), object->posGet()) < kNearDistanceSquared;
        }
    }

    initial_.push_back({candidate->posGet(), g_AIFunctionTable->OBJ_ObjRefGet(candidate)});
    return !initial;
}

bool AI_MineTrap::blocked(OBJ* candidate) const {
    // 0x10165B70: world/context 0, mask 0x803, max one hit, ignore the mine.
    auto& physics = *g_physics_Interface;
    auto* params = physics.queryParamsNew();
    auto* ray = physics.rayNew();
    Gear::Vec3 from = object->posGet(), to = candidate->posGet();

    from.z += kLineOfSightLift;
    to.z += kLineOfSightLift;
    const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};
    ray->set(&from, &delta);
    params->queryMaskSet(kLineOfSightMask, 0);
    params->ignoreObject(object);
    ray->commit();
    params->commit();

    auto* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, params);
    physics.queriesRun(0);
    const bool hit = result && result->countGet() != 0;

    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);

    return hit;
}

void AI_MineTrap::armedUpdate(f32 dt) {
    // 0x10167080. Strict > for the off interval; the timer advances after the test.
    if (haloTimer_ >= haloPeriod_) {
        halo(true);
        haloTimer_ = 0;
    } else if (haloTimer_ > haloDuration_) {
        halo(false);
    }

    haloTimer_ += dt;
    if (!playerSafe_ && scanner_ && scanner_->scanDone()) beep(dt);
    if (!zone_) return;

    g_AIFunctionTable->SCR_AddFilter(kOverlapFilter, reinterpret_cast<i64>(object), 0, 0, 0);
    MDF* overlaps[kMaxOverlaps]{};
    const i64 overlapCount = g_AIFunctionTable->ZDE_OverlapSnPBvBvGetAllMdf(zone_, overlaps, kMaxOverlaps);

    if (overlapCount < 1) {
        playerSafe_ = false;
        return;
    }

    if (playerSafe_) {
        OBJ* player = playerObject();
        if (!player || squaredDistance(player->posGet(), object->posGet()) >= safeRadius_ * safeRadius_) {
            playerSafe_ = false;
        }
    }

    i32 triggerCount = 0;
    for (i64 i = 0; i < overlapCount; ++i) {
        MDF* zoneModifier = overlaps[i];
        OBJ* owner = zoneModifier ? g_AIFunctionTable->MDF_OwnerGet(zoneModifier) : nullptr;

        if (!zoneModifier || !(g_AIFunctionTable->ZDE_CustomBitsGet(zoneModifier) & kCandidateCustomBit) || !owner ||
            !instanceOf<Puppet>(owner)) {
            continue;
        }

        const bool enemy = liveEnemy(owner);
        bool eligible = enemy && !category6(owner);

        if (!eligible) {
            if (instanceOf<HumanPuppet>(owner)) {
                eligible = !playerSafe_;
            } else if (!enemy) {
                eligible = moved(owner, false);
            }
        }

        if (eligible && !blocked(owner)) ++triggerCount;
    }

    if (triggerCount) {
        machine_.post(kEventTrigger);

        if (auto* danger = instanceOf<MiniMap_Danger>(object)) {
            auto* effect = instanceOf<Effect_Zone>(explosion_ ? g_ai_EngineInterface->objectGet(explosion_) : nullptr);
            danger->radiusFromCurve(effect ? effect->playerDamageCurve() : nullptr);
            danger->alertSet(true);
        }
    }
}

void AI_MineTrap::triggeredEnter() {
    // 0x10165A40: a bullet bypasses the 0.75 s warning; proximity plays item 15.
    if (!paffed_) sound(kSoundTriggered);

    fuse_ = paffed_ ? kWarningFuse : 0;
    beepTimer_ = haloPeriod_;
}

void AI_MineTrap::triggeredUpdate(f32) {
    // 0x10165840: effect and removal before advancing the fuse.
    if (fuse_ >= kWarningFuse) {
        if (auto* danger = instanceOf<MiniMap_Danger>(object)) {
            g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 0);
            danger->goneSet();
        }

        if (scanner_) scanner_->retiredSet(true); // 0x101E0720
        explode();
        halo(false);
        haloDestroy();

        if (savedPickup() && Universe::instance()) {
            Universe::instance()->saves().pickupWrite(object->saveKeyGet(), true);
        }

        g_AIFunctionTable->OBJ_DestroyRequest(object);
    }

    fuse_ += dt_;
}

void AI_MineTrap::sound(i32 item) {
    if (sound_) g_AIFunctionTable->SND_Play(sound_, item, object, 0);
}

void AI_MineTrap::beep(f32 dt) {
    // 0x10166B20. The DRC's +0x670 request word gates this.
    OBJ* player = playerObject();
    if (!player || !sound_) return;

    const auto playerPosition = player->posGet(), minePosition = object->posGet();
    const Gear::Vec3 scaledOffset{
        (playerPosition.x - minePosition.x) * kBeepDistanceExtra + (playerPosition.x - minePosition.x),
        (playerPosition.y - minePosition.y) * kBeepDistanceExtra + (playerPosition.y - minePosition.y),
        (playerPosition.z - minePosition.z) * kBeepDistanceExtra + (playerPosition.z - minePosition.z)};
    const f32 squaredReach =
        scaledOffset.y * scaledOffset.y + scaledOffset.x * scaledOffset.x + scaledOffset.z * scaledOffset.z;

    beepTimer_ += dt;
    if (const auto* drc = DRCManager::instance(); drc && drc->jamMask() != 0) return;

    // The zone the player is in picks the sound item (0: outside every zone) and the beeps per second.
    i32 item = 0;
    if (squaredReach < near_ * near_) {
        item = kSoundBeepNear;
    } else if (squaredReach < medium_ * medium_) {
        item = kSoundBeepMedium;
    } else if (squaredReach < far_ * far_) {
        item = kSoundBeepFar;
    }

    f32 frequency = beepFar_;
    if (item == kSoundBeepNear) {
        frequency = beepNear_;
    } else if (item == kSoundBeepMedium) {
        frequency = beepMedium_;
    }

    if (item && beepTimer_ >= 1.f / frequency) {
        sound(item);
        beepTimer_ = 0;
    }
}

void AI_MineTrap::halo(bool on) {
    // 0x10165340: the shipped halo object, oriented to the mine on every call.
    OBJ* haloObject = halo_ ? g_AIFunctionTable->SCR_ObjRefResolve(halo_) : nullptr;

    if (!haloObject) {
        OBJ* model = g_ai_EngineInterface->objectGet(kHaloObjectKey);
        const auto position = object->posGet();
        haloObject = model ? g_AIFunctionTable->OBJ_DuplicatePosSet(model, &position) : nullptr;
        halo_ = haloObject ? g_AIFunctionTable->OBJ_ObjRefGet(haloObject) : nullptr;
    }

    if (!haloObject) return;

    const auto sight = object->sightGet(), banking = object->bankingGet();
    haloObject->sightBankingSet(&sight, &banking);
    g_AIFunctionTable->OBJ_ControlApplySet(haloObject, on);
    g_AIFunctionTable->OBJ_ControlRenderSet(haloObject, on);
}

void AI_MineTrap::haloDestroy() {
    if (OBJ* haloObject = halo_ ? g_AIFunctionTable->SCR_ObjRefResolve(halo_) : nullptr) {
        if (!g_AIFunctionTable->OBJ_IsDying(haloObject)) g_AIFunctionTable->OBJ_DestroyRequest(haloObject);
    }

    halo_ = nullptr;
}

void AI_MineTrap::explode() {
    // 0x10166380: start, then apply the explosion at this position with no owner/projectile.
    // Ours (co-op, docs/after-finishing/coop.md 12.67): a guest's explosion is the host's (Effect_Base::apply drops a guest's own); a
    // guest's mine's is made there (CoopLink::mineExploded), and the host's comes back to every guest
    if (CoopLink::guest()) {
        CoopLink::mineExploded(explosion_, object->posGet(), object->bankingGet());
        return;
    }
    explosionMake(explosion_, object->posGet(), object->bankingGet());
}

void AI_MineTrap::explosionMake(u32 explosion, const Gear::Vec3& position, const Gear::Vec3& normal) {
    // (0x10166380's copy, start and apply)
    OBJ* model = explosion ? g_ai_EngineInterface->objectGet(explosion) : nullptr;
    OBJ* copy = model ? g_AIFunctionTable->OBJ_DuplicatePosSet(model, &position) : nullptr;

    if (!copy) return;

    g_AIFunctionTable->OBJ_ControlApplySet(copy, 1);
    g_AIFunctionTable->OBJ_ControlRenderSet(copy, 1);

    if (auto* effect = instanceOf<Effect_Base>(copy)) {
        effect->effectStart();
        effect->pafFlag2C = 0;
        WeaponPafRecord record;
        record.position = position;
        record.part.normal = normal;
        effect->apply({0, 0, 1}, record, true, nullptr, kMineWeaponType, nullptr, 0, true);
    }
}

namespace {
i32 execActivateTrap(ai::Model* model, const reflx::MethodParams*) {
    static_cast<AI_MineTrap*>(model)->scriptActivate();
    return 0;
}

reflx::Method methods[] = {{"Exec_ActivateTrap", 0, 0, &execActivateTrap}}; // 0x10164A00 -> 0x10166060
}  // namespace
void AI_MineTrap::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

AI_Trap::AI_Trap(const reflx::View& values, const char* name)
    : PickableObject(values.base(PickableObject::kClassName), name) {
    activeAtInit_ = Tuning(values, kClassName).readBool("m_Trap_IsActifAtInit"); // 0x101642F0
}

void AI_Trap::init() {
    PickableObject::init(); // 0x10164240
    machine_ = {};          // 0x10163DB0 deletes the old machine before rebuilding it.

    machine_.stateAdd(kStateRoot, -1);
    machine_.stateAdd(kStatePickup, kStateRoot, [this](f32) { idleEnter(); });
    machine_.stateAdd(
        kStateArming, kStateRoot, [this](f32) { armingEnter(); }, {}, [this](f32 dt) { armingUpdate(dt); });
    machine_.stateAdd(kStateArmed, kStateRoot, [this](f32) { armedEnter(); }, {}, [this](f32 dt) { armedUpdate(dt); });
    machine_.stateAdd(
        kStateTriggered, kStateRoot, [this](f32) { triggeredEnter(); }, {}, [this](f32 dt) { triggeredUpdate(dt); });
    machine_.stateAdd(kStateDeactivated, kStateRoot);

    machine_.transitionAdd(kStateRoot, kStatePickup, kEventPickup);
    machine_.transitionAdd(kStateRoot, kStateArming, kEventActivate);
    machine_.transitionAdd(kStateRoot, kStateArmed, kEventArmed);
    machine_.transitionAdd(kStateRoot, kStateTriggered, kEventTrigger);
    machine_.transitionAdd(kStateRoot, kStateDeactivated, kEventDeactivate);

    machine_.start();
    machine_.post(activeAtInit_ ? kEventActivate : kEventPickup);
}

void AI_Trap::update1(f32 dt) {
    dt_ = dt; // 0x10163D20
    PickableObject::update1(dt);
    machine_.tick(dt);
}

}  // namespace Rabbids
