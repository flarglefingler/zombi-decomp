#include "Rabbids/Behaviours/Zombies/ZombieActions.h"

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"

// The zombies' behaviours that play an action or a generic action (the header, ZombieActions.h, says what each class
// does):
//   BehaviourPlayAction     0x1000E600 enter, 0x1000E770 update, 0x1000EBC0 play: the base
//   BehaviourGenericAction  0x10263630 enter, 0x102636F0 update, 0x10263860 configure: generic action + command
//   BehaviourDelayedAction  slot 0x24, 0x10091710 enter, 0x10091C10 update, 0x10091DE0 configure: the delayed action
//   BehaviourWaitUpright    slot 0x31, 0x10263520 enter: the get-up wait
//   BehaviourFall           slot 0x15, 0x10091670 enter, 0x100917D0 update: the fall
// Was: behaviour_play_action.cpp, behaviour_generic_action.cpp, behaviour_delayed_action.cpp,
// behaviour_wait_upright.cpp, behaviour_fall.cpp.
// Docs: docs/gameplay/zombies.md 4.3, 4.4; docs/gameplay/melee.md 5.3.

namespace Rabbids {

namespace {
// The idle's generic actions (0x10263630): 0x10000 is turned into one of the three by the speed category (0, 1, 2)
constexpr i32 kIdleGenericCategory0 = 0x10000;  // the idle's generic itself, and the one of the category 0
constexpr i32 kIdleGenericCategory1 = 0x10001;
constexpr i32 kIdleGenericCategory2 = 0x10002;

// The puppet's category of a body laid down (0x10263520)
constexpr i32 kCategoryLyingBody = 2;

// The puppet's category the fall keeps (0x10091670, 0x100917D0): the one that drives the airborne action
constexpr i32 kCategoryAirborne = 1;
}  // namespace

Puppet* BehaviourPlayAction::puppet() const { return owner_ ? owner_->puppet() : nullptr; }

bool BehaviourPlayAction::genericEnded(i32 generic) const {
    const Puppet* actorPuppet = puppet();
    return !actorPuppet || actorPuppet->actions().genericDone(generic);
}

bool BehaviourPlayAction::actionEnded(i32 action) const {
    const Puppet* actorPuppet = puppet();
    return !actorPuppet || actorPuppet->actions().notPlaying(action);
}

void BehaviourPlayAction::actionPlay(i32 action, bool b1, bool b2) {
    // 0x1000EBC0
    action_ = action;
    b1_ = b1;
    b2_ = b2;
    if (action == -1) return;

    if (Puppet* actorPuppet = puppet()) {
        actorPuppet->playAction(action, b1, b2, 0);  // 0x1025BF60
        kitAction_ = actorPuppet->actions().kitAction();
    }
}

void BehaviourPlayAction::enter(bool) {
    // 0x1000E600
    Puppet* actorPuppet = puppet();
    if (action_ == -1) {
        if (generic_ != -1 && actorPuppet) {
            actorPuppet->stopAction(actorPuppet->actions().action());  // 0x1025BFC0

            // 0x1000EC20 -> 0x1025BF90
            actorPuppet->playGenericAction(generic_, b1_, b2_, 0);
            kitAction_ = actorPuppet->actions().kitAction();
        }
    } else if (actorPuppet) {
        actorPuppet->stopAction(actorPuppet->actions().action());
        actorPuppet->playAction(action_, b1_, b2_, 0);
        kitAction_ = actorPuppet->actions().kitAction();
    }

    // The sound item on the puppet's own list (0x10274E90)
    if (soundItem_ != -1 && actorPuppet) actorPuppet->playSound(soundItem_, actorPuppet->ownSounds(), -1, -1, 0);
}

i32 BehaviourPlayAction::update(f32, bool abort) {
    // 0x1000E770
    if (abort) return kAborted;
    if (action_ == -1 && genericEnded(generic_)) return kDone;
    if (actionEnded(action_) && generic_ == -1) return kDone;

    return kRunning;
}

void BehaviourGenericAction::configure(i32 generic, i32 soundItem, const EntityCommand& command, bool b1, bool b2,
                                       f32 duration) {
    // 0x10263860
    generic_ = generic;
    soundItem_ = soundItem;
    b1_ = b1;
    action_ = -1;
    duration_ = duration;
    b2_ = b2;
    command_.reset();
    command_.merge(command);
}

void BehaviourGenericAction::enter(bool resumed) {
    // 0x10263630 (the puppet through the actor's vt+0xA4)
    if (generic_ == kIdleGenericCategory0) {
        if (auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(puppet())) {
            i32 category = mode_;
            if (category == kModeBySpeedCategory) category = enemyPuppet->speedCategory();  // +0x944

            if (category == 0)
                generic_ = kIdleGenericCategory0;
            else if (category == 1)
                generic_ = kIdleGenericCategory1;
            else if (category == 2)
                generic_ = kIdleGenericCategory2;
        }
    }

    BehaviourPlayAction::enter(resumed);  // 0x1000E600
    if (resumed) return;

    timer_ = duration_;
    untilEnd_ = duration_ == 0.0f;
    if (generic_ == -1 && action_ == -1) untilEnd_ = false;
}

i32 BehaviourGenericAction::update(f32 dt, bool abort) {
    // 0x102636F0
    f32 timeLeft = timer_ - dt;
    if (0.0f <= -timeLeft) timeLeft = 0.0f;
    timer_ = timeLeft;

    if (abort || generic_ != -1 || action_ != -1) {
        i32 result = kRunning;
        if (abort)
            result = kAborted;
        else if ((action_ == -1 && genericEnded(generic_)) || (actionEnded(action_) && generic_ == -1))
            result = kDone;

        if (result != kRunning) return result;
    }

    if (owner_) owner_->commandSubmit(command_);  // 0x1025B880
    if (!untilEnd_ && timer_ == 0.0f) return kDone;

    return kRunning;
}

void BehaviourDelayedAction::configure(i32 action, f32 delay) {
    // 0x10091DE0
    action_ = action;
    delay_ = delay;
    started_ = delay == 0.0f;
}

void BehaviourDelayedAction::enter(bool resumed) {
    // 0x10091710
    const i32 kept = action_;
    if (!started_) action_ = -1;
    BehaviourPlayAction::enter(resumed);
    action_ = kept;
}

i32 BehaviourDelayedAction::update(f32 dt, bool abort) {
    // 0x10091C10
    f32 timeLeft = delay_ - dt;
    if (0.0f <= -timeLeft) timeLeft = 0.0f;
    delay_ = timeLeft;

    if (abort) return kAborted;

    if (!started_) {
        if (timeLeft == 0.0f) {
            actionPlay(action_, false, false);  // 0x1000EBC0
            started_ = true;
        }

        return kRunning;
    }

    return BehaviourPlayAction::update(dt, false);  // 0x1000E770
}

void BehaviourWaitUpright::enter(bool resumed) {
    // 0x10263520: the enemy puppet (vt+0xA4); the idle's generic (0x10000) becomes 0, then the
    // lying pose's get-up (0x100CEF30's result, 1 for a crawler; the lying category picked from the
    // ragdoll's body 5, 0x10276320: Rabbids/Puppet/puppet_ragdoll.cpp)
    auto* body = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (generic_ == kIdleGenericCategory0) {
        generic_ = 0;
        if (body) generic_ = body->lyingPoseSet() ? 1 : 0;
    }

    BehaviourGenericAction::enter(resumed);  // 0x10263630
    if (body) {
        body->ragdollFlagsSet(false, false);  // +0x283 = +0x284 = 0
        body->categorySet(kCategoryLyingBody);  // vt+0x120
    }
}

void BehaviourFall::enter(bool) {
    // 0x10091670: category drives the airborne action; do not call PlayAction::enter.
    if (Puppet* actorPuppet = puppet()) actorPuppet->categorySet(kCategoryAirborne);
}

i32 BehaviourFall::update(f32, bool abort) {
    // 0x100917D0: flatten whichever actor axis has the larger horizontal projection.
    // This rights a tumbling pose without commanding horizontal movement.
    if (Puppet* actorPuppet = puppet()) actorPuppet->categorySet(kCategoryAirborne);

    const Gear::Vec3 sight = owner_->object->sightGet();
    const Gear::Vec3 up = owner_->object->bankingGet();
    Gear::Vec3 horizontal{sight.x, sight.y, 0};

    if (sight.x * sight.x + sight.y * sight.y < up.x * up.x + up.y * up.y) {
        const f32 sign = sight.z < 0 ? 1.0f : -1.0f;
        horizontal = {sign * up.x, sign * up.y, 0};
    }

    EntityCommand command;
    command.sight.direction(Gear::normalize(horizontal));
    command.sight.up = {0, 0, 1};  // 0x1025A4A0
    owner_->commandSubmit(command);

    return abort ? kAborted : kRunning;
}

}  // namespace Rabbids
