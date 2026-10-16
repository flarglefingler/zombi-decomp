#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

namespace rabbids {
// 0x101F0CA0 (0x452DC1DA): the danger marker carried by a mine. The MiniMap's
// display consumer remains the existing T90 gap; the PlayerManager owns the list.
class MiniMap_Danger final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_Danger";
    explicit MiniMap_Danger(const reflx::View&);
    ~MiniMap_Danger() override;
    void zd_Reset() override;
    void zd_Start() override;
    bool explosionSet(zd_OBJ* effect); // 0x101F0ED0
    void triggeredSet(bool on) { flags_ = 3 | (on ? 4 : 0); } // 0x101F0EA0
    void retire() { retired_ = true; } // 0x101F0EC0
    f32 radius() const { return radius_; }
    u32 flags() const { return flags_; }
private:
    static void applyOn(ai::Model*);
    static void applyOff(ai::Model*);
    i32 radiusType_ = 0; // +0x30
    f32 radius_ = 0; // +0x34
    bool retired_ = false; // +0x38
    u32 flags_ = 3; // +0x3C
};
}
