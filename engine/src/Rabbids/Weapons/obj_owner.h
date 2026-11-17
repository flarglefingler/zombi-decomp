#pragma once

#include "Abi/AiModel.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::ObjOwner (hash 0xFB21BA5A, registration 0x102479C0..0x10247B00; one reflected field, m_Owner at +0x30):
// names the object that owns the object carrying it. The aim assist's line of sight (0x102B31D0, through
// 0x1008EB10, the object's first instance of the class) lets a ray that hits such an object count as hitting
// its owner. No shipped object carries one (tools/level_scripts.py --classes lists none), so the line of sight
// always finds none; the class is registered so that an object that did would get its instance.
namespace Rabbids {

class ObjOwner final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ObjOwner";

    explicit ObjOwner(const reflx::View& values) : owner_(Tuning(values, kClassName).key("m_Owner")) {}

    // m_Owner's object (the reference's first resolved one), null for none
    OBJ* owner() const { return owner_ ? g_ai_EngineInterface->objectGet(owner_) : nullptr; }

private:
    u32 owner_ = 0;  // +0x30
};

}  // namespace Rabbids
