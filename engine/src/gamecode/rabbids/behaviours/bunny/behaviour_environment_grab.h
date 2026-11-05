#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour_manager.h"

namespace rabbids {

class Entity;

// The paired phases shared by the crouch-area and ladder grabs (0x52 and 0x5C).
class zd_BehaviourEnvironmentGrab : public zd_Behaviour {
public:
    void targetSet(const Entity* target);

protected:
    PlayableActor* player() const;
    void pair(PlayableActor& player, i32 generic, i32 reference, i32 zombieAlign, i32 playerAlign, bool playerDone,
              f32 zombieScale = 1.0f, f32 playerScale = 1.0f);
    void pairStop(PlayableActor* player, bool releasePlayer);
    void bite(PlayableActor& player);  // 0x100A4570 / 0x100A5D10
    void feed();

    zd_OBJRef* target_ = nullptr;
    zd_BehaviourHandle zombiePair_, playerPair_;
    core::Mat4 frame_;
    i32 phase_ = 1;
    bool bitten_ = false;
    bool spared_ = true;
};

class zd_BehaviourCrouchGrab final : public zd_BehaviourEnvironmentGrab {
public:
    i32 id() const override { return 0x52; }
    void enter(bool resumed) override;        // 0x100A3810
    i32 update(f32 dt, bool abort) override;  // 0x100A3C50
    i32 stop(i32 reason) override;            // 0x100A39F0

private:
    core::Vec3 center_;
    f32 radius_ = -1.0f;
    bool opposite_ = false;
    bool struggleStarted_ = false;  // +0x5D, set when phase 3 starts the struggle pair
};

class zd_BehaviourLadderGrab final : public zd_BehaviourEnvironmentGrab {
public:
    enum Kind { Top, BottomRight, BottomLeft, Middle };
    i32 id() const override { return 0x5C; }
    void kindSet(Kind kind) { kind_ = kind; }  // 0x100A5CC0
    void enter(bool resumed) override;        // 0x100A4800
    i32 update(f32 dt, bool abort) override;  // 0x100A4D90
    void exit(bool aborted) override;         // 0x100A4B30

private:
    i32 begin(PlayableActor& player);
    void restorePlayerCollision(PlayableActor& player);
    void fallHit(PlayableActor& player, f32 damage);
    zd_OBJRef* ladder_ = nullptr;
    Kind kind_ = Top;
    f32 fallDamage_ = 0.0f;
};

}  // namespace rabbids
