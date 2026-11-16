#include "Rabbids/Behaviours/Zombies/behaviour_punch.h"

#include <cmath>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/SoftCol.h"

namespace rabbids {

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
        const core::Vec3 zp = owner_->object->posGet();
        const core::Vec3 tp = pa->object->posGet();
        const f32 dx = zp.x - tp.x, dy = zp.y - tp.y, dz = zp.z - tp.z;
        const bool near = dx * dx + dy * dy + dz * dz < av.distance * av.distance;

        // 0x100A0A20: within m_AvoidHeightMin_Punch and the angle: its cosine is taken of
        // m_AvoidAngleMin_Punch in degrees, as radians (docs/known-bugs.md #60)
        auto inAngle = [&] {
            if (!(std::fabs(tp.z - zp.z) < av.height)) return false;
            const core::Vec3 s = owner_->object->sightGet();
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
    const core::Vec3 pos = owner_->object->posGet();

    pafMessageSend(target, 0x1008001, owner_->object->sightGet(), damage_, 0.0f, owner_, pos, -1, 0, 0,
                   DamageInfoBodyPart{}, nullptr);
    hit_ = true;
}

void BehaviourPunch::exit(bool) {
    // 0x100A0B70
    if (generic_ != -1)
        if (Puppet* p = owner_->puppet()) p->stopGenericAction(generic_);  // 0x1025BFE0
}

}  // namespace rabbids
