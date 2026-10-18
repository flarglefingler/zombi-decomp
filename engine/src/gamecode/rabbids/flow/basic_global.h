#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

namespace rabbids {

// _global.obj's AI, class 0x86A54A12, vtable 0x10335128.
// The font binding is mirrored; the developer menus remain outside this port.
class BasicGlobal final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::BasicGlobal";
    explicit BasicGlobal(const reflx::View& values);
    ~BasicGlobal() override;
    static BasicGlobal* instance(); // DAT_10379DEC
    void zd_Reset() override;

private:
    u32 fonts_ = 0;  // m_Fonts, +0x28
};

}  // namespace rabbids
