#include "Rabbids/Behaviours/Zombies/behaviour_chase.h"

#include <cmath>

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

void BehaviourChase::chaseVoiceAt(BunnyActor& owner, Entity& target, BaseEnemy_Puppet& puppet) {
    // 0x100A0B90, after the first switch to category 2 (0x100D01D0): voice item 7 on the puppet's
    // own list (0x10274E90) when the target's actor (vt+0xAC) has its third-person puppet in
    // (vt+0x94(2)) or is off the screen of its game player's main view (CAM_View3Dto2D at the
    // zombie's position: behind the camera, or past the screen's left or right edge; the height
    // isn't tested), and not in versus play (game flag bit 6) with an owner of type 0x23
    Entity* actor = target.actorGet();
    if (!actor) return;
    bool offScreen = false;
    Puppet* targetPuppet = actor->puppet();
    if (targetPuppet && targetPuppet->puppetOfKind(2)) {
        offScreen = true;
    } else {
        const auto* playable = dynamic_cast<PlayableActor*>(actor);
        const Player* gamePlayer = playable ? playable->player() : nullptr;
        if (!gamePlayer || !gamePlayer->view) return;
        const core::Vec3 zombiePosition = owner.object->posGet();
        core::Vec3 screen{};
        g_AIFunctionTable->CAM_View3Dto2D(gamePlayer->view->index, &zombiePosition, &screen);
        offScreen = screen.z < 0.0f || screen.x < 0.0f || 1.0f < screen.x;
    }

    const GameFlow* flow = GameFlow::instance();
    const bool versus = flow && (flow->flags() & GameFlow::kFlagMultiplayer) && owner.type() == 0x23;
    if (offScreen && !versus) puppet.playSound(7, puppet.ownSounds(), -1, -1, 0);
}

i32 BehaviourChase::update(f32 dt, bool abort) {
    // 0x100A0B90
#pragma clang fp contract(off)
    const i32 r = BehaviourPathMove::update(dt, abort);
    Entity* target = command_.targetEntity();
    auto* a = dynamic_cast<BunnyActor*>(owner_);

    if (a && target) a->chaseFlagSet(target, complete_);  // 0x10258C20
    BaseEnemy_Puppet* p = puppet();
    if (!p || command_.targetType != 3 || !target || !a) return kFailed;
    const core::Vec3 ap = a->object->posGet();
    const core::Vec3 tp = target->object->posGet();
    const f32 x = tp.x - ap.x, y = tp.y - ap.y, z = tp.z - ap.z;
    f32 d = 0.0f;

    if (0.001f < std::fabs(x) || 0.001f < std::fabs(y) || 0.001f < std::fabs(z)) d = std::sqrt(y * y + x * x + z * z);
    const i32 cat = p->speedCategory();  // +0x944
    speedCategory_ = cat;
    if (d < a->aggressiveRadius())
        speedCategory_ = 2;
    else if (a->normalRadius() < d)
        speedCategory_ = 1;
    if (speedCategory_ != cat && p->speedCategorySet(speedCategory_)) chaseVoiceAt(*a, *target, *p);

    return r;
}

}  // namespace rabbids
