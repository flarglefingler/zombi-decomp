#include "rabbids/gpe/mine_trap.h"

#include "abi/physics.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/curves.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/gpe/minimap/minimap_danger.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/projectiles/effect_base.h"
#include "rabbids/projectiles/effect_zone.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {
namespace {
f32 distance2(core::Vec3 a, core::Vec3 b) {
    return (a.y - b.y) * (a.y - b.y) + (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z);
}

// 0x101661B0: 0x1002DCE0 finds a BunnyPuppet, whose +0xBC must be a live BunnyActor.
bool liveEnemy(zd_OBJ* o) {
    const auto* p = instanceOf<BunnyPuppet>(o);
    const auto* a = p ? dynamic_cast<const BunnyActor*>(p->entity()) : nullptr;
    return a && a->health() > 0;
}

bool category6(zd_OBJ* o) {
    const auto* p = instanceOf<BunnyPuppet>(o);
    return p && p->category(6); // 0x102720B0: the action category, not a collision flag.
}

zd_OBJ* playerObject() {
    const auto* m = PlayerManager::instance();
    const auto* p = m ? m->player(0) : nullptr;
    return p && p->actor ? p->actor->object : nullptr;
}
}  // namespace

AI_MineTrap::AI_MineTrap(const reflx::View& v) : AI_Trap(v.base(AI_Trap::kClassName), kClassName) {
    Tuning t(v, kClassName); // 0x10164B20 / 0x10167CE0
    explosion_ = t.key("m_EffectExplosion");
    leaveZone_ = t.b("m_ActParam_ActifWhenPlayerLeaveZone");
    safeRadius_ = t.f("m_Radius_SafeDetectionPlayerAfterPosing");
    haloDuration_ = t.f("m_Halo_TimerDisplay");
    haloPeriod_ = t.f("m_Halo_FrequenceNotInZone");
    curve_ = t.key("m_Curve_Zone");
    beepNear_ = t.f("m_BipFrequenceBySeconde_ZoneNearActivationMine");
    beepMedium_ = t.f("m_BipFrequenceBySeconde_ZoneMedium");
    beepFar_ = t.f("m_BipFrequenceBySeconde_ZoneLight");
}

u32 AI_MineTrap::pafRecords() const {
    return pafTarget_ ? u32(zd_PafListenerCount(pafTarget_, const_cast<AI_MineTrap*>(this), &onPaf)) : 0;
}

AI_MineTrap::~AI_MineTrap() {
    if (pafTarget_) zd_PafListenerRemove(pafTarget_, this, &onPaf);
}

void AI_MineTrap::zd_Reset() {
    // 0x10167BF0: the file object supplies a runtime copy, then is switched off by
    // OBJ_DestroyRequest. PickableObject's reset clears m_Save on the copy (0x1016A0B0).
    PickableObject::zd_Reset();
    pafTarget_ = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (pafTarget_) zd_PafListenerAdd(pafTarget_, this, &onPaf);
    if (!g_AIFunctionTable->OBJ_IsDuplicated(object)) {
        g_AIFunctionTable->OBJ_Duplicate(object);
        g_AIFunctionTable->OBJ_DestroyRequest(object);
    }
}

void AI_MineTrap::zd_Init() {
    AI_Trap::zd_Init(); // 0x10167670
    scriptActivation_ = paffed_ = false;
    zone_ = g_AIFunctionTable->OBJ_MDFGet(object, 0x13, 0);
    sound_ = g_AIFunctionTable->OBJ_MDFGet(object, 0x16, 0);
    beepTimer_ = 0;
    halo_ = nullptr;
    if (beepNear_ == 0) beepNear_ = 1;
    if (beepMedium_ == 0) beepMedium_ = 1;
    if (beepFar_ == 0) beepFar_ = 1;
    scanner_ = instanceOf<ScannerPickable>(object);
    if (auto* c = curveGet(curve_)) {
        far_ = g_AIFunctionTable->MTH_FloatCurve(c, 3.5f);
        medium_ = g_AIFunctionTable->MTH_FloatCurve(c, 2.5f);
        near_ = g_AIFunctionTable->MTH_FloatCurve(c, 1.5f);
        const f32 r = g_AIFunctionTable->MTH_FloatCurve(c, 0.5f);
        const core::Vec3 size{r, r, r};
        if (zone_) g_AIFunctionTable->ZDE_SizeSet(zone_, &size);
    }
}

void AI_MineTrap::refresh() {
    PickableObject::refresh(); // 0x10166D30
    pickupCallback().enable(machine_.currentIs(6));
}

void AI_MineTrap::scriptActivate() {
    scriptActivation_ = true; // 0x10166060
    activate();
}

void AI_MineTrap::onPaf(ai::Model* model, const zd_Paf& paf) {
    auto& mine = *static_cast<AI_MineTrap*>(model);
    mine.paffed_ = true; // 0x10166220: even a paf without bit 0x100 sets +0x691.
    if (paf.type & 0x100) mine.machine_.post(10);
}

void AI_MineTrap::idleEnter() {
    // 0x101660B0
    if (auto* danger = instanceOf<MiniMap_Danger>(object)) g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 0);
}

void AI_MineTrap::armingEnter() {
    // 0x101655F0: at most four initial overlappers, the same queued SCR filter as the armed pass.
    if (leaveZone_ && zone_) {
        g_AIFunctionTable->SCR_AddFilter(0x90000, reinterpret_cast<i64>(object), 0, 0, 0);
        zd_OBJ* overlaps[4]{};
        const i64 n = g_AIFunctionTable->ZDE_OverlapSnPBvBvGetAllObj(zone_, overlaps, 4);
        for (i64 i = 0; i < n; ++i)
            if (zd_OBJ* o = overlaps[i]) {
                if (instanceOf<HumanPuppet>(o))
                    playerSafe_ = true;
                else if (!liveEnemy(o) || category6(o))
                    moved(o, true);
            }
    }

    if (!scriptActivation_ && !activeAtInit_) sound(10);
}

void AI_MineTrap::armedEnter() {
    // 0x10167440. The global statistics counter 0x17 remains T71.
    if (auto* danger = instanceOf<MiniMap_Danger>(object)) g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 1);
}

bool AI_MineTrap::moved(zd_OBJ* o, bool initial) {
    // 0x10166E10: remembered objects must move half a metre AND come within 0.6 m.
    for (const Initial& i : initial_) {
        if (g_AIFunctionTable->SCR_ObjRefResolve(i.object) == o)
            return distance2(i.position, o->zd_PosGet()) >= 0.25f &&
                   distance2(o->zd_PosGet(), object->zd_PosGet()) < 0.36f;
    }

    initial_.push_back({o->zd_PosGet(), g_AIFunctionTable->OBJ_ObjRefGet(o)});
    return !initial;
}

bool AI_MineTrap::blocked(zd_OBJ* o) const {
    // 0x10165B70: world/context 0, mask 0x803, max one hit, ignore the mine.
    auto& p = *g_physics_Interface;
    auto* params = p.zd_QueryParamsNew();
    auto* ray = p.zd_RayNew();
    core::Vec3 from = object->zd_PosGet(), to = o->zd_PosGet();

    from.z += .6f;
    to.z += .6f;
    const core::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};
    ray->zd_Set(&from, &delta);
    params->zd_QueryMaskSet(0x803, 0);
    params->zd_IgnoreObject(object);
    ray->zd_Commit();
    params->zd_Commit();
    auto* result = p.zd_CastRayWorld(0, p.zd_WorldGet(0), ray, 1, params);
    p.zd_QueriesRun(0);
    const bool hit = result && result->zd_CountGet() != 0;
    if (result) p.zd_ResultRelease(result);
    p.zd_QueryParamsRelease(params);
    p.zd_RayRelease(ray);

    return hit;
}

void AI_MineTrap::armedUpdate(f32 dt) {
    // 0x10167080. Strict > for the off interval; the timer advances after the test.
    if (haloTimer_ >= haloPeriod_) {
        halo(true);
        haloTimer_ = 0;
    } else if (haloTimer_ > haloDuration_)
        halo(false);
    haloTimer_ += dt;
    if (!playerSafe_ && scanner_ && scanner_->scanDone()) beep(dt);
    if (!zone_) return;
    g_AIFunctionTable->SCR_AddFilter(0x90000, reinterpret_cast<i64>(object), 0, 0, 0);
    zd_MDF* overlaps[4]{};
    const i64 n = g_AIFunctionTable->ZDE_OverlapSnPBvBvGetAllMdf(zone_, overlaps, 4);
    if (n < 1) {
        playerSafe_ = false;
        return;
    }

    if (playerSafe_) {
        zd_OBJ* player = playerObject();
        if (!player || distance2(player->zd_PosGet(), object->zd_PosGet()) >= safeRadius_ * safeRadius_)
            playerSafe_ = false;
    }

    i32 count = 0;
    for (i64 i = 0; i < n; ++i) {
        zd_MDF* z = overlaps[i];
        zd_OBJ* o = z ? g_AIFunctionTable->MDF_OwnerGet(z) : nullptr;
        if (!z || !(g_AIFunctionTable->ZDE_CustomBitsGet(z) & 0x20) || !o || !instanceOf<Puppet>(o)) continue;
        const bool enemy = liveEnemy(o);
        bool eligible = enemy && !category6(o);
        if (!eligible) {
            if (instanceOf<HumanPuppet>(o))
                eligible = !playerSafe_;
            else if (!enemy)
                eligible = moved(o, false);
        }

        if (eligible && !blocked(o)) ++count;
    }

    if (count) {
        machine_.post(10);
        if (auto* danger = instanceOf<MiniMap_Danger>(object)) {
            auto* effect =
                instanceOf<Effect_Zone>(explosion_ ? g_ai_EngineInterface->zd_ObjectGet(explosion_) : nullptr);
            danger->radiusFromCurve(effect ? effect->playerDamageCurve() : nullptr);
            danger->alertSet(true);
        }
    }
}

void AI_MineTrap::triggeredEnter() {
    // 0x10165A40: a bullet bypasses the 0.75 s warning; proximity plays item 15.
    if (!paffed_) sound(15);
    fuse_ = paffed_ ? .75f : 0;
    beepTimer_ = haloPeriod_;
}

void AI_MineTrap::triggeredUpdate(f32) {
    // 0x10165840: effect and removal before advancing the fuse.
    if (fuse_ >= .75f) {
        if (auto* danger = instanceOf<MiniMap_Danger>(object)) {
            g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 0);
            danger->goneSet();
        }

        if (scanner_) scanner_->retiredSet(true); // 0x101E0720
        explode();
        halo(false);
        haloDestroy();
        if (savedPickup() && Universe::instance())
            Universe::instance()->saves().pickupWrite(object->zd_SaveKeyGet(), true);
        g_AIFunctionTable->OBJ_DestroyRequest(object);
    }

    fuse_ += dt_;
}

void AI_MineTrap::sound(i32 item) {
    if (sound_) g_AIFunctionTable->SND_Play(sound_, item, object, 0);
}

void AI_MineTrap::beep(f32 dt) {
    // 0x10166B20. The DRC's +0x670 request word gates this.
    zd_OBJ* player = playerObject();
    if (!player || !sound_) return;
    const auto a = player->zd_PosGet(), b = object->zd_PosGet();
    const core::Vec3 d{(a.x - b.x) * .4f + (a.x - b.x), (a.y - b.y) * .4f + (a.y - b.y),
                       (a.z - b.z) * .4f + (a.z - b.z)};
    const f32 r2 = d.y * d.y + d.x * d.x + d.z * d.z;

    beepTimer_ += dt;
    if (const auto* drc = DRCManager::instance(); drc && drc->jamMask() != 0) return;
    const i32 item = r2 < near_ * near_ ? 13 : r2 < medium_ * medium_ ? 12 : r2 < far_ * far_ ? 11 : 0;
    const f32 f = item == 13 ? beepNear_ : item == 12 ? beepMedium_ : beepFar_;
    if (item && beepTimer_ >= 1.f / f) {
        sound(item);
        beepTimer_ = 0;
    }
}

void AI_MineTrap::halo(bool on) {
    // 0x10165340: the shipped halo object, oriented to the mine on every call.
    zd_OBJ* h = halo_ ? g_AIFunctionTable->SCR_ObjRefResolve(halo_) : nullptr;
    if (!h) {
        zd_OBJ* model = g_ai_EngineInterface->zd_ObjectGet(0xAF001315);
        const auto pos = object->zd_PosGet();
        h = model ? g_AIFunctionTable->OBJ_DuplicatePosSet(model, &pos) : nullptr;
        halo_ = h ? g_AIFunctionTable->OBJ_ObjRefGet(h) : nullptr;
    }

    if (!h) return;
    const auto sight = object->zd_SightGet(), banking = object->zd_BankingGet();
    h->zd_SightBankingSet(&sight, &banking);
    g_AIFunctionTable->OBJ_ControlApplySet(h, on);
    g_AIFunctionTable->OBJ_ControlRenderSet(h, on);
}

void AI_MineTrap::haloDestroy() {
    if (zd_OBJ* h = halo_ ? g_AIFunctionTable->SCR_ObjRefResolve(halo_) : nullptr)
        if (!g_AIFunctionTable->OBJ_IsDying(h)) g_AIFunctionTable->OBJ_DestroyRequest(h);
    halo_ = nullptr;
}

void AI_MineTrap::explode() {
    // 0x10166380: start, then apply the explosion at this position with no owner/projectile.
    zd_OBJ* model = explosion_ ? g_ai_EngineInterface->zd_ObjectGet(explosion_) : nullptr;
    const auto pos = object->zd_PosGet();
    zd_OBJ* copy = model ? g_AIFunctionTable->OBJ_DuplicatePosSet(model, &pos) : nullptr;

    if (!copy) return;
    g_AIFunctionTable->OBJ_ControlApplySet(copy, 1);
    g_AIFunctionTable->OBJ_ControlRenderSet(copy, 1);
    if (auto* fx = instanceOf<Effect_Base>(copy)) {
        fx->start();
        fx->pafFlag2C = 0;
        zd_WeaponPafRecord record;
        record.position = pos;
        record.part.normal = object->zd_BankingGet();
        fx->apply({0, 0, 1}, record, true, nullptr, 0x12F, nullptr, 0, true);
    }
}

namespace {
i32 activate(ai::Model* m, const reflx::zd_MethodParams*) {
    static_cast<AI_MineTrap*>(m)->scriptActivate();
    return 0;
}

reflx::zd_Method methods[] = {{"Exec_ActivateTrap", 0, 0, &activate}}; // 0x10164A00 -> 0x10166060
}  // namespace
void AI_MineTrap::methodsRegister() { rabbids::methodsRegister(kClassName, methods); }
} // namespace rabbids
