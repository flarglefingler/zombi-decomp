#pragma once

#include "abi/ai_model.h"
#include "rabbids/flow/developer_menus/developer_menus.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids {

// _global.obj's AI, class 0x86A54A12, vtable 0x10335128.
// The font binding is mirrored; the developer menus (+0x38, +0x3C, +0x40, rabbids/flow/developer_menus)
// are made as the constructor makes them and only show with ZD_DEBUG=menu.
class BasicGlobal final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::BasicGlobal";
    explicit BasicGlobal(const reflx::View& values);
    ~BasicGlobal() override;
    static BasicGlobal* instance(); // DAT_10379DEC
    void zd_Reset() override;

    // vt+0x1C (0x1018DE90): the three developer menus' update
    void zd_Update(f32 dt) override;
    DeveloperMenus& menus() { return menus_; }

    // +0x4C: set while the game flow's state 0x16 (the developer pause) holds the world
    void pausedSet(bool on) { paused_ = on; }
    bool paused() const { return paused_; }

private:
    u32 fonts_ = 0;  // m_Fonts, +0x28
    DeveloperMenus menus_;  // +0x38, +0x3C, +0x40
    bool paused_ = false;   // +0x4C
};

}  // namespace rabbids
