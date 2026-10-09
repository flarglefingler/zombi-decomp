// rabbids::BunnyActor's part in the player's finishing blow (docs/gameplay/melee.md 6): its
// m_finishHimCallback (+0x660, an InteractiveCallback of template type 6), set up by the reset,
// offered each frame by the eye-point update, and its five delegates: the test, the last test, the
// begin (the freeze), the use (the zombie's reaction) and the end (the kill).

#include <cmath>

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/behaviours/bunny/behaviour_hit_reaction_ragdoll.h"
#include "rabbids/behaviours/bunny/behaviour_play_generic.h"
#include "rabbids/behaviours/behaviour_table.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/bunny/bunny_controller.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/interactive_callback.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/interfaces.h"
#include "rabbids/paf.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {
constexpr u32 kHead = 0x07C159A2;
constexpr i32 kFinishHimGeneric = 0x1000003;
}  // namespace

bool BunnyActor::finishHimOffered() const { return finishHim_ && finishHim_->enabled(); }

void BunnyActor::finishHimReset() {
    // 0x1009B940's part: the callback's modifier the actor's (+0x680 = +0x20), its object
    // (0x1015E270), its reset (vt+0x10), then its delegates (+0x168..+0x1A8: this and the method).
    // The loot's (+0xE5C, 0x10093150: the object's rabbids::AI_InteractiveObjectCallback). [I] The
    // second callback (+0x8D0, its delegates 0x10098B50 and 0x10097AE0) isn't mirrored.
    loot_ = instanceOf<AI_InteractiveObjectCallback>(object);
    InteractiveCallback& cb = *finishHim_;
    cb.objectSet(object, modifier);
    cb.zd_Reset();
    cb.testSet([this](zd_Player* p) { return finishHimTest(p); });          // 0x10095720
    cb.lastTestSet([this](zd_Player* p) { return finishHimLastTest(p); });  // 0x10097AE0
    cb.beginCheckSet([this](zd_Player*) { return finishHimBegin(); });      // 0x10098AD0
    cb.activationSet([this] { finishHimUse(); });                          // 0x10099080
    cb.endSet([this](bool) { finishHimEnd(); });                            // 0x100991A0
    finishHimRefresh();  // 0x1009A930, the reset's last call but the health's
}

void BunnyActor::finishHimRefresh() {
    // 0x1009A930's part: the callback's base direction the object's sight (+0x87C = cb+0x21C), its
    // base point the eye 0.2 m up (+0x888 = cb+0x228), its point's height 0 (+0x838 = cb+0x1D8).
    // Offered (+0x701 = cb+0xA1) with the puppet down (not in category 0 or 3, or a stuck zombie
    // (+0xE78) under a shutter, +0xE74 2), alive (+0x1B4 > 0, or vt+0x180), its head on
    // (CharacterVFX's cut set, 0x10266D00), the callback not in use (+0xA0), its death not over
    // (vt+0x18C), +0xE8B and +0xD2E clear, no helmet (+0x4F8 bit 0), and a ray from the Head bone
    // 0.5 m down (1 m in action 0x71) hitting something, the base point then the hit 0.2 m up.
    // (The fake player zombie's parts, +0xE79: not mirrored, never set.)
    InteractiveCallback& cb = *finishHim_;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const core::Vec3 sight = object->zd_SightGet();  // vt+0x2C
    core::Vec3 point = eye();                          // vt+0x5C
    point.z = point.z + 0.2f;
    cb.pointHeightSet(0.0f);
    cb.baseSet(point, sight);
    bool on = false;
    if (BaseEnemy_Puppet* p = body()) {
        on = (!p->category(0) && !p->category(3)) || (stuck() && stuckType() == 2);
        const bool alive = 0.0f < health() || reviving();
        on = on && alive;
        on = on && !p->effects().boneCut(kHead);
        on = on && !cb.inUse();  // 0x10161CB0
        // vt+0x18C (0x10254EC0): m_DeathDuration (+0x228) within the time since the death (+0x2F4)
        const bool deathOver = this->deathOver();
        const bool e8b = false;  // [I] +0xE8B: its writer isn't traced (the reset clears it)
        on = on && !deathOver && !e8b && !d2e() && (armoured() & 1) == 0;
        if (on) {
            core::Vec3 down{0.0f * -0.5f, 0.0f * -0.5f, 1.0f * -0.5f};
            if (p->actions().action() == 0x71) down = {-0.0f, -0.0f, -1.0f};
            core::Vec3 head;
            ai.SKL_GlobalTranslationGet(p->skeleton(), i64(kHead), &head);  // the actor's +0xE9C
            physics::Interface& phys = *g_physics_Interface;
            physics::zd_QueryParams* params = phys.zd_QueryParamsNew();
            physics::zd_Ray* ray = phys.zd_RayNew();
            ray->zd_Set(&head, &down);
            params->zd_IgnoreObject(p->object);
            physics::zd_World* world = phys.zd_WorldGet(0);
            ray->zd_Commit();
            params->zd_Commit();
            physics::zd_Result* result = phys.zd_CastRayWorld(0, world, ray, 1, params);
            phys.zd_QueriesRun(0);
            on = result && result->zd_CountGet() != 0;
            if (on) {
                const physics::zd_CastHit* hit = result->zd_HitGet(0);
                point = hit->position;
                point.z = point.z + 0.2f;
                cb.baseSet(point, sight);
            }
            if (result) phys.zd_ResultRelease(result);  // 0x1003C1F0
            phys.zd_QueryParamsRelease(params);
            phys.zd_RayRelease(ray);
        }
    }
    lootRefresh(point, on);  // (bunny_actor_loot.cpp)
    cb.enable(on);
}

bool BunnyActor::finishHimTest(zd_Player* player) const {
    // 0x10095720: with a player's actor, not in a crouch area's interaction (vt+0x134) and its
    // position within 0.5 m of the zombie's in height (0x1019A150)
    if (!player || !player->actor) return true;
    if (player->actor->inCrouchArea()) return false;
    const f32 pz = player->actor->object->zd_PosGet().z;
    return std::fabs(object->zd_PosGet().z - pz) <= 0.5f;
}

bool BunnyActor::finishHimLastTest(zd_Player* player) const {
    // 0x10097AE0: nothing (query mask 0x800) between the zombie's position 0.5 m up and the
    // player's actor's 0.5 m up (a ray from the one along the difference of their positions)
    if (!player) return true;
    const core::Vec3 P = player->actor ? player->actor->object->zd_PosGet() : core::Vec3{};  // 0x1019A150
    const core::Vec3 Z = object->zd_PosGet();
    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* params = phys.zd_QueryParamsNew();
    physics::zd_Ray* ray = phys.zd_RayNew();
    const core::Vec3 delta{P.x - Z.x, P.y - Z.y, P.z - Z.z};
    const core::Vec3 origin{Z.x, Z.y, Z.z + 0.5f};
    ray->zd_Set(&origin, &delta);
    params->zd_QueryMaskSet(0x800, 0);
    physics::zd_World* world = phys.zd_WorldGet(0);
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* result = phys.zd_CastRayWorld(0, world, ray, 1, params);
    phys.zd_QueriesRun(0);
    const bool hit = result && result->zd_HasHit();  // vt+0x10
    if (result) phys.zd_ResultRelease(result);
    phys.zd_QueryParamsRelease(params);
    phys.zd_RayRelease(ray);
    return !hit;
}

bool BunnyActor::finishHimBegin() {
    // 0x10098AD0: the brain frozen (its 0x10096320: state 8, behaviour 0x59), the puppet's soft
    // collision off (vt+0xE0 -> 0x10012C80(0))
    if (controller_) controller_->finishHimFreeze();
    if (BaseEnemy_Puppet* p = body()) p->softColGet()->applySet(false);
    return true;
}

void BunnyActor::finishHimUse() {
    // 0x10099080: with the generic action 0x1000003 in the puppet's category (0x1025BCF0: 439
    // Interaction_FinishHim, 115 crawling), behaviour 0x3E (0x10092E90) plays it once (0x10091DB0:
    // b2, no sound), started directly and let go
    const Puppet* p = puppet();
    if (!p || p->genericLookup(kFinishHimGeneric) == -1) return;
    std::unique_ptr<zd_Behaviour> made = zd_BunnyBehaviourTable().create(0x3E);
    std::unique_ptr<zd_BehaviourPlayGeneric> b;
    if (auto* t = dynamic_cast<zd_BehaviourPlayGeneric*>(made.get())) {
        made.release();
        b.reset(t);
    } else {
        b = std::make_unique<zd_BehaviourPlayGeneric>();
    }
    b->configure(kFinishHimGeneric, false, true, -1);
    zd_BehaviourHandle h;
    startDirect(h, std::move(b));
}

void BunnyActor::finishHimEnd() {
    // 0x100991A0, the blow's end (the player's behaviour 0x53 over, done or aborted): the head
    // smashed when it's still on (CharacterVFX's cut set, 0x10266D00; the puppet's vt+0x5C(1),
    // 0x100861D0), +0x2C4 cleared; with a player (0x102DB610), a paf of type 0x800000 (it kills
    // outright: 0x1025FDE0) from the first player's actor, straight down, the zombie's health as
    // its damage, at the puppet's position, weapon type 9, one empty record (0x1001D380(0)),
    // through behaviour 9 (the table's or 0x103243DC; 0x10262730(paf, 0): not animated) started
    // directly; then the brain released (0x100990E0)
    BaseEnemy_Puppet* p = body();
    if (p && !p->effects().boneCut(kHead)) p->effectSignal(1);
    reviveSet(false);
    Entity* sender = nullptr;
    if (PlayerManager* pm = PlayerManager::instance())
        for (int i = 0; i < 4 && !sender; i++)
            if (zd_Player* pl = pm->slot(i); pl && pl->state == 0 && pl->actor) sender = pl->actor;
    if (sender && p) {
        zd_Paf paf;
        paf.target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
        paf.type = 0x800000;
        paf.dir = {-0.0f, -0.0f, -1.0f};
        paf.damage = healthOf(false);  // 0x10255200(0)
        paf.impulse = 0.0f;
        paf.pos = p->object->zd_PosGet();
        paf.weaponType = 9;
        paf.sender = sender->handle();
        paf.parts.push_back(zd_PafBodyPart{});
        std::unique_ptr<zd_Behaviour> made = zd_BunnyBehaviourTable().create(9);
        std::unique_ptr<zd_BehaviourHitReactionRagdoll> b;
        if (auto* t = dynamic_cast<zd_BehaviourHitReactionRagdoll*>(made.get())) {
            made.release();
            b.reset(t);
        } else {
            b = std::make_unique<zd_BehaviourHitReactionRagdoll>();
        }
        b->initRagdoll(paf, false);
        zd_BehaviourHandle h;
        startDirect(h, std::move(b));
    }
    if (controller_) controller_->finishHimRelease();
}

}  // namespace rabbids
