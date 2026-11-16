#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::MiniMap_Sector (hash 0x87DCD0FD, 0x50 bytes, registration 0x101EFBB0 over 0x615C5E7A,
// factory 0x101EFB70, vtable 0x1033C298): a zone of the minimap's (LD_ZDE_MiniMap_n_NavAreaID), its
// reflected values only: m_defaultVisible (+0x30), m_graphVisual (+0x34, an object reference) and
// m_heightOffset (+0x3C). Its vtable keeps the base's reset, init, start and update (0x101FFEF0,
// 0x1019F8A0): nothing reads it on PC [V: no reader of its class (0x87DCD0FD) or its fields in the
// DLL besides its registration]. docs/gameplay/minimap.md 2.
namespace rabbids {

class MiniMap_Sector final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_Sector";
    static constexpr u32 kHash = 0x87DCD0FD;

    explicit MiniMap_Sector(const reflx::View& values);

    bool defaultVisible() const { return defaultVisible_; }  // m_defaultVisible (+0x30)
    u32 graphVisual() const { return graphVisual_; }         // m_graphVisual (+0x34)
    f32 heightOffset() const { return heightOffset_; }       // m_heightOffset (+0x3C)

private:
    bool defaultVisible_ = false;
    u32 graphVisual_ = 0;
    f32 heightOffset_ = 0;
};

}  // namespace rabbids
