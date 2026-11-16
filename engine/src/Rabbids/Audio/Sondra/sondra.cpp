#include "Rabbids/Audio/Sondra/Sondra.h"

#include "Abi/Physics.h"
#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Rabbids/Math/Vector.h"

namespace Rabbids {

namespace {
constexpr u32 kRightProp = 0x9820BF06;
constexpr u32 kMuzzle = 0xCFA6C4BC;

BunnyActor* directZombie(OBJ* object) {
    if (auto* actor = instanceOf<BunnyActor>(object)) return actor;
    if (auto* puppet = instanceOf<BunnyPuppet>(object)) return dynamic_cast<BunnyActor*>(puppet->entity());
    return nullptr;
}

// 0x10186B20: explosive targets use the puppet's Spine cache (vt+0x1A0),
// ordinary targets use the actor's eye (vt+0x5C).
Gear::Vec3 zombieAimPoint(const BunnyActor& zombie, bool explosive) {
    const auto* body = zombie.body();
    return explosive && body ? body->spinePosition() : zombie.eye();
}
}  // namespace

Sondra::Sondra(const reflx::View& values) {
    // 0x1018CF40 and the interest point's reflection, fields at +0x80 through +0x8D.
    aimFieldsRead(values);
    rifleKey_ = values.keyField("m_SnipeTemplate").value_or(0);
    laserKey_ = values.keyField("m_SnipeLaserTemplate").value_or(0);
    laserOffset_ = values.vec3Field("m_SnipeLaser_OffsetPos").value_or(Gear::Vec3{});
    timeout_ = values.f32Field("m_timeOutBeforeLoosingTarget").value_or(0);
    safeDistance_ = values.f32Field("m_minDistanceBetweenPlayerAndExplodeItem").value_or(0);
    for (size_t i = 0; i < values.arraySize("m_InterestPoints"); ++i) {
        const auto point = values.element("m_InterestPoints", i);
        points_.push_back({ai::Trigger(point.structField("m_Trigger_ToCheck")), point.keyField("m_object").value_or(0),
                           point.f32Field("m_timerBefore").value_or(0),
                           point.boolField("m_needExplosion").value_or(false)});
    }

    for (size_t i = 0; i < values.arraySize("m_InterestPoints_Loop"); ++i) {
        const auto point = values.element("m_InterestPoints_Loop", i);
        loopPoints_.push_back({point.keyField("m_object").value_or(0), point.f32Field("m_timerBefore").value_or(0)});
    }
}

Sondra::~Sondra() { g_LyNUserManagerInterface->userRemove(&afterObjects_); }

void Sondra::init() {
    // 0x10188900: a single current action node on Sondra's own kit.
    current_ = loopIndex_ = 0;
    elapsed_ = 0;
    state_ = State::Idle;
    action_ = -1;
    triggerPassed_ = fired_ = aiming_ = false;
    aimDirection_ = object->sightGet();
    aimBlend_ = initialAimBlend_;
    aimSolved_ = false;
    laserHit_ = nullptr;
    aimedLocals_ = {};
    for (auto& joint : spineAim_) joint.yaw.angle = joint.pitch.angle = 0;
    shoulderAim_.yaw.angle = shoulderAim_.pitch.angle = headAim_.angle = 0;
    const auto& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, 6, 0);
    dyn_ = ai.OBJ_MDFGet(object, 0x15, 0);
    kit_ = ai.OBJ_MDFGet(object, 0xF, 0);
    if (kit_) {
        ai.ACT_TreeClear(kit_);
        node_ = ai.ACT_NodeAdd(kit_, 0, 2, 0);
        ai.ACT_CurActionNodeSet(kit_, node_);
    }

    for (auto& point : points_) {
        point.trigger.resetState();
        point.trigger.bind(modifier);
    }
}

void Sondra::start() {
    // 0x101885B0: keep a copy of the authored sniper puppet and bind the object callbacks.
    const auto& ai = *g_AIFunctionTable;
    if (!rifle_ && skeleton_ && ai.SKL_BoneExists(skeleton_, kRightProp)) {
        if (OBJ* model = g_ai_EngineInterface->objectGet(rifleKey_)) {
            if (OBJ* rifle = ai.OBJ_Duplicate(model)) {
                Gear::Mat4 grip;
                ai.SKL_GlobalGet(skeleton_, kRightProp, &grip);
                rifle->matrixSetM44(&grip);
                rifle_ = ai.OBJ_ObjRefGet(rifle);
                if (OBJ* laserModel = g_ai_EngineInterface->objectGet(laserKey_)) {
                    if (OBJ* laser = ai.OBJ_Duplicate(laserModel)) {
                        laser_ = ai.OBJ_ObjRefGet(laser);
                        laserEffect_ = ai.OBJ_MDFGet(laser, 0x12, 0);
                        const Gear::Vec3 minimum{-250, -250, -250}, maximum{250, 250, 250};
                        ai.MDF_Seti(laserEffect_, 100, 0, 0xFF0000FF);
                        ai.MDF_Setf(laserEffect_, 100, 0, 0.01f);
                        ai.MDF_Setv(laserEffect_, 150, 0, &minimum);
                        ai.MDF_Setv(laserEffect_, 151, 0, &maximum);
                    }
                }

                attachmentsRender(object->controlRenderGet());
            }
        }
    }

    for (auto& point : points_) point.validated = false;
    auto& engine = *g_ai_EngineInterface;
    if (kit_ && dyn_) engine.callbackAdd(kit_, ai::kCallbackAfterApply, modifier, afterAnim);
    engine.callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, beforeDestroy);
    engine.callbackAdd(modifier, ai::kCallbackRenderOn, modifier, renderOn);
    engine.callbackAdd(modifier, ai::kCallbackRenderOff, modifier, renderOff);
    g_LyNUserManagerInterface->userAdd(&afterObjects_, LyNUserManagerInterface::kObjectPassEnd);
}

void Sondra::actionSet(Action action) {
    if (!kit_) return;
    action_ = action;
    g_AIFunctionTable->ACT_NodeActionSet(kit_, 0, node_, action, 0);
}

bool Sondra::actionFinished() const {
    // 0x101867E0: an absent action or an action with no items counts as finished.
    const auto& ai = *g_AIFunctionTable;
    return !kit_ || action_ < 0 || !ai.ACT_ActionExists(kit_, action_) || !ai.ACT_ActionItemsNbGet(kit_, action_) ||
           ai.ACT_NodeActionIsFinished(kit_, 0, node_);
}

void Sondra::pointAdvance(bool validated) {
    // 0x10187600: try later points before retrying a timed-out target.
    points_[current_++].validated = validated;
    while (current_ < points_.size() && points_[current_].validated) ++current_;
    if (current_ == points_.size()) {
        current_ = 0;
        while (current_ < points_.size() && points_[current_].validated) ++current_;
    }

    elapsed_ = 0;
    triggerPassed_ = false;
}

void Sondra::idle(InterestPoint& point, OBJ* target, OBJ* laserHit, f32 dt) {
    // 0x10186B20: latch the trigger, wait the authored delay, then resolve the target.
    if (!triggerPassed_)
        triggerPassed_ = !point.trigger.operation() || (point.trigger.hasMethod() && point.trigger.run() != 0);
    if (triggerPassed_) elapsed_ += dt;
    if (target && (!triggerPassed_ || elapsed_ < point.delay)) {
        if (auto* spawner = instanceOf<AI_Spawner_Template>(target)) {
            if (auto* zombie = spawner->liveZombie()) aimAt(zombieAimPoint(*zombie, point.explosive), dt);
        } else if (auto* zombie = directZombie(target)) {
            aimAt(zombieAimPoint(*zombie, point.explosive), dt);
        } else if (point.explosive) {
            aimAt(target->posGet(), dt);
        } else {
            faceStrafe(*target, elapsed_ / (point.delay + 0.001f));
        }
    }

    if (!triggerPassed_ || elapsed_ < point.delay) return;
    if (!target) {
        pointAdvance(true);
        return;
    }

    auto* spawner = instanceOf<AI_Spawner_Template>(target);
    BunnyActor* zombie = spawner ? spawner->liveZombie() : directZombie(target);
    const bool directExplosive = point.explosive && !spawner && !zombie;

    if (spawner && spawner->status() < 0) return;
    if (spawner && (spawner->statusIs(1) || spawner->status() == 2)) {
        pointAdvance(true);
        return;
    }

    if (!spawner && !zombie && !point.explosive) {
        travel_ = target->posGet() - object->posGet();
        travel_.z = 0;
        elapsed_ = 0;
        state_ = State::GotoStrafe;
        actionSet(kGotoStrafe);

        return;
    }

    // 0x10186DCC–0x10186E0F: the previous beam's first hit must be the
    // target's puppet or the destructible itself.
    auto* puppet = zombie ? zombie->enemyPuppet() : nullptr;
    OBJ* shootable = directExplosive ? target : (puppet ? puppet->object : nullptr);
    bool ready = shootable && shootable == laserHit;

    if (ready && point.explosive) {
        const auto* players = PlayerManager::instance();
        const auto* player = players ? players->player(0) : nullptr;
        if (player && player->actor && player->actor->object) {
            const Gear::Vec3 delta = player->actor->object->posGet() - target->posGet();
            ready = Gear::dot(delta, delta) > safeDistance_ * safeDistance_;
        }
    }

    if (ready) {
        fired_ = false;
        elapsed_ = 0;
        state_ = State::Snipe;
        actionSet(kSnipe);
    } else if (elapsed_ >= point.delay + timeout_) {
        pointAdvance(false);
    } else if (zombie) {
        aimAt(zombieAimPoint(*zombie, point.explosive), dt);
    } else if (directExplosive) {
        aimAt(target->posGet(), dt);
    }
}

void Sondra::update(f32 dt) {
    aiming_ = false;
    if (current_ >= points_.size()) {
        // 0x10187300: the optional idle loop advances through timed look targets.
        if (action_ != kIdle) {
            if (actionFinished() || action_ == kStrafe) actionSet(kIdle);
        } else if (!loopPoints_.empty()) {
            const auto& point = loopPoints_[loopIndex_];
            elapsed_ += dt;
            if (elapsed_ >= point.delay) {
                loopIndex_ = (loopIndex_ + 1) % loopPoints_.size();
                elapsed_ = 0;
            } else if (OBJ* target = g_ai_EngineInterface->levelObjectGet(point.key)) {
                aimAt(target->posGet(), dt);
            }
        }

        return;
    }

    // 0x10188CB0 dispatches the five handlers by +0xE8.
    OBJ* laserHit = laserHit_ ? g_AIFunctionTable->SCR_ObjRefResolve(laserHit_) : nullptr;
    laserHit_ = nullptr;
    InterestPoint& point = points_[current_];
    OBJ* target = point.key ? g_ai_EngineInterface->levelObjectGet(point.key) : nullptr;
    switch (state_) {
        case State::Idle:
            if (kit_ && action_ != kIdle) {
                if (actionFinished() || action_ == kStrafe) actionSet(kIdle);
                return;
            }

            idle(point, target, laserHit, dt);
            break;
        case State::Snipe: {
            const bool finished = actionFinished();
            if (!fired_ && (finished || g_AIFunctionTable->ACT_CurNumSignalsGet(kit_, 0x3E9) > 0)) {
                shoot(point, target);
                fired_ = true;
            }

            if (finished) {
                action_ = -1;
                state_ = State::Idle;
                pointAdvance(true);
            }

            break;
        }
        case State::GotoStrafe:
        case State::Strafe:
        case State::GotoSnipe:
            move(target);
            break;
    }
}

// 0x10186B20 and 0x10186960: look perpendicular to the horizontal route.
void Sondra::faceStrafe(const OBJ& waypoint, f32 blend) {
    Gear::Vec3 direction = waypoint.posGet() - object->posGet();
    direction.z = 0;
    const Gear::Vec3 up = object->bankingGet();
    const Gear::Vec3 sight = Gear::cross(up, Gear::normalize(direction));
    if (Gear::dot(sight, sight) == 0) return;
    const Gear::Vec3 next = vecSlerp(object->sightGet(), sight, blend, true);
    object->sightBankingSet(&next, &up);
}

void Sondra::move(OBJ* waypoint) {
    if (state_ == State::GotoStrafe) {
        if (actionFinished()) {
            state_ = State::Strafe;
            actionSet(kStrafe);
        }

        if (waypoint) faceStrafe(*waypoint, 1);
    } else if (state_ == State::Strafe) {
        // 0x101874D0: play the exit when the actor crosses the waypoint's plane.
        if (!waypoint || Gear::dot(travel_, waypoint->posGet() - object->posGet()) < 0) {
            state_ = State::GotoSnipe;
            actionSet(kGotoSnipe);
        }
    } else if (actionFinished()) {
        // 0x10188490
        actionSet(kIdle);
        state_ = State::Idle;
        pointAdvance(true);
    }
}

void Sondra::shoot(const InterestPoint& point, OBJ* target) {
    // 0x10187740: the animation's fire signal (or its end), one shot per action.
    if (!target) return;
    const auto& ai = *g_AIFunctionTable;
    if (OBJ* rifle = rifle_ ? ai.SCR_ObjRefResolve(rifle_) : nullptr) {
        if (auto* weapon = instanceOf<Weapon_Puppet>(rifle)) weapon->muzzleFlash(kMuzzle, 3);
    }

    auto* spawner = instanceOf<AI_Spawner_Template>(target);
    auto* zombie = spawner ? spawner->liveZombie() : directZombie(target);
    if (spawner && !zombie) return;
    if (!point.explosive) {
        if (!zombie) return;

        // 0x10092E50 -> 0x102626A0: use behaviour 7 with the forced head reaction.
        auto hit = zombie->behaviourTable().create(7);
        if (!dynamic_cast<BehaviourHitReaction*>(hit.get())) hit = std::make_unique<BehaviourHitReaction>();
        const Gear::Vec3 at = zombie->eye();
        static_cast<BehaviourHitReaction&>(*hit).initSniperHit(at, at - muzzle());
        BehaviourHandle handle;
        zombie->startDirect(handle, std::move(hit));
        handle.release();

        return;
    }

    Gear::Vec3 position = target->posGet();
    if (zombie && zombie->enemyPuppet()) {
        target = zombie->enemyPuppet()->object;
        position = zombieAimPoint(*zombie, true);
    }

    pafMessageSend(ai.OBJ_MdfByRankGet(target, 0), 0x101, position - muzzle(), 2000.0f, 10.0f, nullptr, position, 3, 0,
                   0, {}, nullptr);
}

Gear::Vec3 Sondra::muzzle() const {
    // 0x101868B0: muzzle bone of the copied rifle, or the object's position.
    const auto& ai = *g_AIFunctionTable;
    if (OBJ* rifle = rifle_ ? ai.SCR_ObjRefResolve(rifle_) : nullptr) {
        if (MDF* skeleton = ai.OBJ_MDFGet(rifle, 6, 0)) {
            Gear::Vec3 position;
            ai.SKL_GlobalTranslationGet(skeleton, kMuzzle, &position);
            return position;
        }

        return rifle->posGet();
    }

    return object->posGet();
}

void Sondra::afterAnim(ai::Model* model) {
    auto& s = *static_cast<Sondra*>(model);
    const auto& ai = *g_AIFunctionTable;
    const f32 dt = ai.TIME_GetDT();

    if (dt <= 0) return;

    // 0x10187F90: turn and drive the DYN from the action item's magic box and flags.
    Gear::Vec3 speed;
    ai.DYN_SpeedGet(s.dyn_, &speed);
    u32 flags = 0;
    if (s.action_ >= 0) {
        flags = u32(ai.ACT_ActionCustomBitGet(s.kit_, s.action_, ai.ACT_ItemCurGet(s.kit_)));
        Gear::Vec3 local, movement;
        ai.ACT_CurMBMoveGet(s.kit_, &local);
        ai.OBJ_VecLocalToGlobal(s.object, &local, &movement);
        movement = movement * (1.0f / dt);
        if (flags & 0x1000) {
            Gear::Vec3 turn;
            ai.ACT_CurMBRotGet(s.kit_, &turn);

            // OBJ_Rotate_FromTo (0x6D21B0 -> 0x6D1D60): rotate local +Y to
            // the track's full turn vector, then compose with the object frame.
            const Gear::Vec3 forward{0, 1, 0};
            turn = Gear::normalize(turn);
            const Gear::Vec3 axis = Gear::cross(forward, turn);
            const f32 sine = Gear::length(axis);
            if (sine >= 1e-7f) {
                Gear::Mat4 frame;
                s.object->matrixGetM44(&frame);
                const f32 angle = std::atan2(sine, Gear::dot(forward, turn));
                frame = mulRows(axisRotation(axis * (1.0f / sine), angle), frame);
                s.object->matrixSetM44(&frame);
            }
        }

        const Gear::Vec3 horizontal{movement.x, movement.y, 0};
        Gear::Vec3 velocity{speed.x, speed.y, 0};
        if (flags & 0x2000) {
            velocity = flags & 0x4000 ? horizontal : Gear::normalize(horizontal) * Gear::length(speed);
        } else if (flags & 0x4000) {
            velocity = Gear::dot(speed, speed) == 0 ? horizontal : Gear::normalize(speed) * Gear::length(horizontal);
        }

        speed.x = velocity.x;
        speed.y = velocity.y;
        if (flags & 0x8000) speed.z = movement.z;
        const Gear::Vec3 gravity{0, 0, flags & 0x8000 ? 0.0f : -9.81f};
        ai.DYN_GravitySet(s.dyn_, &gravity);
    }

    ai.DYN_SpeedSet(s.dyn_, &speed);
    Gear::Vec3 friction;
    ai.DYN_FrictionGet(s.dyn_, &friction);
    const bool horizontalDriven = s.action_ < 0 || (flags & 0x6000);
    const Gear::Vec3 traction{horizontalDriven ? friction.x * speed.x : 0, horizontalDriven ? friction.y * speed.y : 0,
                              friction.z * speed.z};

    ai.DYN_TractionSet(s.dyn_, &traction);
}

void Sondra::attachmentsRender(bool render) {
    const auto& ai = *g_AIFunctionTable;
    for (OBJRef* ref : {rifle_, laser_})
        if (OBJ* child = ref ? ai.SCR_ObjRefResolve(ref) : nullptr) child->controlRenderSet(render);
}

void Sondra::renderOn(ai::Model* model) { static_cast<Sondra*>(model)->attachmentsRender(true); }

void Sondra::renderOff(ai::Model* model) { static_cast<Sondra*>(model)->attachmentsRender(false); }

void Sondra::beforeDestroy(ai::Model* model) {
    auto& s = *static_cast<Sondra*>(model);
    const auto& ai = *g_AIFunctionTable;
    g_LyNUserManagerInterface->userRemove(&s.afterObjects_);
    for (OBJRef* ref : {s.rifle_, s.laser_})
        if (OBJ* child = ref ? ai.SCR_ObjRefResolve(ref) : nullptr) ai.OBJ_DestroyRequest(child);
    s.rifle_ = s.laser_ = nullptr;
    s.laserEffect_ = nullptr;
}

void Sondra::aimAt(Gear::Vec3 position, f32 dt) {
    // 0x10186B20: the desired aim direction is eased at ten per second.
    aimDirection_ = vecSlerp(aimDirection_, position - muzzle(), dt * 10, true);
    aiming_ = true;
}

void Sondra::attachmentsUpdate() {
    // 0x10188DB0 -> 0x10187AC0: the weapon follows the hand after the object pass.
    if (action_ < 0 || !skeleton_) return;
    const auto& ai = *g_AIFunctionTable;
    aimPoseUpdate(ai.TIME_GetDT());
    if (!object->controlRenderGet()) return;
    OBJ* rifle = rifle_ ? ai.SCR_ObjRefResolve(rifle_) : nullptr;
    if (!rifle) return;
    Gear::Mat4 grip;
    ai.SKL_GlobalGet(skeleton_, kRightProp, &grip);
    rifle->matrixSetM44(&grip);
    if (OBJ* laser = laser_ ? ai.SCR_ObjRefResolve(laser_) : nullptr) laserUpdate(*rifle, *laser);
}

void Sondra::laserUpdate(OBJ& rifle, OBJ& laser) {
    // 0x10187AC0: the muzzle-space offset, 250 m ray excluding Sondra and the rifle,
    // and a 0.2 m extension after impact while she's tracking an interest point.
    const auto& ai = *g_AIFunctionTable;
    MDF* skeleton = ai.OBJ_MDFGet(&rifle, 6, 0);
    if (!skeleton || !laserEffect_) return;
    Gear::Mat4 matrix;
    ai.SKL_GlobalGet(skeleton, kMuzzle, &matrix);
    const Gear::Vec3 start = matrix.transformPoint(laserOffset_);
    const Gear::Vec3 direction = Gear::normalize(aiming_ ? aimDirection_ : rifle.sightGet());
    const Gear::Vec3 delta = direction * 250;
    Gear::Vec3 end = start + delta;
    auto& physics = *g_physics_Interface;
    auto* params = physics.queryParamsNew();
    auto* ray = physics.rayNew();

    params->ignoreObject(object);
    params->ignoreObject(&rifle);
    params->queryMaskSet(0x10801, 0);
    params->commit();
    ray->set(&start, &delta);
    ray->commit();
    auto* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, params);
    physics.queriesRun(0);
    if (result && result->countGet() != 0) {
        const auto* hit = result->hitGet(0);
        if (OBJ* hitObject = hit->objectGet()) laserHit_ = ai.OBJ_ObjRefGet(hitObject);
        end = hit->position;
        if (aiming_) end += direction * 0.2f;
    }

    if (result) physics.resultRelease(result);
    physics.rayRelease(ray);
    physics.queryParamsRelease(params);
    const Gear::Vec3 up{0, 0, 1};
    ai.MDF_Setv(laserEffect_, 100, 0, &start);
    ai.MDF_Setv(laserEffect_, 101, 0, &end);
    ai.MDF_Setv(laserEffect_, 102, 0, &up);
    laser.posSet(&start);
}

}  // namespace Rabbids
