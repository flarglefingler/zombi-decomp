#include "rabbids/weapon_entity.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "abi/physics.h"
#include "rabbids/curves.h"
#include "rabbids/interest_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"
#include "rabbids/tuning.h"
#include "rabbids/weapon_puppet.h"

namespace rabbids {

namespace {

// The machine's states and events (0x100514A0)
enum : i32 {
    kRoot = 4, kHolstered = 6, kArming = 7, kDisarming = 8, kReady = 9, kShot = 10, kCharging = 0xB, kShooting = 0xC,
    kReloading = 0xD, kReloadWait = 0xE,
};
enum : i32 { kEventArm = 7, kEventDisarm = 8, kEventReady = 9, kEventShot = 10 };

// 0x1004D870's table (DAT_103627A8, made by rabbids_Library_start's 0x1000ED60: 0x57 entries of
// 8 bytes, by weapon type), their second words: the weapon puppet's bone a weapon's matrix is
// taken at (0x1005ED50), −1 none. A type past 0x55 takes entry 0x56 (0x10059B80).
u32 boneOfType(i32 type) {
    static const std::array<u32, 0x57> table = [] {
        std::array<u32, 0x57> t;
        t.fill(u32(-1));
        const std::pair<i32, u32> set[] = {
            {0x56, 0x862F0AC5}, {1, 0x862F0AC5}, {2, 0xABC31584}, {3, 0x3E00A515}, {0x54, 0x3E00A515},
            {4, 0x4A1DD3B3}, {0xB, 0xBFD00B75}, {9, 0x9B14362C}, {8, 0x3460392A}, {6, 0x9DD6FA31},
            {0x15, 0x9DD6FA31}, {0x16, 0x9DD6FA31}, {0x51, 0xA25ADB16}, {0x52, 0xDF294A6D}, {0x55, 0xDF294A6D},
            {0x13, 0xCC46D039}, {0x14, 0xC1B150C8}, {0xC, 0x7191803D}, {0x11, 0xE02ACC39}, {0x12, 0xCFA6C4BC},
            {0x10, 0xD89AE81B}, {0xF, 0x0282CC61}, {0xD, 0x31DBC234}, {0xE, 0xC33F20F9},
        };
        for (const auto& [i, bone] : set) t[size_t(i)] = bone;
        return t;
    }();
    return u32(type) < 0x56 ? table[size_t(type)] : table[0x56];
}

// 0x1025C0A0 (on the entity's handle): a body part's position: the MOTION component of the
// record's kind (bits 1-2) on the entity's puppet's object (vt+0x94(0)), else on the entity's,
// its body of the record's part (bits 3+, physics::Interface vt+0x2C -> vt+0x28), that body's
// position (vt+0x84), plus the record's position; the record's position alone without one
core::Vec3 bodyPartPosition(const Entity& entity, const zd_PafBodyPart& part) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Puppet* p0 = entity.puppet() ? entity.puppet()->puppetOfKind(0) : nullptr;
    zd_OBJ* o = p0 ? p0->object : entity.object;
    core::Vec3 p{};
    zd_MDF* motion = o ? ai.OBJ_MDFGet(o, 0x44, part.kind()) : nullptr;
    physics::zd_Entity* e = motion ? g_physics_Interface->zd_EntityGet(motion) : nullptr;
    physics::zd_Body* body = e ? e->zd_BodyGet(u32(part.part())) : nullptr;
    if (!body) return p;
    body->zd_PositionGet(&p);
    return {p.x + part.position.x, p.y + part.position.y, p.z + part.position.z};
}

std::vector<Weapon_Entity::zd_Stimulus>& stimuliEmitted() {
    static std::vector<Weapon_Entity::zd_Stimulus> s;
    return s;
}

// 0x10295490 (from 0x10055ED6): a stimulus posted to the interest manager at the weapon object's
// position: its timer as the life, its radius, its pathfinding radius, its priority, following
// (1) no emitter, its type, for everyone; also logged for the tools
void stimulusEmit(core::Vec3 position, const Weapon_Entity::zd_Stimulus& s) {
    Weapon_Entity::zd_Stimulus e = s;
    e.position = position;
    stimuliEmitted().push_back(e);
    if (InterestManager* im = InterestManager::instance())
        im->emit(position, s.timer, s.radius, s.pathfindRadius, s.priority, true, nullptr, u32(s.type), nullptr);
}

}  // namespace

Weapon_Entity::Weapon_Entity(const reflx::View& values, const char* className)
    : Entity(values.base("rabbids::Entity"), className) {
    // 0x1004F100 (the fields 0x1005AD70 registers; the fire-arms', the recoil's, the upgrades' and
    // the rumbles' aren't read)
    Tuning t(values, className);
    headShotProba_ = curveGet(t.key("m_HeadShot_Proba"));
    attackPrimary_ = AttackType(values.structField("m_Attack_Primary"));
    clipCapacity_ = t.i("m_Projectile_ClipCapacity");
    projectileType_ = t.u("m_Projectile_Type");
    weaponType_ = t.i("m_WeaponType");
    attachType_ = t.i("m_Weapon_AttachType");
    computePafOnShoot_ = t.b("m_ComputePafOnShoot");
    haveReloadAfterShoot_ = t.b("m_HaveReload_AfterShoot");
    haveShootSignal_ = t.b("m_SignalAnimation_HaveShootSignal");
    aimRotationCoef_ = t.f("m_AimRotationCoef");
    aimMoveCoef_ = t.f("m_AimMoveCoef");
    footkickSpeedCurve_ = curveGet(t.key("m_Footkick_AnimSpeedRatioCurve"));
    crosshairX_ = t.f("m_Crosshair_RatioScreenPosition_X");
    crosshairY_ = t.f("m_Crosshair_RatioScreenPosition_Y");
    crosshairId_ = t.i("m_Crosshair_Id");
    crosshairFrameScaleMin_ = t.i("m_Crosshair_FrameScaleMin");
    crosshairFrameScaleMax_ = t.i("m_Crosshair_FrameScaleMax");
    crosshairBlendDown_ = t.f("m_Crosshair_Dispersion_SpeedBlendDown");
    crosshairBlendUp_ = curveGet(t.key("m_Crosshair_Dispersion_SpeedBlendUp"));
    for (size_t i = 0, n = values.arraySize("m_ListStimulus_AtShoot"); i < n; i++) {
        // rabbids::InterestPoint_Stimuli (0x14 bytes)
        Tuning s(values.element("m_ListStimulus_AtShoot", i), "rabbids::InterestPoint_Stimuli");
        zd_Stimulus st;
        st.type = s.i("m_Stimili_Type");
        st.timer = s.f("m_Stimuli_Timer");
        st.radius = s.f("m_Stimuli_Radius");
        st.priority = s.i("m_Stimuli_Prio");
        st.pathfindRadius = s.f("m_Stimuli_PathfindRadius");
        stimuliAtShoot_.push_back(st);
    }

    // vt+0xC (0x10059B70 -> 0x100514A0): the machine. [I] Where the engine calls vt+0xC isn't
    // traced: here, at the instance's creation. The states in the order added (a parent's first
    // child its default); the thunks 0x1005026D..0x100502AD reach vt slots
    auto none = zd_StateMachine::Delegate{};
    machine_.stateAdd(kRoot, -1);
    machine_.stateAdd(kHolstered, kRoot, [this](f32) { holsteredEnter(); }, none, [this](f32 dt) { holsteredUpdate(dt); });
    machine_.stateAdd(kArming, kRoot, [this](f32) { armingEnter(); }, none, [this](f32) { machine_.post(kEventReady); });
    machine_.stateAdd(kReady, kRoot, [this](f32) { readyEnter(); }, none, [this](f32) { readyUpdate(); });
    machine_.stateAdd(kDisarming, kRoot, [this](f32) { disarmingEnter(); }, none, none);
    machine_.stateAdd(kReloadWait, kRoot);  // (vt+0xE0 / vt+0xDC: the reload's wait, [I] not mirrored)
    machine_.stateAdd(kShot, kRoot, [this](f32) { shotStarted_ = true; }, none, [this](f32) { shotUpdate(); });
    machine_.stateAdd(kCharging, kShot, [this](f32) { chargingTime_ = 0.0f; }, none, [this](f32 dt) { chargingUpdate(dt); });
    machine_.stateAdd(kShooting, kShot, [this](f32 dt) { shootingEnter(dt); }, [this](f32) { shootingExit(); },
                      [this](f32 dt) { shootingUpdate(dt); });
    machine_.stateAdd(kReloading, kShot);  // (0x100507C0 / 0x10050790: the reload, [I] not mirrored)
    // The transitions (from, to, event), no guards
    const i32 transitions[][3] = {
        {kShot, kDisarming, 8}, {kShot, kCharging, 0xB}, {kShot, kShooting, 0xC}, {kShot, kCharging, 10},
        {kCharging, kShooting, 0xC}, {kShooting, kReloading, 0xD}, {kShooting, kReady, 9}, {kReloading, kReady, 9},
        {kRoot, kHolstered, 6}, {kRoot, kReady, 0xF}, {kHolstered, kArming, 7}, {kHolstered, kReloadWait, 0xE},
        {kArming, kReady, 9}, {kArming, kDisarming, 8}, {kReady, kShot, 10}, {kReady, kReloadWait, 0xE},
        {kReady, kDisarming, 8}, {kShot, kReady, 9}, {kShot, kReloadWait, 0xE}, {kReloadWait, kReady, 9},
        {kReloadWait, kDisarming, 8}, {kDisarming, kHolstered, 6},
    };
    for (const auto& tr : transitions) machine_.transitionAdd(tr[0], tr[1], tr[2]);
}

void Weapon_Entity::zd_Init() {
    // 0x10059B80
    Entity::zd_Init();  // 0x1025CAA0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    aiming_ = false;          // +0x608
    crosshairAlpha_ = 0.0f;   // +0x60C
    shotDone_ = false;  // (+0x660 / +0x664, +0x690: the upgrades')
    clip_ = clipCapacity_;  // +0x4B4 = +0x4B0 = m_Projectile_ClipCapacity
    if (ai.OBJ_IsDuplicated(object) != 0) machine_.start();  // 0x100143D0
    handlingCategory_ = -1;  // 0x10059710 ([I] its manager isn't mirrored)
    // The crosshair's frames (0x10059D8E): +0x600 m_Crosshair_FrameScaleMax, +0x5FC _Min
    crosshairFrameMax_ = crosshairFrameScaleMax_;
    crosshairFrameMin_ = crosshairFrameScaleMin_;
    attack_ = &attack(0);    // vt+0x110(0)
    attackIndex_ = 0;
    distanceMax_ = attack_->damageCoefByDistance ? ai.MTH_FloatCurveMaxXGet(attack_->damageCoefByDistance) : 1.0f;
    successfulShots_ = 0;
    moving_ = false;
    if (puppet_) {
        boneHash_ = boneOfType(weaponType_);  // 0x1005F110 (the weapon puppet's +0x360)
        if (ai.OBJ_IsDuplicated(puppet_->object) != 0)
            if (Weapon_Puppet* p = dynamic_cast<Weapon_Puppet*>(puppet_)) p->kindSet(1);  // +0x288
    }
}

const AttackType& Weapon_Entity::attack(i32 index) const {
    // 0x10053480
    (void)index;
    return attackPrimary_;
}

void Weapon_Entity::armedBy(Entity* owner) {
    // 0x10051170
    owner_ = owner;
    machine_.dispatch(kEventArm);
}

void Weapon_Entity::disarmed() {
    // 0x10051480
    machine_.dispatch(kEventDisarm);
    owner_ = nullptr;
}

void Weapon_Entity::attachTo(Puppet* holder) {
    // 0x10059480
    followModeSet(holder ? 2 : 0);
}

i32 Weapon_Entity::attachIndex() const {
    // 0x10053460
    if (const auto* p = dynamic_cast<const Weapon_Puppet*>(puppet_); p && p->attachType() != -1) return p->attachType();
    return attachType_;
}

Weapon_Puppet* Weapon_Entity::weaponPuppet(int kind) const {
    auto* p = dynamic_cast<Weapon_Puppet*>(puppet_);
    return p ? dynamic_cast<Weapon_Puppet*>(p->puppetOfKind(kind)) : nullptr;
}

f32 Weapon_Entity::footkickSpeed(f32 ratio, f32 strain) const {
    // 0x10052FC0
    if (!footkickSpeedCurve_) return -1.0f;
    return (g_AIFunctionTable->MTH_FloatCurve(footkickSpeedCurve_, ratio) - 1.0f) * strain + 1.0f;
}

void Weapon_Entity::zd_Update1(f32 dt) {
    // 0x100502C0
    entityUpdate(dt);  // 0x1025B790
    // (+0x604, the entity under the crosshair, released)
    crosshairCheck(dt);
}

void Weapon_Entity::zd_Update2(f32 dt) {
    // 0x10050560: (0x1019F8A0: nothing) the machine's tick when started (its context's +0x24)
    machine_.tick(dt);
}

void Weapon_Entity::holsteredEnter() {
    // 0x10053C70: the crosshair's part (a later local player's), then
    crosshairHolstered();
    shotStarted_ = false;  // +0x4CD
    puppetAction_ = -1;    // +0x47C
}

void Weapon_Entity::armingEnter() {
    // vt+0xFC = 0x10052CC0: (+0x5A8; 0x10059200, the reload's state, +0x4B9, +0x608, +0x690, +0x660
    // / +0x664 / +0x65C, +0x630: [I] the fire-arms', not mirrored); applied, and rendered without an
    // owner or when it's the weapon its owner's playable actor uses (vt+0x54 with vt+0x12C's
    // +0xDE0 == this), after the HUD's crosshair (crosshairArmed). [I] The draw sound (vt+0x94 with
    // 4) and the types 0x52 / 0xF's parts aren't mirrored.
    crosshairArmed();
    const auto* playable = owner_ ? dynamic_cast<const PlayableActor*>(owner_->zd_PlayableGet()) : nullptr;
    controlSet(true, !owner_ || (playable && playable->weaponInUse() == this));
}

void Weapon_Entity::readyEnter() {
    // vt+0xF4 = 0x10053F50: the shot done (+0x610); the weapon puppet's action: 5 with an empty clip
    // when it has it, else 0, played when it has it (vt+0x128 with 0, 0, 0)
    shotDone_ = true;
    puppetAction_ = 0;
    Puppet* p = puppet_;
    if (clipEmpty()) {
        puppetAction_ = 5;
        if (!(p && p->hasAction(5, false))) puppetAction_ = 0;
    }
    if (p && p->hasAction(puppetAction_, false)) p->playAction(puppetAction_, false, false, 0);
}

void Weapon_Entity::readyUpdate() {
    // vt+0xF0 = 0x10053F10: with an empty clip and the auto reload (+0x281, +0x282), event 0xE.
    // [I] The reload isn't mirrored (the hand-to-hand weapons' clips are never empty)
}

void Weapon_Entity::disarmingEnter() {
    // vt+0xF8 = 0x10059120: the HUD's crosshair (crosshairDisarmed); (+0x5A8, the types 0x52 /
    // 0xF's parts: [I] not mirrored) hidden and not applied (vt+0x54 with 0, 0); event 6 queued
    crosshairDisarmed();
    controlSet(false, false);
    machine_.post(kHolstered);
}

void Weapon_Entity::shotUpdate() {
    // 0x10059050: once after the shot's start (+0x4CD), with a clip: event 0xB when the attack
    // charges (m_Charging_Duration > 0), else 0xC. (An empty clip: the click sound, vt+0x98 with 6,
    // and event 9 or 0xE: [I] the reload's, not mirrored.)
    if (!shotStarted_) return;
    shotStarted_ = false;
    if (clipEmpty()) {
        machine_.dispatch(kEventReady);
        return;
    }
    machine_.dispatch(0.0f < attack_->chargingDuration ? kCharging : kShooting);
}

void Weapon_Entity::chargingUpdate(f32 dt) {
    // 0x10051100: the charge's time (+0x614); past m_Charging_Duration, event 0xC queued
    chargingTime_ = chargingTime_ + dt;
    if (attack_->chargingDuration <= chargingTime_ && chargingTime_ != attack_->chargingDuration) machine_.post(kShooting);
}

void Weapon_Entity::shoot(i32 index, core::Vec3 pos, core::Vec3 dir) {
    // 0x10051190
    attack_ = &attack(index);  // vt+0x110
    attackIndex_ = index;
    distanceMax_ = attack_->damageCoefByDistance ? g_AIFunctionTable->MTH_FloatCurveMaxXGet(attack_->damageCoefByDistance) : 1.0f;
    shotPos_ = pos;
    shotDir_ = dir;
    // (+0x5E8, m_Crosshair_Shoot's last x: the HUD's, not kept. The holder's puppet's object into a
    // reference, FUN_1000B810: not kept)
    machine_.dispatch(kEventShot);
}

void Weapon_Entity::matrixUpdate() {
    // 0x10057500: with a weapon puppet, 0x1005ED50: without a skeleton, its object's matrix; with
    // one and its type's bone (+0x360's), that bone's world matrix (0x10273E30: SKL_GlobalGet, or
    // the object's matrix without the bone); else the entity's object's
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!puppet_) {
        object->zd_MatrixGetM44(&matrix_);
        return;
    }
    zd_MDF* skeleton = puppet_->skeleton();
    if (!skeleton) {
        puppet_->object->zd_MatrixGetM44(&matrix_);
        return;
    }
    if (boneHash_ == u32(-1) || ai.SKL_BoneExists(skeleton, boneHash_) == 0) return;
    ai.SKL_GlobalGet(skeleton, boneHash_, &matrix_);
}

void Weapon_Entity::pafRecordsFrom(const zd_WeaponHits& hits) {
    // 0x100508F0: the records emptied (room for 12 at least), the weapon object's position
    const core::Vec3 here = object->zd_PosGet();
    pafRecords_.clear();
    auto distance = [&](core::Vec3 p) {
        const f32 dx = here.x - p.x, dy = here.y - p.y, dz = here.z - p.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    for (const zd_WeaponHit& h : hits) {
        // Its environment's records (0x1004ED10 with no entity)
        for (const zd_HitEnvironment& e : h.environment) {
            zd_WeaponPafRecord r;
            r.position = e.position;
            r.normal = e.normal;
            r.material = e.material;
            r.distance = distance(e.position);
            pafRecords_.push_back(r);
        }
        // Its entity's body parts, each at its body's position (0x1025C0A0)
        Entity* entity = h.entity.get();  // 0x1025C190
        if (!entity) continue;
        for (const zd_PafBodyPart& part : h.parts) {
            zd_WeaponPafRecord r;
            r.entity = entity;
            r.part = part;
            r.position = bodyPartPosition(*entity, part);
            r.distance = distance(r.position);
            pafRecords_.push_back(r);
        }
    }
}

void Weapon_Entity::shootingEnter(f32 dt) {
    // 0x10055620: +0x610, +0x4C0 cleared; the shot's timer (+0x6A4) = fmod(the attack's skip timer)
    // + dt; (the DRC's part, [I] none); the weapon's sound item 0 unless +0x1C8 (vt+0x98: [I] the
    // fire-arms' shot sound, the hand-to-hand weapons have no item 0 to play: not mirrored); (the
    // pad's rumble m_Rumble_Shoot, [I] no pad); the weapon puppet's action 1 (6 for the last shot
    // of a clip with m_HaveLastShootAnimation), played when it has it (vt+0x128), the cartridge's
    // timer reset
    shotDone_ = false;
    // ([I] _CIfmod's operands: the timer left, by the skip timer)
    shotTimer_ = std::fmod(shotTimer_, attack_->shootAnimTimerBeforeSkip) + dt;
    puppetAction_ = 1;
    if (puppet_ && puppet_->hasAction(puppetAction_, false)) {
        puppet_->playAction(puppetAction_, false, false, 0);
        cartridgeTimer_ = 0.0f;
    }
    // The paf records the press made (m_ComputePafOnShoot; types 0x12E / 0x12F's ray: [I] not
    // mirrored): each one's paf, the first that counts counts the shot
    for (size_t i = 0; i < pafRecords_.size(); i++)
        if (pafSend(pafRecords_[i]) && i == 0) shotCounted();
    shotEntities_.clear();  // +0x598
    // The crosshair's kick (+0x5F8 = 0, +0x5F9 = 1, 0x10055E5F); (the weapon puppet's
    // vt+0x1A0(0): the muzzle flash, none)
    crosshairKickStarted_ = false;
    crosshairKick_ = true;
    // The stimuli of m_ListStimulus_AtShoot at the weapon's object (0x10295490 with each)
    for (const zd_Stimulus& s : stimuliAtShoot_) stimulusEmit(object->zd_PosGet(), s);
    // (0x102E1170 / 0x102E1280: the statistics' shots, [I] not mirrored)
}

void Weapon_Entity::shootingUpdate(f32 dt) {
    // 0x10055320. (vt+0x164: nothing. The cartridge's ejection on the weapon puppet, 0x1005D7C0 /
    // 0x1005D8F0, after m_Cartridge_DelayBeforeEjecting: none for these weapons.)
    cartridgeTimer_ = cartridgeTimer_ + dt;
    // The hits this update (vt+0x148): into the paf records (0x100508F0); each record whose entity
    // this shot hasn't reached yet gets its paf (vt+0x10C); the first record's counted paf counts
    // the shot (0x10058F90) and the rumble (m_Rumble_Paf: [I] no pad); its entity joins the shot's
    zd_WeaponHits hits;
    if (shotHits(hits)) {
        pafRecordsFrom(hits);
        for (size_t i = 0; i < pafRecords_.size(); i++) {
            const zd_WeaponPafRecord& r = pafRecords_[i];
            if (std::find(shotEntities_.begin(), shotEntities_.end(), r.entity) != shotEntities_.end()) continue;
            if (pafSend(r) && i == 0) shotCounted();
            if (r.entity) shotEntities_.push_back(r.entity);
        }
    }
    // The shot's end: with a skip timer (m_ShootAnimTimer_BeforeSkip ≥ 0) once it passes, else once
    // the weapon puppet's action has played (0x10273350); event 0xD with m_HaveReload_AfterShoot,
    // else 9
    bool end = false;
    if (0.0f <= attack_->shootAnimTimerBeforeSkip) {
        shotTimer_ = dt + shotTimer_;
        end = !(shotTimer_ <= attack_->shootAnimTimerBeforeSkip);
    } else {
        end = !puppet_ || puppet_->actions().zd_NotPlaying(puppetAction_);
    }
    if (!end) return;
    shotDone_ = true;
    machine_.dispatch(haveReloadAfterShoot_ ? kReloading : kEventReady);
}

void Weapon_Entity::shootingExit() {
    // 0x10055F40: (the projectile object, +0x5A0's vt+0x134(0): the fire-arms') nothing here
}

void Weapon_Entity::shotCounted() {
    // 0x10058F90: +0x58C; a clip that isn't endless loses one (+0x4B4, the HUD's ammunition: [I]
    // not mirrored); (0x10053DB0: the HUD's)
    successfulShots_++;
    if (clipCapacity_ != -1) clip_ = clip_ - 1 < 0 ? -1 : clip_ - 1;
}

std::vector<Weapon_Entity::zd_Stimulus> Weapon_Entity::zd_StimuliTake() {
    std::vector<zd_Stimulus> s = std::move(stimuliEmitted());
    stimuliEmitted().clear();
    return s;
}

}  // namespace rabbids
