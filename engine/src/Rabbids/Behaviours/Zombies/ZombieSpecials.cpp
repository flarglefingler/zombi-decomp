#include "Rabbids/Behaviours/Zombies/ZombieSpecials.h"

#include <cmath>
#include <algorithm>
#include <vector>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Library/MsvcAlgorithm.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Library/Random.h"

// ZombieSpecials (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ZombieSpecials.cpp                (no class of its own)
//   ZombieSpecials.cpp                 (no class of its own)
//   ZombieSpecials.cpp               (no class of its own)
//   ZombieSpecials.cpp             (no class of its own)

namespace Rabbids {

void BehaviourPunch::configure(const Entity* target, i32 generic, f32 damage, bool connected) {
    // 0x100A11D0
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
    generic_ = generic;
    connected_ = connected;
    damage_ = damage;
    hit_ = false;
    touching_ = false;
}

void BehaviourPunch::enter(bool) {
    // 0x100A0B30
    auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->puppet());
    if (p) p->speedCategorySet(2);                                         // 0x100D01D0
    if (generic_ != -1 && p) p->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
}

i32 BehaviourPunch::update(f32, bool abort) {
    // 0x100A0F20 -> 0x100A0E40
    Puppet* p = owner_->puppet();  // (vt+0x94(0): its own)
    i32 r = 1;
    if (abort) {
        r = 3;
    } else if (generic_ != -1 && p && !p->actions().genericDone(generic_)) {  // 0x1025BEA0
        bool inWindow = false;
        if (!p->hitSignal())  // +0x144: signal list 1001
            hit_ = false;     // vt+0x38 (0x1009FDE0)
        else {
            hitWindow();      // vt+0x3C (0x100A0500)
            inWindow = true;
        }

        if (Entity* t = entityOfRef(target_)) {  // 0x100A09E0
            EntityCommand c;                     // 0x1000CBA0
            if (!inWindow) c.sight.entity(t);       // 0x1025A4E0
            c.look.entity(t);
            owner_->commandSubmit(c);               // 0x1025B880
        }

        r = 0;
    }

    if (p && r == 0) {
        if (sharedLib::SoftCol* s = p->softColGet()) {
            touching_ = touching_ || ((s->bitsMet() >> 1) & 1) != 0;  // the player's zone (i_CBits 2)
            if (touching_)
                if (auto* bp = dynamic_cast<BaseEnemy_Puppet*>(p)) bp->steeringMutable().rootMotionOffSet();  // +0x21C
        }
    }

    return r;
}

void BehaviourPunch::hitWindow() {
    // 0x100A0500
#pragma clang fp contract(off)
    if (hit_) return;
    Entity* t = entityOfRef(target_);
    if (!t) return;
    auto* pa = dynamic_cast<PlayableActor*>(t);
    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    bool connects = connected_;

    if (bunny && bunny->jammer() && pa) {
        // A jammer tests the dodge again at the hit with the punch's settings, its line of sight, and
        // turns a lethal punch into the grab's kill (+0xD2D) instead of sending it
        const BunnyActor::Avoid& av = bunny->avoidPunch();
        const Gear::Vec3 zp = owner_->object->posGet();
        const Gear::Vec3 tp = pa->object->posGet();
        const f32 dx = zp.x - tp.x, dy = zp.y - tp.y, dz = zp.z - tp.z;
        const bool near = dx * dx + dy * dy + dz * dz < av.distance * av.distance;

        // 0x100A0A20: within m_AvoidHeightMin_Punch and the angle: its cosine is taken of
        // m_AvoidAngleMin_Punch in degrees, as radians (docs/known-bugs.md #60)
        auto inAngle = [&] {
            if (!(std::fabs(tp.z - zp.z) < av.height)) return false;
            const Gear::Vec3 s = owner_->object->sightGet();
            f32 x = tp.x - zp.x, y = tp.y - zp.y, z = 0.0f;
            if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y)) {
                const f32 k = 1.0f / std::sqrt(y * y + x * x);
                x = k * x;
                y = k * y;
                z = k * 0.0f;
            }

            return std::cos(av.angle) <= y * s.y + x * s.x + s.z * z;
        };

        switch (av.type) {
            case 1:
                connects = near;
                break;
            case 2:
                connects = inAngle();
                break;
            case 3:
                connects = near && inAngle();
                break;
            case 4:
                connects = !pa->avoidTake();
                break;
            case 5:
                connects = !pa->avoidTake() && inAngle();
                break;
            case 6:
                connects = !pa->avoidTake() && near;
                break;
            case 7:
                connects = !pa->avoidTake() && inAngle() && near;
                break;
            default:
                break;
        }

        connects = connects && bunny->lineOfSight(*pa, 3.1415927f);  // 0x10258600(π)
        if (connects && pa->health() <= damage_) {
            bunny->lethalPunchSet(true);  // +0xD2D
            hit_ = true;
            return;
        }
    }

    if (!connects) return;

    // 0x10010780 to the modifier of rank 0 of the target's puppet's kind 0 (+0xBC vt+0x94(0): the
    // puppet itself, a player's third person's while it's swapped in): type 0x1008001, the zombie's
    // sight, the damage, no impulse, the zombie as sender, at its position, weapon −1, a default
    // part (0x1001D380(0))
    Puppet* tp = t->puppet();
    const Puppet* first = tp ? tp->puppetOfKind(0) : nullptr;
    MDF* target = first ? g_AIFunctionTable->OBJ_MdfByRankGet(first->object, 0) : nullptr;
    const Gear::Vec3 pos = owner_->object->posGet();

    pafMessageSend(target, 0x1008001, owner_->object->sightGet(), damage_, 0.0f, owner_, pos, -1, 0, 0,
                   DamageInfoBodyPart{}, nullptr);
    hit_ = true;
}

void BehaviourPunch::exit(bool) {
    // 0x100A0B70
    if (generic_ != -1)
        if (Puppet* p = owner_->puppet()) p->stopGenericAction(generic_);  // 0x1025BFE0
}

namespace {

// 0x10092E90 then 0x10091DB0(generic, 0, 0, −1): the table's behaviour 0x3E (or the default),
// started at once (0x10253F60) into `h`
void playGeneric(Actor& on, BehaviourHandle& h, i32 generic) {
    std::unique_ptr<Behaviour> b = on.behaviourTable().create(0x3E);
    if (!b) b = std::make_unique<BehaviourPlayGeneric>();
    if (auto* p = dynamic_cast<BehaviourPlayGeneric*>(b.get())) p->configure(generic, false, false, -1);
    on.startDirect(h, std::move(b));
}

}  // namespace

void BehaviourSpit::configure(const Entity* target) {
    // 0x100AE6F0
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
}

void BehaviourSpit::enter(bool resumed) {
    // 0x100ADFF0
    sub_.release();  // the null record
    launched_ = false;
    if (resumed) {
        target_ = nullptr;
        return;
    }

    playGeneric(*owner_, sub_, 0x200020);
    phase_ = 1;
}

i32 BehaviourSpit::update(f32, bool abort) {
    // 0x100AE1E0
    if (abort) return kAborted;
    Entity* target = entityOfRef(target_);  // SCR_ObjRefResolve, OBJ_MDFGet 0x45, vt+0x2C
    if (!target) return kFailed;
    i32 result = kRunning;

    if (phase_ == 1) {
        if (sub_.ended()) {  // 0x100A14D0
            if (sub_.succeeded()) {  // 0x100A1460
                playGeneric(*owner_, sub_, 0x200021);
                phase_ = 2;
            } else {
                sub_.release();
                result = kFailed;
            }
        }
    } else if (phase_ == 2) {
        if (sub_.ended()) {
            result = sub_.succeeded() ? kDone : kFailed;
            sub_.release();
        } else {
            // The vomit's hit window (the enemy puppet's list 1001 live, +0x144), once
            const Puppet* p = owner_->enemyPuppet();  // vt+0xA4
            if (p && p->hitSignal() && !launched_) launch(*target);
        }
    }

    // Facing and looking at the target (0x1000CBA0, 0x1025A4E0 twice, 0x1025B880)
    EntityCommand c;
    c.sight.entity(target);
    c.look.entity(target);
    owner_->commandSubmit(c);

    return result;
}

void BehaviourSpit::exit(bool) {
    // 0x100AE0F0
    if (!sub_.null() && !sub_.ended()) sub_.kill(false);  // 0x10097990(.., 0)
    sub_.release();
}

void BehaviourSpit::launch(Entity& target) {
    // 0x100AE2A0..0x100AE5C7
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;

    // The projectile's template (0x1001E210 on +0x524: its object when its reference is loaded)
    OBJ* tpl = zombie->spitProjectile() ? g_ai_EngineInterface->objectGet(zombie->spitProjectile()) : nullptr;
    if (!tpl) return;
    BaseEnemy_Puppet* p = zombie->body();  // vt+0xA4
    if (!p) return;

    // The chin's world matrix (SKL_GlobalGet on the puppet's skeleton, P+0x6CC = CharacterVFX's
    // m_BloodMouth_BoneId)
    Gear::Mat4 m = Gear::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
    ai.SKL_GlobalGet(ai.OBJ_MDFGet(p->object, 6, 0), i64(u64(p->effects().mouthBone())), &m);
    const Gear::Vec3 at{m.m[12], m.m[13], m.m[14]};
    OBJ* o = ai.OBJ_DuplicatePosSet(tpl, &at);
    ai.OBJ_ControlRenderSet(o, 1);  // vt+0x74(1)
    ai.OBJ_ControlApplySet(o, 1);  // vt+0x6C(1)
    Projectile_Base* proj = instanceOf<Projectile_Base>(o);  // 0x1003B4F0
    if (!proj) return;
    physics::Interface& phys = *g_physics_Interface;
    Gear::Vec3 g;
    phys.worldGravityGet(phys.worldGet(0), &g);  // world vt+0x2C
    const f32 gn = -std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);
    const f32 speed = zombie->spitShootNorm();  // +0x510

    // (the game flags' RTS bit 6 and a turret target, aimed straight: [I] not taken, no RTS mode)
    const Gear::Vec3 own = zombie->eye(), eye = target.eye();  // vt+0x5C
    Gear::Vec3 v;
    if (!phys.ballisticVelocityGet(speed, own, eye, gn, &v)) {  // vt+0x108
        const f32 dx = eye.x - own.x, dy = eye.y - own.y, dz = eye.z - own.z;
        const f32 inv = 1.0f / std::sqrt(dx * dx + dy * dy + dz * dz);
        v = {dx * inv * speed, dy * inv * speed, dz * inv * speed};
    }

    const ProjectileAttack attack;  // 0x1004D4E0
    const f32 inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    proj->launchBy({v.x * inv, v.y * inv, v.z * inv}, m, 1.0f, attack, nullptr, v, zombie);  // vt+0x7C
    launched_ = true;
}

namespace {
// (playGeneric, 0x10092E90 then 0x10091DB0 and 0x10253F60, is the one above: the spit's and the scream's copies were the same)

// 0x10090330: the reference's object's actor
Entity* targetEntity(OBJRef* ref) { return entityOfRef(ref); }
}  // namespace

void BehaviourScream::enter(bool resumed) {
    // 0x100AD010
    sub_.release();
    if (resumed) {
        target_ = nullptr;
        return;
    }

    playGeneric(*owner_, sub_, 0x20003A);
    phase_ = 0;
    if (auto* zombie = dynamic_cast<BunnyActor*>(owner_))  // 0x100987C0
        if (BaseEnemy_Puppet* p = zombie->body()) p->effects().screamBurstStart();
}

i32 BehaviourScream::update(f32, bool abort) {
    // 0x100AD230
    if (abort) return kAborted;
    if (!target_ || !g_AIFunctionTable->SCR_ObjRefResolve(target_)) return kFailed;
    Entity* target = targetEntity(target_);
    if (!target) return kFailed;
    i32 result = kRunning;
    bool signal = false;

    if (phase_ == 0) {
        if (sub_.ended()) {  // 0x100A14D0
            if (sub_.succeeded()) {  // 0x100A1460
                playGeneric(*owner_, sub_, 0x20003B);
                phase_ = 1;
            } else {
                sub_.release();
                result = kFailed;
            }
        }
    } else if (phase_ == 1) {
        if (!sub_.ended()) {
            // The cry's hit window: its first puppet's list 1001 live (+0x144)
            const Puppet* p = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
            signal = p && p->hitSignal();
        } else {
            signal = sub_.succeeded();
            result = signal ? kDone : kFailed;
            sub_.release();
        }

        if (!screamed_ && signal) {
            screamed_ = true;
            scream();
        }
    }

    // Facing and looking at the target (0x10259FC0.., 0x1025A4E0 twice, 0x1025B880)
    EntityCommand c;
    c.sight.entity(target);
    c.look.entity(target);
    owner_->commandSubmit(c);

    return result;
}

void BehaviourScream::exit(bool aborted) {
    // 0x100AD130
    if (aborted)  // 0x100987E0
        if (auto* zombie = dynamic_cast<BunnyActor*>(owner_))
            if (BaseEnemy_Puppet* p = zombie->body()) p->effects().screamBurstStop();
    if (!sub_.null() && !sub_.ended()) sub_.kill(false);  // 0x10097990(.., 0)
    sub_.release();
}

void BehaviourScream::scream() {
    // 0x100AD230's scream
#pragma clang fp contract(off)
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // His listed spawners (0x100AD8C0); one of them gone: nothing at all
    std::vector<OBJ*> list;
    if (!zombie->screamerSpawners(list)) return;
    u32 n = zombie->screamerSpawnCount();  // +0x56C m_Screamer_NbZombiToSpawn
    if (n < list.size()) {
        // The nearest him first (0x100ACE50 over 0x100AC580: MSVC's sort, an introsort whose
        // insertion sort takes 32 entries or fewer, Rabbids/Library/MsvcAlgorithm.h), by the 3D distance
        // to his object
        const Gear::Vec3 at = zombie->object->posGet();
        auto distance = [&](OBJ* o) {
            const Gear::Vec3 p = o->posGet();
            const f32 dz = p.z - at.z, dy = p.y - at.y, dx = p.x - at.x;
            return std::sqrt(dy * dy + dx * dx + dz * dz);
        };

        msvcSort(list.begin(), list.end(), [&](OBJ* a, OBJ* b) { return distance(a) < distance(b); });
    } else {
        n = u32(list.size());
    }

    // The first n copied at their spawner's position (OBJ_DuplicatePosSet) and applied (vt+0x6C),
    // marked a screamer's (+0x16C), kept (0x100AD830), while his copies are fewer than his maximum
    for (u32 i = 0; i < n; i++) {
        if (!(zombie->screamerCopyCount() < zombie->screamerMax())) break;
        OBJ* model = list[i];
        const Gear::Vec3 pos = model->posGet();
        OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);

        if (!copy) continue;
        ai.OBJ_ControlApplySet(copy, 1);
        if (AI_Spawner_Template* s = instanceOf<AI_Spawner_Template>(copy)) s->screamerSpawnSet();  // 0x100931F0
        zombie->screamerCopyAdd(copy);
    }

    // The sleepers within m_Screamer_AwakeSleepersRadius (the enemy manager's 0x10291D10, 2D) whose
    // first puppet lies (category 6) wake (0x100963E0)
    if (EnemyManager* m = EnemyManager::instance())
        for (Actor* a : m->actorsWithin(zombie->object->posGet(), zombie->screamerAwakeRadius())) {
            const Puppet* first = a->puppet() ? a->puppet()->puppetOfKind(0) : nullptr;
            if (!first || !first->category(6)) continue;
            if (auto* b = dynamic_cast<BunnyActor*>(a)) b->sleeperWake();
        }

    // The first player (0x102DB610): a paf 0x200000, no damage, from the screamer, along the screamer to the
    // player, at his position, on his first puppet's object (OBJ_MdfByRankGet(0), 0x10010780)
    PlayableActor* pa = nullptr;
    if (PlayerManager* pm = PlayerManager::instance())
        for (int i = 0; i < 4 && !pa; i++)
            if (Player* p = pm->slot(i); p && p->state == 0 && p->actor) pa = p->actor;
    if (!pa) return;
    const Gear::Vec3 pp = pa->object->posGet();
    const Gear::Vec3 sp = zombie->object->posGet();
    const Gear::Vec3 dir{pp.x - sp.x, pp.y - sp.y, pp.z - sp.z};
    const Puppet* first = pa->puppet() ? pa->puppet()->puppetOfKind(0) : nullptr;

    if (!first) return;
    pafMessageSend(ai.OBJ_MdfByRankGet(first->object, 0), 0x200000, dir, 0.0f, 0.0f, owner_, pp, -1, 0, 0,
                   DamageInfoBodyPart{}, nullptr);
}

namespace {
constexpr i32 kHitTeleport = 0x8002F;  // 602 HIT_TELEPORT

// 0x1006E130(object, 0) on the reference's object: its entity, none when it's an actor with no
// health left
Entity* livingEntity(OBJRef* ref) {
    Entity* e = entityOfRef(ref);
    if (!e) return nullptr;

    // vt+0xAC
    if (const auto* a = dynamic_cast<const Actor*>(e->actorGet()); a && a->health() <= 0.0f) return nullptr;
    return e;
}

// 0x1008D830: every MOTION component (class 0x44) of the object on or off
void motionApply(OBJ* object, bool on) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.OBJ_MdfCountGetByType(object, 0x44);
    for (i64 i = 0; i < n; i++)
        if (MDF* m = ai.OBJ_MDFGet(object, 0x44, i)) ai.MDF_ControlApplySet(m, on ? 1 : 0);
}
}  // namespace

void BehaviourJammerTeleport::enter(bool) {
    // 0x100A5EA0
    goneClock_ = -1.0f;
    whisperClock_ = -1.0f;
    if (Puppet* p = owner_->puppet()) {
        p->stopAction(p->actions().action());  // 0x1025BFC0(+0xE8)
        p->playGenericAction(kHitTeleport, false, false, 0);  // 0x1025BF90(0x8002F, 0, 0)
    }

    owner_->followModeSet(2);  // +0x1A4
}

void BehaviourJammerTeleport::vanish() {
    // 0x100A5FE0's first branch, once the reaction's over
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (Puppet* p = owner_->puppet()) p->stopGenericAction(kHitTeleport);  // 0x1025BFE0
    owner_->followModeSet(0);
    goneClock_ = 0.0f;
    whisperClock_ = 0.0f;
    BaseEnemy_Puppet* body = zombie ? zombie->body() : nullptr;  // vt+0xA4
    if (!body) return;

    // Her body's parts hidden (0x1027B7F0(0x7F, 0): the first that matches only), her look off
    // without the hum's stop (0x10268530(0)), her object unrendered (vt+0x74(0)), her soft collision
    // (vt+0xE0, 0x10012C80(0)) and her MOTION bodies (0x1008D830(0)) off. (0x10268370(1), the
    // projectiles stuck in her hidden: [I] none kept)
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->partsShow(0x7F, false);
    body->effects().jammerLookSet(false, false);
    body->object->controlRenderSet(false);
    if (sharedLib::SoftCol* s = body->softColGet()) s->applySet(false);
    motionApply(body->object, false);

    // The ghost runs off toward the living target (its object less hers), else along her body's
    // sight (0x10268630); her disappearing voice (item 0x39, Zmb_Nrs_N1_Sfx_Teleport_Disappear, on
    // her untracked list +0x18C)
    Gear::Vec3 dir;
    if (Entity* t = livingEntity(target_)) {
        const Gear::Vec3 a = owner_->object->posGet(), b = t->object->posGet();
        dir = {b.x - a.x, b.y - a.y, b.z - a.z};
    } else {
        dir = body->object->sightGet();
    }

    body->effects().ghostMake(dir);
    body->playSoundAt(0x39, body->wetSoundList(), body->object, -1, -1, 0);  // 0x10274E90
}

void BehaviourJammerTeleport::reappear() {
    // 0x100A5FE0's reappearance
#pragma clang fp contract(off)
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    BaseEnemy_Puppet* body = zombie ? zombie->body() : nullptr;
    if (body) body->effects().ghostDestroy();  // 0x10268930
    Entity* t = livingEntity(target_);
    Gear::Vec3 pos = owner_->object->posGet();
    Gear::Vec3 sight = owner_->object->sightGet();

    // Her teleport points (0x100A5E40, A+0xCB0). With a target that's a player's actor: those
    // farther than m_JammerTeleportPointsRadiusMin (A+0x498) from it and off its view
    // (CAM_View3Dto2D: behind, or x or y outside [0, 1]; [I] the player's viewport is 0), else
    // every one; one drawn by the generator (0x10046D90), its position and sight
    std::vector<OBJ*> points = zombie ? zombie->jammerPointObjects() : std::vector<OBJ*>{};
    if (!points.empty()) {
        auto* pa = t ? dynamic_cast<PlayableActor*>(t->actorGet()) : nullptr;
        if (pa && pa->player()) {
            const Gear::Vec3 tp = t->object->posGet();
            const f32 minR = zombie->jammerPointsRadiusMin();
            std::vector<OBJ*> kept;

            for (OBJ* o : points) {
                const Gear::Vec3 pp = o->posGet();
                const f32 dx = pp.x - tp.x, dy = pp.y - tp.y, dz = pp.z - tp.z;
                const f32 d = std::sqrt(dy * dy + dx * dx + dz * dz);

                if (!(minR < d)) continue;
                Gear::Vec3 v{};
                g_AIFunctionTable->CAM_View3Dto2D(0, &pp, &v);
                if (v.z < 0.0f || v.x < 0.0f || 1.0f < v.x || v.y < 0.0f || 1.0f < v.y) kept.push_back(o);
            }

            if (!kept.empty()) points = std::move(kept);
        }

        OBJ* pick = points[size_t(randomRange(0, i32(points.size())))];
        pos = pick->posGet();
        sight = pick->sightGet();
    }

    // Facing the target (3D, normalised) when it's away from the point, else her own sight
    if (t) {
        const Gear::Vec3 tp = t->object->posGet();
        const f32 x = tp.x - pos.x, y = tp.y - pos.y, z = tp.z - pos.z;
        if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y) || 0.0001f < std::fabs(z)) {
            const f32 k = 1.0f / std::sqrt(x * x + y * y + z * z);
            sight = {k * x, k * y, k * z};
        } else {
            sight = owner_->object->sightGet();
        }
    }

    owner_->placeAt(pos, sight, {0, 0, 1}, true, false, true, true);  // 0x1025C8C0(.., 1, 0, 1, 1)
    if (body) {
        // Her look back without the hum (0x10268420(0)), her appearing voice (item 0x38,
        // Zmb_Nrs_N1_Sfx_Teleport_Appear_Temp) and the flash (0x102685F0)
        body->effects().jammerLookSet(true, false);
        body->playSoundAt(0x38, body->wetSoundList(), body->object, -1, -1, 0);
        body->effects().teleportFlash();
    }
}

i32 BehaviourJammerTeleport::update(f32 dt, bool abort) {
    // 0x100A5FE0
#pragma clang fp contract(off)
    if (abort) return kAborted;
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (goneClock_ < 0.0f) {
        Puppet* p = owner_->puppet();
        if (p && p->actions().genericDone(kHitTeleport)) vanish();  // 0x1025BEA0
        return kRunning;
    }

    goneClock_ = goneClock_ + dt;
    whisperClock_ = dt + whisperClock_;
    if (zombie && zombie->jammerReappearIn() + zombie->jammerReappearTime() < goneClock_) {
        reappear();
        return kDone;
    }

    if (1.0f < whisperClock_) {
        // Each second her presence's whisper (item 0x37, Zmb_Nrs_N1_Vox_Teleport_PresenceOff) from
        // a teleport point drawn by the generator
        whisperClock_ = 0.0f;
        const std::vector<OBJ*> points = zombie ? zombie->jammerPointObjects() : std::vector<OBJ*>{};
        if (!points.empty()) {
            OBJ* pick = points[size_t(randomRange(0, i32(points.size())))];
            if (BaseEnemy_Puppet* body = zombie->body()) body->playSoundAt(0x37, body->wetSoundList(), pick, -1, -1, 0);
        }
    }

    return kRunning;
}

void BehaviourJammerTeleport::exit(bool) {
    // 0x100A5F00
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;
    zombie->jammerDrawsAfterTeleport();  // +0xCC8, +0xCCC
    BaseEnemy_Puppet* body = zombie->body();
    if (!body) return;

    // Her object rendered (vt+0x74(1)), her soft collision (0x10012C80(1)) and MOTION bodies
    // (0x1008D830(1)) back; (0x10268370(0): [I] none kept); her parts shown (0x1027B7F0(0x7F, 1));
    // the ghost ended (0x10268930)
    body->object->controlRenderSet(true);
    if (sharedLib::SoftCol* s = body->softColGet()) s->applySet(true);
    motionApply(body->object, true);
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->partsShow(0x7F, true);
    body->effects().ghostDestroy();
}

}  // namespace Rabbids
