#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// MNG_Color_Definition.reflx: skin and garment colours. The DLL's 0x102C60A0 looks up
// m_ColorsList by m_Id and returns m_Color, or 0x7F000000 when absent.
namespace rabbids {
class EnumColorManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumColorManager";
    explicit EnumColorManager(const reflx::View& values);
    void init() override;
    u32 color(i32 id) const;

private:
    struct Entry {
        i32 id;
        u32 rgba;
    };

    std::vector<Entry> colors_;
};
}  // namespace rabbids
