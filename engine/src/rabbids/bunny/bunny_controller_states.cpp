#include <cmath>
#include <limits>

#include "gear/log.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/behaviours/bunny/behaviour_environment_grab.h"
#include "rabbids/behaviours/bunny/behaviour_grab.h"
#include "rabbids/behaviours/bunny/behaviour_punch.h"
#include "rabbids/behaviours/bunny/behaviour_wait_upright.h"
#include "rabbids/behaviours/bunny/behaviour_prepare_attack.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/behaviours/bunny/behaviour_chase.h"
#include "rabbids/behaviours/bunny/behaviour_generic_action.h"
#include "rabbids/behaviours/bunny/behaviour_move_and_play.h"
#include "rabbids/behaviours/bunny/behaviour_path_move.h"
#include "rabbids/behaviours/bunny/behaviour_scripted_move.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/bunny/bunny_controller.h"
#include "rabbids/class_registration.h"
#include "rabbids/curves.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/gpe/crouch_area.h"
#include "rabbids/gpe/ladder.h"
#include "rabbids/interfaces.h"
#include "rabbids/random.h"

// The zombie's brain's states (rabbids/bunny/bunny_controller.h; docs/gameplay/zombies.md 4.4).
namespace rabbids {

namespace {
// An entity counts as a target while it isn't a dead playable actor (the states' test)
bool targetable(const Entity* e) {
    if (!e) return false;
    const Entity* p = const_cast<Entity*>(e)->zd_PlayableGet();
    return !p || static_cast<const Actor*>(p)->alive();
}

std::unique_ptr<zd_BehaviourGenericAction> genericAction(i32 id, i32 generic, const zd_EntityCommand& cmd, bool b1,
                                                         bool b2, f32 duration) {
    // The table's factory (0x1025D300: the id's class, the not-upright wait's for 0x31) then
    // 0x10263860
    std::unique_ptr<zd_BehaviourGenericAction> b;
    std::unique_ptr<zd_Behaviour> made = zd_BunnyBehaviourTable().create(id);
    if (auto* g = dynamic_cast<zd_BehaviourGenericAction*>(made.get())) {
        made.release();
        b.reset(g);
    } else {
        b = std::make_unique<zd_BehaviourGenericAction>(id);
    }

    b->configure(generic, -1, cmd, b1, b2, duration);
    return b;
}

// The game option "passive AI" (0x100B8F00, 0x100B4880): the game flow's flag 8 without flag 0x40 (the versus
// modes'). The flag is set while the game flow is in its life-end state (0x1019E860, entered at the player's
// death), so the zombies that lost their target stand idle meanwhile.
bool passiveAI() {
    const zd_GameFlow* flow = zd_GameFlow::instance();
    const u32 flags = flow ? flow->flags() : 0;
    return (flags & 0x40u) == 0 && (flags & 0x8u) != 0;
}

f32 randomBetween(f32 lo, f32 hi) {
    // (hi − lo) × the random table's next + lo
    return (hi - lo) * g_zd_RandomTable.next() + lo;
}
}  // namespace

// --- 0x12: interrupted ---

void zd_BunnyController::interruptedEnter() {
    // 0x100B7D20: the behaviour killed for good, the handle released
    if (handle_.null()) return;
    handleKill(true);
}

// --- 7: idle ---

void zd_BunnyController::idleEnter() {
    // 0x100B8F00
    if (passiveAI()) {
        // The game option's passive AI (bit 3 without bit 6 of [DAT_10379E8C+0x10CC]+0x84): stand still
        // with generic action 0x10001, looking nowhere (the DLL's lookups of the target's AI instance have
        // no effect), and no idle timer runs (-1), so the zombie stays until something interrupts it
        commandStay();
        start(genericAction(0, 0x10001, command_, false, true, 0.0f));
        idle_[0] = idle_[1] = idle_[2] = -1.0f;

        return;
    }

    idle_[0] = g_zd_RandomTable.next() + actor_.idleExtra();
    idle_[1] = idle_[0] + 5.0f;
    idle_[2] = idle_[1] + 5.0f;
    actor_.idleExtraSet(1.0f);
    if (idle_[0] <= 0.0f) {
        if (handle_.null() || handle_.ended()) return;
        handle_.kill(false);
        handle_.release();
        return;
    }

    commandStay();

    // The head looks at the target (C+0x108, the command's look) or the point
    if (Entity* t = zd_EntityOfRef(target_); t && targetable(t))
        command_.look.entity(t);
    else if (pointValid_)
        command_.look.face(point_);
    const i32 mode = target(true) || fresh(0x3113) ? 1 : 4;
    auto b = genericAction(0, 0x10000, command_, false, false, 0.0f);
    b->modeSet(mode);
    start(std::move(b));
}

void zd_BunnyController::idleUpdate(f32 dt) {
    // 0x100B6730
    for (f32& t : idle_)
        if (0.0f < t) {
            f32 v = t - dt;
            if (0.0f <= -v) v = 0.0f;
            t = v;
        }
    const bool waited = idle_[1] == 0.0f || !actor_.blocked(false, true, false);
    if (!(idle_[0] == 0.0f && waited)) return;
    bool go;
    if (Entity* t = bestTarget(true, true); !t) {
        go = 1e-07f <= actor_.roamingRadius();
    } else if (idle_[2] == 0.0f) {
        idle_[0] = 1.0f;
        go = true;
    } else {
        // 0x100B43F0: reachable (a spitter, or within m_DistanceThresholdForPrepareGrab, or a
        // complete path)
        bool reachable = true;
        const core::Vec3 a = actor_.object->zd_PosGet(), p = t->object->zd_PosGet();
        const f32 x = p.x - a.x, y = p.y - a.y, z = p.z - a.z;
        const f32 x2 = x * x;

        if (!actor_.spitter() && actor_.prepareGrabDistance() <= std::sqrt(y * y + x2 + z * z)) {  // (+0xCD8 first)
            reachable = false;
            if (navigation::zd_Path* path = g_navigation_Interface ? g_navigation_Interface->zd_PathNew() : nullptr) {
                navigation::zd_PathRequest req;  // 0x10093AF0
                req.start = a;
                req.dest = p;
                req.layer = actor_.pathFindLayer();
                req.areaMask = actor_.pathAreaMask();
                req.partial = 0;
                req.linkTypeLow = actor_.pathLinkTypes() | 1u;
                req.radius = 0.5f;
                reachable = path->zd_Compute(&req) == 0;
                path->zd_Release();
            }
        }

        idle_[0] = 1.0f;
        go = reachable;
    }

    if (go) machine_.dispatch(0x12);
}

// --- 0x11: active ---

void zd_BunnyController::activeEnterExit() {
    // 0x100B6A60: the jammer's re-attack cleared (+0x15C −1, +0x160 released)
    reappear_ = -1.0f;
    reappearTarget_ = nullptr;
}

void zd_BunnyController::activeUpdate(f32 dt) {
    // 0x100B4590 (bunny_controller_teleport.cpp)
    reattackUpdate(dt);
}

// --- 0x19: decide ---

void zd_BunnyController::hubUpdate() {
    // 0x100B4880
    if (!handle_.null() && !handle_.ended()) handleKill(true);
    BaseEnemy_Puppet* body = actor_.body();
    const bool notUprightNow = body && !(body->category(0) || body->category(4));
    bool notUpright = notUprightNow;
    bool react = !noReact_ && body && !body->category(4) && !body->category(2) && actor_.detectorType() != 2;

    noReact_ = false;
    if (machine_.active(0x15)) return;  // 0x10013AC0

    // (the wolf trap, A+0xE45 with +0x154: [I] not mirrored, never caught)
    if (phase_ < actor_.phases().size()) {
        machine_.dispatch(0xB);
        return;
    }

    const bool isFresh = fresh(0x3113);
    react = react && isFresh;
    i32 ev = 0xE;
    if (react) {
        const u32 stim = actor_.perceived();
        if (stim & 0x2000) {
            react = false;
        } else if (stim & 0x112) {
            ev = 0xF;
            roamCentreReset_ = true;
        }

        if (body && body->category(6)) {
            if (stim & 0x10) {
                react = false;
                notUpright = true;
            } else {
                ev = 0x10;
            }
        }
    }

    if (isFresh || !pointValid_) {
        pointValid_ = actor_.pointGet(&point_);  // 0x100B0390
        pointStimulus_ = actor_.perceived();
    }

    Entity* best = bestTarget(true, true);
    targetSet(nullptr);
    if (best && targetable(best)) targetSet(best);
    Entity* alive = target(true);
    if (!alive) {
        if (!pointValid_ && 1e-07f <= actor_.roamingRadius()) {
            if (roamCentreReset_) actor_.roamingCenterReset();  // 0x10097810
            roamCentreReset_ = false;
            actor_.roam();  // 0x10096480
            react = react && fresh(0x3113);
            pointValid_ = actor_.pointGet(&point_);
            pointStimulus_ = actor_.perceived();
        }
    } else {
        point_ = alive->object->zd_PosGet();
    }

    if (react) {
        machine_.dispatch(ev);
        return;
    }

    if (notUpright) {
        machine_.dispatch(0x11);
        return;
    }

    if (!alive) {
        if (!pointValid_ || passiveAI()) {  // (the passive AI option: the game flow's life-end state)
            actor_.idleExtraSet(1.0f);
            machine_.dispatch(8);
            return;
        }

        machine_.dispatch(7);
        return;
    }

    if (pointStimulus_ == 0x1000 && alive->type() == 0x22) {
        // A lure (an interest point's entity of type 0x22 with an AI, 0x1006E130): [I] none here
        return;
    }

    machine_.dispatch(6);
}

// --- 0xA: the scripted phases ---

void zd_BunnyController::phaseEnter() {
    // 0x100B8980 -> 0x100B2570
    phaseStart();
}

void zd_BunnyController::phaseStart() {
    // 0x100B2570
#pragma clang fp contract(off)
    const auto& phases = actor_.phases();
    if (phase_ >= phases.size()) return;
    const zd_ScriptPhase& ph = phases[phase_];
    const core::Vec3 pos = actor_.object->zd_PosGet();
    core::Vec3 dest = pos;
    core::Vec3 destSight{};

    if (zd_OBJ* o = ph.destination ? g_AIFunctionTable->SCR_ObjRefResolve(ph.destination) : nullptr) {
        dest = o->zd_PosGet();
        destSight = o->zd_SightGet();
    }

    core::Vec3 d{dest.x - pos.x, dest.y - pos.y, 0.0f};
    if (std::fabs(d.x) <= 0.0001f && std::fabs(d.y) <= 0.0001f) d = actor_.object->zd_SightGet();
    const f32 inv = 1.0f / std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
    d = {inv * d.x, inv * d.y, inv * d.z};
    command_.reset();
    command_.goToValue(dest, 0.0001f, 0.0f);
    command_.speed.value1(ph.speed);  // 0x1025A590
    command_.sight.direction(d);

    // The wait animation: one of the phase's, drawn with the generator; 0x10000 without
    i32 anim = 0x10000;
    if (!ph.waitAnims.empty()) {
        const i32 n = i32(ph.waitAnims.size());
        anim = ph.waitAnims[size_t(i32(g_zd_Random.step()) % n)];
    }

    const bool attack = anim == 0x4000008 || (u32(anim) & 0x5000000u) == 0x5000000u;
    noReact_ = attack;
    phaseReact_ = !attack;
    phaseTime_ = 0.0f;
    if (anim == 0x4000008) {
        // A punch at the best target (beh 0x4E, 0x100A11D0): [I] not mirrored (package 9)
        LOG_WARN("zombie: a scripted phase's punch (0x4000008) isn't mirrored");
        return;
    }

    auto b = std::make_unique<zd_BehaviourScriptedMove>();
    b->configure(command_, 0, anim, ph.stance, ph.ragdoll, destSight, phase_);  // 0x100ADED0
    start(std::move(b));
}

void zd_BunnyController::phaseUpdate() {
    // 0x100B58A0
    phaseTime_ = phaseTime_ + g_AIFunctionTable->TIME_GetDT();
    const auto& phases = actor_.phases();
    BaseEnemy_Puppet* body = actor_.body();
    bool next = handle_.null();

    if (!handle_.null()) {
        if (!handle_.ended()) {
            // 0x100B5954: the puppet's current item has custom bit 8 (customFlags, vt+0x118), its signal list
            // 1008 is live (+0x145), the actor isn't crossing a link (+0x2C6, 0x10255390(0)) and the puppet is
            // on the ground (vt+0x164: +0x234 > 0): the item is cut, and the phase goes on as if it had ended
            const bool cut = body && (body->customFlags() & 8u) != 0 && body->signal1008() && !actorCrossing(false) &&
                             body->onGround();
            if (!cut) {
                if (actorCrossing(true)) return;
                if (phaseReact_ && fresh(0x3113)) {
                    machine_.dispatch(0x19);
                    return;
                }

                if (phase_ != phases.size() - 1) return;
                if (!body || body->actions().generic() != 0x10000) return;
                if (body->category(6) || body->category(7)) return;
                if (actor_.roamingRadius() < 1e-07f) return;
                machine_.dispatch(0x19);

                return;
            }
        }

        // Ended (or cut): on to the next phase once it succeeded, or the puppet is on the ground (0x100B5AB0:
        // vt+0x164), or the phase is cut on a hit
        if (!handle_.succeeded() && !(body && body->onGround()) &&
            !(phase_ < phases.size() && phases[phase_].cutAnimOnHit))
            return;
        phase_ = phase_ + 1;
        if (phases.size() <= phase_ && actor_.phasesLoop()) phase_ = 0;

        // (m_Trigger_ScriptedPhaseLoop's test, 0x1001D070 / 0x102FE8D0: the three BunnyActor objects' trigger is empty, so true)
        next = true;
    }

    if (next && phase_ < phases.size()) {
        phaseStart();
        return;
    }

    home_ = actor_.object->zd_PosGet();
    machine_.dispatch(0x19);
}

void zd_BunnyController::phaseExit() {
    // 0x100B6940: the phases done for good once left
    phase_ = u32(actor_.phases().size());
}

// --- 6: go to a point (roam, investigate) ---

void zd_BunnyController::goToEnter() {
    // 0x100B8990: vt+0x14's behaviour started, the target dropped
    start(goToBehaviour());
    targetSet(nullptr);
}

std::unique_ptr<zd_Behaviour> zd_BunnyController::goToBehaviour() {
    // vt+0x14 (0x100B00A0)
#pragma clang fp contract(off)
    const core::Vec3 pos = actor_.object->zd_PosGet();
    const core::Vec3 p = pointValid_ ? point_ : pos;
    if (actor_.perceived() == 0) {
        // The roaming growl: voice item 3 on the puppet's list (0x10274E90)
        roamVoice_ = true;
        if (Puppet* body = actor_.puppet()) body->playSound(3, body->ownSounds(), -1, -1, 0);
    } else {
        roamCentreReset_ = true;
    }

    core::Vec3 d{p.x - pos.x, p.y - pos.y, 0.0f};
    if (std::fabs(d.x) <= 0.0001f && std::fabs(d.y) <= 0.0001f) d = actor_.object->zd_SightGet();
    const f32 inv = 1.0f / std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
    d = {inv * d.x, inv * d.y, inv * d.z};
    command_.reset();
    command_.goToValue(p, 0.2f, 0.0f);
    command_.speed.factor2(1.0f);
    core::Vec3 waitSight;
    f32 waitTime = 0.0f;
    if (actor_.waitGet(&waitSight, &waitTime)) {  // 0x10258380
        command_.sight.direction(waitSight);
        lookAround_ = waitTime;
    } else {
        command_.sight.direction(d);
    }

    const bool run = (pointStimulus_ & 0x113113u) != 0;
    armed_ = true;
    if (run) noReact_ = true;
    auto b = std::make_unique<zd_BehaviourPathMove>(0x11);
    b->configure(command_, run ? 1 : 0, false);  // 0x100A7E00(cmd, run, 0)

    return b;
}

void zd_BunnyController::goToUpdate() {
    // 0x100B5C00
    if (!handle_.succeeded()) {
        if (actorCrossing(true)) return;
        if (pointValid_) {
            if (!fresh(0x3113)) return;
            if (actor_.perceived() == 0x1000) return;
        }

        if (roamVoice_) {
            roamVoice_ = false;
            if (Puppet* body = actor_.puppet()) soundListStop(body->ownSounds());  // 0x10274FF0
        }
    } else {
        if (roamVoice_) {
            roamVoice_ = false;
            if (Puppet* body = actor_.puppet()) soundListStop(body->ownSounds());
        }

        if (armed_) {
            // Arrived: a look around for the interest point's wait, else 5 s
            armed_ = noReact_ = false;
            f32 duration = 5.0f;
            if (0.0f <= lookAround_) {
                duration = lookAround_;
                lookAround_ = -1.0f;
            }

            start(genericAction(0, 0x10000, command_, false, true, duration));
            return;
        }
        // (an interest point's habituation, 0x10257CA0 on stimulus 0x1000: package 8)
    }

    pointValid_ = false;
    pointStimulus_ = 0;
    actor_.roamPointClear();  // 0x100986D0
    machine_.dispatch(0x19);
}

void zd_BunnyController::goToExit() {
    // 0x100B6960: the point forgotten when the move failed, or was aborted without a stimulus of
    // 0x113113
    if (handle_.null()) return;
    if (!handle_.failed()) {                                 // 0x100AFDD0
        if (!handle_.aborted()) return;                      // 0x100AFD60
        if (pointStimulus_ & 0x113113u) return;
    }

    pointValid_ = false;
    pointStimulus_ = 0;
    actor_.roamPointClear();
}

// --- 5: engage ---

void zd_BunnyController::engageEnter() {
    // 0x100B6FF0 -> vt+0x18 (0x100AFE40)
    actor_.roamingRadiusAfterAttack();  // m_RoamingRadius = m_RoamingRadiusAfterAttack
    commandStay();
    Entity* t = zd_EntityOfRef(target_);
    if (t && targetable(t)) {
        command_.goToEntity(t, 0.0001f);  // 0x1025A380
        command_.sight.entity(t);
        command_.look.entity(t);
    } else if (pointValid_) {
        command_.goToValue(point_, 0.2f, 0.0f);
        command_.sight.face(point_);
        command_.look.face(point_);
    }

    armed_ = true;
    auto b = std::make_unique<zd_BehaviourChase>();
    b->configure(command_, 1, true);  // 0x100A1160
    start(std::move(b));
}

void zd_BunnyController::engageUpdate() {
    // 0x100B4860
    if (!actorCrossing(true)) engageDecide();  // vt+0x1C
}

void zd_BunnyController::engageDecide() {
    // 0x100B3160
#pragma clang fp contract(off)
    Entity* tgt = target(true);
    Entity* best = bestTarget(true, true);
    BaseEnemy_Puppet* body = actor_.body();

    if (!tgt || tgt != best) {
        if (!body || !body->category(3)) {
            if (!handle_.null()) handleKill(false);
            handle_.release();
            machine_.dispatch(0x19);
            return;
        }
    }

    if (tgt && !handle_.null() && armed_) {
        const core::Vec3 a = actor_.object->zd_PosGet();
        const core::Vec3 p = tgt->object->zd_PosGet();
        f32 dx = p.x - a.x, dy = p.y - a.y;
        const f32 dz = p.z - a.z;
        const f32 d = std::sqrt(dx * dx + dy * dy + dz * dz);

        // The facing: the 2D cosine between the actor's sight and the way to the target
        const core::Vec3 s = actor_.object->zd_SightGet();
        const f32 inv = 1.0f / d;
        const f32 fx = inv * dx, fy = inv * dy;
        f32 facing = 0.0f;

        if ((1e-07f < std::fabs(s.x) || 1e-07f < std::fabs(s.y)) &&
            (1e-07f < std::fabs(fx) || 1e-07f < std::fabs(fy))) {
            const f32 s2 = s.x * s.x;
            const f32 si = 1.0f / std::sqrt(s.y * s.y + s2);
            const f32 fi = 1.0f / std::sqrt(fy * fy + fx * fx);

            facing = fy * fi * s.y * si + fx * fi * s.x * si + fi * 0.0f * si * 0.0f;
        }

        const bool crawling = body && body->category(4);
        PlayableActor* player = nullptr;
        bool hitOk = false, canGrab = false;

        if (tgt->type() == 0x15) {
            hitOk = static_cast<Actor*>(tgt)->alive();  // the target's +0x1B4 > 0

            // The target's playable actor (its actor, vt+0xAC, then vt+0x12C)
            if (Entity* ta = tgt->zd_ActorGet()) player = dynamic_cast<PlayableActor*>(ta->zd_PlayableGet());

            // 0x100B3541: 0x100DCF70(this zombie) gates every attack decision below (the punch, the
            // grab, the crouch-area and ladder grabs). The player is free to be attacked only when
            // it isn't held (+0xE4F), no other zombie holds its grabber or puncher slot
            // (+0xE50, +0xE54), the last grab's invincibility is over (+0xE60) and its first-person
            // puppet takes pafs. Otherwise the zombie waits in reach (the branch after the attacks)
            canGrab = player && player->attackable(actor_.object);

            // Then the anxious voice (0x100B38E6): 0x100B2DA0 with this zombie's actor
            if (player) player->zd_EnemyAttackFeedback(actor_);
        }

        // The spitter (0x100B38FC, bunny_controller_spit.cpp)
        if (engageSpit(tgt, d, crawling, hitOk)) return;
        if (canGrab) {
            if (player && hitOk && tryEnvironmentGrab(*player, crawling)) return;
            if (actor_.prepareGrabDistance() <= d || !hitOk || facing <= 0.7f ||
                actor_.avoidHeightMinPunch() <= std::fabs(dz)) {
                if (actor_.isRunning(0x1D)) return;
                machine_.dispatch(0xC);
                machine_.dispatch(6);
                return;
            }

            // The sweep: a 0.2 m sphere from 1 m (0.5 crawling) above the actor's feet to 1 m (0.5 in
            // a crouch area) above the target's, both at the higher one
            core::Vec3 from{a.x, a.y, a.z + (crawling ? 0.5f : 1.0f)};
            f32 toZ = p.z + 1.0f;
            if (dz <= 0.0f)
                toZ = toZ - dz;
            else
                from.z = from.z + dz;
            const core::Vec3 delta{p.x - from.x, p.y - from.y, toZ - from.z};
            physics::Interface& phys = *g_physics_Interface;
            physics::zd_QueryParams* q = phys.zd_QueryParamsNew();  // 0x10062230
            physics::zd_SphereSweep* sw = phys.zd_SphereSweepNew();

            sw->zd_Set(0.2f, &from, &delta);
            q->zd_IgnoreObject(actor_.object);
            if (body) q->zd_IgnoreObject(body->object);

            // The target's playable actor (its actor, vt+0xAC, then vt+0x128: the player's itself,
            // none for a zombie's target): the objects of its puppets of kinds 1 and 2 (vt+0x94:
            // the first-person puppet, which answers any kind, with the capsule the default mask
            // meets by 0x2000); its grabber's and puncher's (+0xE50, +0xE54) puppets' objects
            if (Entity* ta = tgt->zd_ActorGet())
                if (Entity* pa = ta->zd_PlayableGet()) {
                    if (Puppet* pp = pa->puppet()) {
                        Puppet* p1 = pp->puppetOfKind(1);
                        Puppet* p2 = pp->puppetOfKind(2);
                        if (p1) q->zd_IgnoreObject(p1->object);
                        if (p2) q->zd_IgnoreObject(p2->object);
                    }

                    if (player) {
                        // The zombies holding its slots: each one's actor (0x10090330) and its first
                        // puppet's object (vt+0x94(0))
                        for (zd_OBJ* holder : {player->grabber(), player->puncher()}) {
                            Actor* h = holder ? instanceOf<Actor>(holder) : nullptr;
                            Puppet* hp = h && h->puppet() ? h->puppet()->puppetOfKind(0) : nullptr;
                            if (hp) q->zd_IgnoreObject(hp->object);
                        }
                    }
                }
            sw->zd_Commit();  // 0x10064DA0(4, world 0)
            q->zd_Commit();
            physics::zd_Result* res = phys.zd_CastSphereSweepWorld(0, phys.zd_WorldGet(0), sw, 4, q);
            phys.zd_QueriesRun(0);
            bool clear = !res || res->zd_CountGet() == 0;
            if (res && res->zd_CountGet() == 1) {
                // One hit on a zombie's body (a rabbids::BunnyPuppet, 0x1002DCE0) doesn't count
                const physics::zd_CastHit* h = res->zd_HitGet(0);
                zd_OBJ* o = h ? h->zd_ObjectGet() : nullptr;
                zd_MDF* m = o ? g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0) : nullptr;

                clear = m && dynamic_cast<BunnyPuppet*>(g_ai_EngineInterface->zd_ModelGet(m));
            }

            if (res) phys.zd_ResultRelease(res);
            phys.zd_SphereSweepRelease(sw);
            phys.zd_QueryParamsRelease(q);
            if (!clear) {
                if (actor_.isRunning(0x1D)) return;
                machine_.dispatch(0xC);
                machine_.dispatch(6);
                return;
            }

            // The punch or the grab: behind the target (the way from it to the actor against its
            // forward, 0x1006B4A0, under m_ForbiddenGrabAngle), the first attack, or the roll
            f32 bx = a.x - p.x, by = a.y - p.y;
            if (!(std::fabs(bx) <= 1e-07f && std::fabs(by) <= 1e-07f)) {  // 0x10012A20
                const f32 bi = 1.0f / std::sqrt(by * by + bx * bx);
                bx = bi * bx;
                by = bi * by;
            }

            const core::Vec3 fwd = tgt->puppet() ? tgt->puppet()->object->zd_SightGet() : tgt->object->zd_SightGet();
            const bool behind = fwd.y * by + fwd.x * bx + fwd.z * 0.0f < actor_.forbiddenGrabAngle();
            const f32 damage = actor_.punchDamage();  // 0x10096730
            const f32 health = static_cast<Actor*>(tgt)->health();  // 0x10255200(0)
            const bool lethal = health <= damage;
            const f32 roll = g_zd_RandomTable.next() * 100.0f;
            const f32 chance =
                actor_.punchCurve() ? g_AIFunctionTable->MTH_FloatCurve(actor_.punchCurve(), health) : 0.0f;
            const bool randPunch = roll <= chance;
            const bool punch = !actor_.jammerLethal(lethal) && (actor_.forcePunch(lethal) || behind || randPunch);

            if (actor_.avoidHeightMinGrab() <= std::fabs(dz) || punch)
                machine_.dispatch(0x1A);
            else
                machine_.dispatch(0x14);

            return;
        }

        // Not grabbable (another target, or someone else grabs): wait in place within reach
        if (actor_.prepareGrabDistance() <= d) return;
        if (actor_.isRunning(0)) return;
        if (!actor_.blocked(true, true, true)) return;
        if (!handle_.null()) handleKill(true);
        commandStay();
        if (Entity* t = zd_EntityOfRef(target_); t && targetable(t))
            command_.sight.entity(t);
        else if (pointValid_)
            command_.sight.face(point_);
        start(genericAction(0, 0x2000003, command_, false, false, 0.0f));  // (0x100AFA10 first)

        return;
    }

    if (!((!tgt || handle_.null()) && armed_)) time_ = 0.0f;  // +0x74
    if (!handle_.null() && handle_.ended()) handle_.release();
    if (handle_.null()) machine_.dispatch(0xD);
}

// --- 0xC: back off ---

void zd_BunnyController::backOffEnter() {
    // 0x100B6AA0
#pragma clang fp contract(off)
    Entity* t = bestTarget(true, true);
    if (t) {
        const core::Vec3 a = actor_.object->zd_PosGet(), p = t->object->zd_PosGet();
        f32 x = p.x - a.x, y = p.y - a.y, z = p.z - a.z;
        const f32 d = std::sqrt(y * y + x * x + z * z);

        if (d < actor_.distanceToLaunch() - actor_.margeToLaunch()) {
            command_.reset();
            actor_.alwaysLookingAtTargetSet(true);  // +0x224
            if (1e-07f < std::fabs(x) || 1e-07f < std::fabs(y) || 1e-07f < std::fabs(z)) {
                const f32 inv = 1.0f / d;
                x = x * inv;
                y = y * inv;
                z = inv * z;
            }

            const f32 k = actor_.distanceToLaunch();
            x = x * k;
            y = y * k;
            z = z * k;
            command_.goToValue({p.x - x, p.y - y, p.z - z}, 0.0001f, 0.0f);
            command_.speed.factor2(1.0f);
            command_.sight.entity(t);
            auto b = std::make_unique<zd_BehaviourPathMove>(0x11);
            b->configure(command_, 1, true);
            start(std::move(b));

            return;
        }
    }

    // A random reposition one time in five
    if (80.0f < g_zd_RandomTable.next() * 100.0f) {
        command_.reset();
        command_.goToValue(actor_.object->zd_PosGet(), 0.0001f, 0.0f);
        command_.speed.factor2(1.0f);
        if (t) command_.sight.entity(t);
        auto b = std::make_unique<zd_BehaviourMoveAndPlay>(0x17);
        b->configure(command_, 1, 0x400000, -1, {});  // 0x100AA870
        start(std::move(b));
    }
}

void zd_BunnyController::backOffUpdate() {
    // 0x100B4720
    if (!handle_.null() && !handle_.ended()) return;
    handle_.release();
    machine_.dispatch(0x19);
}

// --- 0xE / 0xD / 0xF / 0x10: the reactions ---

void zd_BunnyController::reactEnter() {
    // 0x100B7000
#pragma clang fp contract(off)
    commandStay();
    if (Entity* t = zd_EntityOfRef(target_); t && targetable(t))
        command_.look.entity(t);
    else if (pointValid_)
        command_.look.face(point_);
    Entity* alive = target(true);
    const bool visual = (pointStimulus_ & 0x102u) != 0;

    // The turn toward the look (the command resolved from the actor, 0x1025A5E0)
    zd_EntityCommand c;
    c.merge(command_);
    const core::Vec3 pos = actor_.object->zd_PosGet();
    const core::Vec3 sight = actor_.object->zd_SightGet();
    const core::Vec3 look = actor_.puppet() ? actor_.puppet()->look() : sight;

    c.resolve(pos, sight, actor_.eye(), look, actor_.maxSpeed());
    f32 turn = 0.0f, angle = 0.0f;
    const i32 generic = actor_.turnGeneric(c.look.dir, true, &turn, &angle);
    f32 duration = randomBetween(actor_.soundDetection(0), actor_.soundDetection(1));

    if (visual && alive) {
        const core::Vec3 tp = alive->object->zd_PosGet();
        const f32 far = actor_.distanceFarSee();
        if (far * far <
            (tp.y - pos.y) * (tp.y - pos.y) + (tp.x - pos.x) * (tp.x - pos.x) + (tp.z - pos.z) * (tp.z - pos.z))
            duration = randomBetween(actor_.visualDetection(0), actor_.visualDetection(1));
    }

    start(genericAction(0x14, generic, command_, false, true, duration));
    noReact_ = true;
}

void zd_BunnyController::reactUpdate() {
    // 0x100B4CD0
    if (handle_.succeeded()) machine_.dispatch(0x19);
}

void zd_BunnyController::smellEnter() {
    // 0x100B7630
    commandStay();
    const f32 duration = randomBetween(actor_.smellDetection(0), actor_.smellDetection(1));
    start(genericAction(0x14, 0x5000001, command_, false, true, duration));
}

void zd_BunnyController::smellUpdate() {
    // 0x100B4FC0
    const u32 stim = actor_.perceived();
    if (!handle_.succeeded() && !(stim & 0x112u)) return;
    if (stim & 0x102u) {
        Entity* t = bestTarget(true, true);
        targetSet(nullptr);
        if (t && targetable(t)) targetSet(t);
    } else if (stim == 0x10) {
        targetSet(nullptr);
    }

    machine_.dispatch(0x19);
}

void zd_BunnyController::sleeperEnter() {
    // 0x100B7460
    commandStay();
    const f32 duration = randomBetween(actor_.sleeperDuration(0), actor_.sleeperDuration(1));
    start(genericAction(0x14, 0x10000, command_, false, true, duration));
}

void zd_BunnyController::sleeperUpdate() {
    // 0x100B4D90
#pragma clang fp contract(off)
    Entity* t = bestTarget(true, true);
    targetSet(nullptr);
    if (!t) {
        // Back to the last phase, in the puppet's category now
        phase_ = phase_ - 1;
        if (phase_ < actor_.phases().size())
            if (Puppet* body = actor_.puppet()) actor_.phasesMutable()[phase_].stance = body->categoryCurrent();
        machine_.dispatch(0x19);

        return;
    }

    if (targetable(t)) targetSet(t);
    const core::Vec3 tp = t->object->zd_PosGet(), a = actor_.object->zd_PosGet();
    const f32 x = a.x - tp.x, y = a.y - tp.y, z = a.z - tp.z;
    const f32 d = std::sqrt(y * y + x * x + z * z);
    f32 immediate = actor_.sleeperImmediate();

    if (immediate - 0.0001f < 0.0f) immediate = 0.0001f;
    if (immediate <= d) {
        const f32 inv = 1.0f / d;
        const core::Vec3 s = t->object->zd_SightGet();
        const f32 c = s.y * (inv * y) + s.x * (inv * x) + s.z * (inv * z);

        if (std::cos(actor_.sleeperAngleMax() * 0.017453292f) <= c) {
            if (!handle_.succeeded()) return;  // 0x100A1460
            machine_.dispatch(0x19);
            return;
        }
    }

    machine_.dispatch(0x19);
}

void zd_BunnyController::notUprightEnter() {
    // 0x100B6E10: facing the target (sight and look) or the point; behaviour 0x31 with the generic
    // 0x10000, which its enter turns into the puppet's get-up (0x100CEF30)
    commandStay();
    if (Entity* t = zd_EntityOfRef(target_); t && targetable(t)) {
        command_.sight.entity(t);
        command_.look.entity(t);
    } else if (pointValid_) {
        command_.sight.face(point_);
        command_.look.face(point_);
    }

    auto b = std::make_unique<zd_BehaviourWaitUpright>();
    b->configure(0x10000, -1, command_, false, true, 0.0f);
    start(std::move(b));
}

void zd_BunnyController::notUprightUpdate() {
    // 0x100B47F0
    if (!handle_.null() && handle_.succeeded()) machine_.dispatch(0x19);
}

// --- The attacks: prepare punch (0x1A), punch (0x1B), prepare grab (0x13), grab (0x14) ---

namespace {
PlayableActor* playableOf(Entity* e) {
    // the entity's vt+0xAC, then its vt+0x12C: the playable actor, null for another
    return e ? dynamic_cast<PlayableActor*>(e->zd_PlayableGet()) : nullptr;
}
}  // namespace

bool zd_BunnyController::slotHeld(bool grabber) const {
    // 0x100B2300 (grabber, C+0x157) / 0x100B2420 (puncher, C+0x158): the slot taken, and the live
    // target's player slot (+0xE50 / +0xE54) holding this zombie
    if (!(grabber ? grabberHeld_ : puncherHeld_)) return false;
    PlayableActor* pa = playableOf(target(true));
    if (!pa) return false;

    return (grabber ? pa->grabber() : pa->puncher()) == actor_.object;
}

void zd_BunnyController::slotSet(bool grabber, bool on) {
    // 0x100B2AC0 (grabber) / 0x100B2BB0 (puncher): with a live player target, the slot taken (this
    // zombie in its +0xE50 / +0xE54) or, when it holds this zombie, given back; without one, the
    // flag cleared
    bool& held = grabber ? grabberHeld_ : puncherHeld_;
    PlayableActor* pa = playableOf(target(true));
    if (!pa) {
        held = false;
        return;
    }

    held = on;
    if (on) {
        if (grabber)
            pa->grabberSet(actor_.object);  // 0x1000B810
        else
            pa->puncherSet(actor_.object);

        return;
    }

    if ((grabber ? pa->grabber() : pa->puncher()) != actor_.object) return;
    if (grabber)
        pa->grabberSet(nullptr);
    else
        pa->puncherSet(nullptr);
}

void zd_BunnyController::preparePunchEnter() {
    // 0x100B8350: the puncher slot taken when the target is a live player; behaviour 0x4D (the
    // prepare class, generic 0x2000006) with the punch's dodge settings (the types 2 and 5 without a
    // distance, 100; 1 and 6 without an angle, 180; 4 neither), started resumable
    slotSet(false, true);
    Entity* t = target(true);
    const BunnyActor::zd_Avoid& av = actor_.avoidPunch();
    f32 distance = av.distance, angle = av.angle;

    switch (av.type) {
        case 2:
        case 5:
            distance = 100.0f;
            break;
        case 4:
            distance = 100.0f;
            angle = 180.0f;
            break;
        case 1:
        case 6:
            angle = 180.0f;
            break;
        default:
            break;
    }

    auto b = std::make_unique<zd_BehaviourPrepareAttack>(0x4D);  // (the table's 0x4D, else a fresh one)
    b->configure(t, 0x2000006, 0, av.type, av.window, av.qteStart, distance, angle, av.height, av.debug);
    start(std::move(b));
}

void zd_BunnyController::preparePunchUpdate() {
    // 0x100B5620: once the prepare ended: connected and still the puncher, on to the punch (event
    // 0x1B); else the puncher slot given back, and aborted, interrupted (0x13), otherwise the
    // punch that misses (0x1C)
    if (handle_.null() || !handle_.ended()) return;
    if (handle_.succeeded() && slotHeld(false)) {
        handle_.release();
        machine_.dispatch(0x1B);
        return;
    }

    slotSet(false, false);
    if (handle_.aborted()) {
        machine_.dispatch(0x13);
        return;
    }

    handle_.release();
    machine_.dispatch(0x1C);
}

void zd_BunnyController::punchEnter() {
    // 0x100B8640 (its event: 0x1B connected, 0x1C missed): the puncher slot by it; the damage, a
    // jammer's m_JammerDamageFirstattack_Punch or 0x10096730's; behaviour 0x4E (generic 0x20001A)
    const bool connected = machine_.event() == 0x1B;
    slotSet(false, connected);
    Entity* t = target(true);
    const f32 damage = actor_.jammer() ? actor_.jammerPunchDamage() : actor_.punchDamage();
    auto b = std::make_unique<zd_BehaviourPunch>();  // (the table's 0x4E, else a fresh one)

    b->configure(t, 0x20001A, damage, connected);
    start(std::move(b));
}

void zd_BunnyController::punchUpdate() {
    // 0x100B5740: the punch over: the hub (0x19), the grab's cool-down flag (+0xE58) cleared; a
    // jammer's lethal punch (+0xD2D): its handle killed, on to the grab (0x14)
    if (!handle_.null() && handle_.ended()) {
        handle_.release();
        machine_.dispatch(0x19);
        actor_.grabCoolDownOverSet(false);
        return;
    }

    if (actor_.lethalPunch()) {
        if (!handle_.null()) handleKill(true);  // 0x10097990
        actor_.lethalPunchSet(false);
        handle_.release();
        machine_.dispatch(0x14);
    }
}

void zd_BunnyController::punchExit() {
    // 0x100B68D0: the puncher slot given back, the first attack done (+0xD2C)
    slotSet(false, false);
    actor_.firstAttackClear();
}

void zd_BunnyController::prepareGrabEnter() {
    // 0x100B8030: the grabber slot taken when the target is a live player; armed (C+0x78); the
    // variant 3 (and the dodge's type 1) when the player is on a ladder (vt+0x138), 2 in a crouch
    // area (vt+0x134), else 0; the types' distance and angle as the punch's; behaviour 0x3B
    // (generic 0x2000001), started resumable
    slotSet(true, true);
    Entity* t = target(true);
    armed_ = true;
    const BunnyActor::zd_Avoid& av = actor_.avoidGrab();
    i32 type = av.type, variant = 0;
    f32 distance = av.distance, angle = av.angle;

    if (PlayableActor* pa = playableOf(t)) {
        if (pa->ladder()) {
            variant = 3;
            type = 1;
        } else if (pa->inCrouchArea()) {
            variant = 2;
        }
    }

    switch (type) {
        case 2:
        case 5:
            distance = 100.0f;
            break;
        case 4:
            distance = 100.0f;
            angle = 180.0f;
            break;
        case 1:
        case 6:
            angle = 180.0f;
            break;
        default:
            break;
    }

    auto b = std::make_unique<zd_BehaviourPrepareAttack>(0x3B);
    b->configure(t, 0x2000001, variant, type, av.window, av.qteStart, distance, angle, av.height, av.debug);
    start(std::move(b));
}

void zd_BunnyController::prepareGrabUpdate() {
    // 0x100B54F0: once the prepare ended: connected and still the grabber, on to the grab (0x15,
    // whose action starts behaviour 0x39); else the grabber slot given back and, the cool-down over
    // (+0xE58), the hub (0x19, the flag cleared), otherwise idle (8)
    if (handle_.null() || !handle_.ended()) return;
    if (handle_.succeeded() && slotHeld(true)) {
        handle_.release();
        machine_.dispatch(0x15);
        return;
    }

    slotSet(true, false);
    handle_.release();
    if (actor_.grabCoolDownOver()) {
        machine_.dispatch(0x19);
        actor_.grabCoolDownOverSet(false);
        return;
    }

    machine_.dispatch(8);
}

bool zd_BunnyController::tryEnvironmentGrab(PlayableActor& player, bool crawling) {
    // 0x100B3500–0x100B3C91: the crouch area and both ladder endpoints.
    const auto& limits = actor_.environmentGrabDistances();
    const core::Vec3 zombie = actor_.object->zd_PosGet();
    const core::Vec3 feet = player.object->zd_PosGet();
    const core::Vec3 delta = feet - zombie;
    const f32 distance = core::length(delta);

    if (player.inCrouchArea() && !crawling && distance < limits.crouch) {
        const CrouchArea* area = player.crouchAreaIn();
        if (area && !area->noZombieGrab() &&
            core::dot(area->object->zd_SightGet(), area->object->zd_PosGet() - zombie) > 0.0f) {
            machine_.dispatch(0x1E);
            return true;
        }
    }

    Ladder* ladder = player.ladder();
    if (!ladder) return false;
    const core::Vec3 sight = ladder->object->zd_SightGet();
    core::Vec3 bottom = ladder->down().point();
    core::Vec3 top = ladder->up().point();

    bottom.z -= ladder->down().pointHeight();
    top.z -= ladder->up().pointHeight();
    const core::Vec3 atBottom = zombie - bottom, atTop = zombie - top;
    const f32 far = std::numeric_limits<f32>::max();
    const f32 playerTop = std::abs(atTop.z) < 1.0f ? core::length(feet - top) : far;
    const f32 playerBottom = std::abs(atBottom.z) < 1.0f ? core::length(feet - bottom) : far;

    if (playerTop < limits.topPlayer && core::dot(sight, atTop) >= -0.2f && core::length(atTop) < limits.topZombie) {
        machine_.dispatch(0x21);
        return true;
    }

    if (crawling) return false;
    if (playerBottom < limits.bottomPlayer && core::dot(sight, atBottom) <= 0.2f &&
        core::length(atBottom) < limits.bottomZombie) {
        machine_.dispatch(0x22);
        return true;
    }

    if (playerBottom > limits.middleFromBottom && playerTop > limits.middleFromTop && distance < limits.middleZombie &&
        delta.z > 0.7f * distance) {
        machine_.dispatch(0x23);
        return true;
    }

    return false;
}

void zd_BunnyController::environmentGrabStart(i32 event) {
    Entity* targetEntity = target(false);
    Entity* entity = targetEntity ? targetEntity->zd_ActorGet() : nullptr;
    auto* player = entity ? dynamic_cast<PlayableActor*>(entity->zd_PlayableGet()) : nullptr;

    if (!player || !player->alive()) return;
    if (!handle_.null()) handleKill(false);
    if (event == 0x1E) {
        auto grab = std::make_unique<zd_BehaviourCrouchGrab>();
        grab->targetSet(player);
        start(std::move(grab));
        return;
    }

    auto grab = std::make_unique<zd_BehaviourLadderGrab>();
    grab->targetSet(player);
    auto kind = zd_BehaviourLadderGrab::Top;
    if (event == 0x22) {
        Puppet* p = player->puppet();
        Puppet* z = actor_.puppet();
        if (!p || !z) return;
        const f32 side = core::dot(p->object->zd_XAxisGet(), z->position() - p->position());
        kind = side < 0.0f ? zd_BehaviourLadderGrab::BottomLeft : zd_BehaviourLadderGrab::BottomRight;
    }

    if (event == 0x23) kind = zd_BehaviourLadderGrab::Middle;
    grab->kindSet(kind);
    start(std::move(grab));
}

void zd_BunnyController::grabStart() {
    // 0x100B0510: the target (+0x5C's first object's actor, none when its actor, vt+0xAC, is dead);
    // behaviour 0x39 (the table's, else a fresh one) configured with it (0x100AE6F0), started
    // resumable into +0x58
    Entity* t = target(false);
    if (t)
        if (auto* a = dynamic_cast<Actor*>(t->zd_ActorGet()); a && a->health() <= 0.0f) t = nullptr;
    auto b = std::make_unique<zd_BehaviourGrab>();
    b->configure(t);
    start(std::move(b));
}

void zd_BunnyController::grabEnter() {
    // 0x100B7C60: the grabber slot taken when the target is a live player (its behaviour comes from
    // the transition's action)
    slotSet(true, true);
}

void zd_BunnyController::grabUpdate() {
    // 0x100B5380: the grab over: the hub (0x19, the cool-down flag cleared) when +0xE58, else idle (8)
    if (handle_.null() || !handle_.ended()) return;
    handle_.release();
    if (actor_.grabCoolDownOver()) {
        machine_.dispatch(0x19);
        actor_.grabCoolDownOverSet(false);
        return;
    }

    machine_.dispatch(8);
}

void zd_BunnyController::grabExit() {
    // 0x100B68C0: the grabber slot given back
    slotSet(true, false);
}

void zd_BunnyController::unmirroredEnter(i32 state) {
    // The states whose behaviours aren't mirrored (the finish-him freeze, the special zombie, the
    // jammer, the screamer, the grabs, the spitter, the punch, the wolf trap): none is reached here
    LOG_WARN("zombie: brain state 0x%X isn't mirrored", u32(state));
}

}  // namespace rabbids
