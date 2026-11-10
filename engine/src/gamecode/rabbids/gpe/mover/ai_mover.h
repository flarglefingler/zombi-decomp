#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "core/math.h"
#include "rabbids/sound/sound_kit_player.h"
#include "reflx/reflection.h"

namespace rabbids {

// Class 0xDE59D95A, registration 0x1014A270.
class AI_Mover final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Mover";
    explicit AI_Mover(const reflx::View& values);
    static void methodsRegister();

    void zd_Init() override;
    void zd_Update(f32 dt) override;
    void moveSet(bool move);
    bool over() const;
    // 0x10148D70: a move has been made (+0x248) and isn't over
    bool isMoving() const { return updated_ && !over(); }

private:
    struct MovingObject {
        u32 key = 0;
        u32 destination = 0;
        core::Mat4 from{}, to{};
        f32 elapsed = 0;
        f32 angle = 0;
        i32 rotationLegs = -1;
        bool rotationReturning = false;
        bool reachStopped = false;
        bool atPointA = true;
        core::Vec3 start{}, end{}, direction{};
        i32 legs = -1;
        f32 wait = 0;
        bool returning = false;
        bool reached = false;
    };

    zd_OBJ* resolve(const MovingObject& item) const;
    void prepare();
    void updateTranslation(MovingObject& item, zd_OBJ& target, f32 dt);
    void updateRotation(MovingObject& item, zd_OBJ& target, f32 dt);
    void updateReach(MovingObject& item, zd_OBJ& target, f32 dt);
    void playPointSound(bool atPointA, zd_OBJ* target);

    std::vector<MovingObject> items_;
    core::Vec3 localDirection_{};
    f32 distance_ = 0, speed_ = 0, returnSpeed_ = 0;
    f32 waitA_ = 0, waitB_ = 0;
    i32 cycles_ = 0;
    u32 reachObject_ = 0;
    f32 reachTime_ = 0, rotationSpeed_ = 0, angle_ = 0;
    i32 rotationAxis_ = 0;
    i32 soundItems_[2]{-1, -1};
    zd_SoundInstanceList pointSounds_[2];
    zd_SoundKitPlayer sounds_;
    bool soundAtA_ = true;
    bool soundPlayed_[2]{};
    bool reach_ = false, translation_ = false, continuousRotation_ = false, automatic_ = false;
    bool moving_ = false, updated_ = false;
};

}  // namespace rabbids
