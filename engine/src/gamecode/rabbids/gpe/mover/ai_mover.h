#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

namespace rabbids {

// Class 0xDE59D95A, registration 0x1014A270. The distance translation path
// serves the lab drawer and Circus cages. Other reach modes remain to be ported.
class AI_Mover final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Mover";
    explicit AI_Mover(const reflx::View& values);
    static void methodsRegister();

    void zd_Init() override;
    void zd_Update(f32 dt) override;
    void moveSet(bool move);
    bool over() const;

private:
    struct MovingObject {
        u32 key = 0;
        core::Vec3 start{}, end{}, direction{};
        i32 legs = -1;
        f32 wait = 0;
        bool returning = false;
        bool reached = false;
    };

    zd_OBJ* resolve(const MovingObject& item) const;
    void prepare();

    std::vector<MovingObject> items_;
    core::Vec3 localDirection_{};
    f32 distance_ = 0, speed_ = 0, returnSpeed_ = 0;
    f32 waitA_ = 0, waitB_ = 0;
    i32 cycles_ = 0;
    bool translation_ = false, automatic_ = false;
    bool moving_ = false, updated_ = false;
};

}  // namespace rabbids
