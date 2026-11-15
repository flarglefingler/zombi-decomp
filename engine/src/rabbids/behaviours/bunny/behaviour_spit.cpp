#include "rabbids/behaviours/bunny/behaviour_spit.h"

#include <cmath>

#include "rabbids/behaviours/bunny/behaviour_play_generic.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/interfaces.h"
#include "rabbids/projectiles/projectile_base.h"

namespace rabbids {

namespace {

// 0x10092E90 then 0x10091DB0(generic, 0, 0, −1): the table's behaviour 0x3E (or the default),
// started at once (0x10253F60) into `h`
void playGeneric(Actor& on, zd_BehaviourHandle& h, i32 generic) {
    std::unique_ptr<zd_Behaviour> b = on.behaviourTable().create(0x3E);
    if (!b) b = std::make_unique<zd_BehaviourPlayGeneric>();
    if (auto* p = dynamic_cast<zd_BehaviourPlayGeneric*>(b.get())) p->configure(generic, false, false, -1);
    on.startDirect(h, std::move(b));
}

}  // namespace

void zd_BehaviourSpit::configure(const Entity* target) {
    // 0x100AE6F0
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
}

void zd_BehaviourSpit::enter(bool resumed) {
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

i32 zd_BehaviourSpit::update(f32, bool abort) {
    // 0x100AE1E0
    if (abort) return kAborted;
    Entity* target = zd_EntityOfRef(target_);  // SCR_ObjRefResolve, OBJ_MDFGet 0x45, vt+0x2C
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
    zd_EntityCommand c;
    c.sight.entity(target);
    c.look.entity(target);
    owner_->commandSubmit(c);

    return result;
}

void zd_BehaviourSpit::exit(bool) {
    // 0x100AE0F0
    if (!sub_.null() && !sub_.ended()) sub_.kill(false);  // 0x10097990(.., 0)
    sub_.release();
}

void zd_BehaviourSpit::launch(Entity& target) {
    // 0x100AE2A0..0x100AE5C7
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;

    // The projectile's template (0x1001E210 on +0x524: its object when its reference is loaded)
    zd_OBJ* tpl = zombie->spitProjectile() ? g_ai_EngineInterface->zd_ObjectGet(zombie->spitProjectile()) : nullptr;
    if (!tpl) return;
    BaseEnemy_Puppet* p = zombie->body();  // vt+0xA4
    if (!p) return;

    // The chin's world matrix (SKL_GlobalGet on the puppet's skeleton, P+0x6CC = CharacterVFX's
    // m_BloodMouth_BoneId)
    core::Mat4 m = core::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
    ai.SKL_GlobalGet(ai.OBJ_MDFGet(p->object, 6, 0), i64(u64(p->effects().mouthBone())), &m);
    const core::Vec3 at{m.m[12], m.m[13], m.m[14]};
    zd_OBJ* o = ai.OBJ_DuplicatePosSet(tpl, &at);
    ai.OBJ_ControlRenderSet(o, 1);  // vt+0x74(1)
    ai.OBJ_ControlApplySet(o, 1);   // vt+0x6C(1)
    Projectile_Base* proj = instanceOf<Projectile_Base>(o);  // 0x1003B4F0
    if (!proj) return;
    physics::Interface& phys = *g_physics_Interface;
    core::Vec3 g;
    phys.zd_WorldGravityGet(phys.zd_WorldGet(0), &g);  // world vt+0x2C
    const f32 gn = -std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);
    const f32 speed = zombie->spitShootNorm();  // +0x510

    // (the game flags' RTS bit 6 and a turret target, aimed straight: [I] not taken, no RTS mode)
    const core::Vec3 own = zombie->eye(), eye = target.eye();  // vt+0x5C
    core::Vec3 v;
    if (!phys.zd_BallisticVelocityGet(speed, own, eye, gn, &v)) {  // vt+0x108
        const f32 dx = eye.x - own.x, dy = eye.y - own.y, dz = eye.z - own.z;
        const f32 inv = 1.0f / std::sqrt(dx * dx + dy * dy + dz * dz);
        v = {dx * inv * speed, dy * inv * speed, dz * inv * speed};
    }

    const zd_ProjectileAttack attack;  // 0x1004D4E0
    const f32 inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    proj->launchBy({v.x * inv, v.y * inv, v.z * inv}, m, 1.0f, attack, nullptr, v, zombie);  // vt+0x7C
    launched_ = true;
}

}  // namespace rabbids
