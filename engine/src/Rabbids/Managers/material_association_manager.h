#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// The shipped MNG_Material_Association.obj maps a living skin material ID to its
// infected counterpart. 0x10279880 uses this manager for Shape_Manager kind 0.
namespace rabbids {

class MaterialAssociationManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MaterialAssociationManager";

    explicit MaterialAssociationManager(const reflx::View& values);
    void init() override;  // vtable +0x14, 0x102C8A30: CharactersCyclingManager +0xEC

    i32 zombieMaterial(i32 humanMaterial) const;  // 0x102C89F0: first match, else unchanged

private:
    struct Association {
        i32 human = 0, zombie = 0;
    };

    std::vector<Association> associations_;
};

}  // namespace rabbids
