#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::MiniMap_AreaText (hash 0x3E429644, 0x50 bytes, registration 0x101F1EA0 over 0x615C5E7A,
// factory 0x101F1E60, vtable 0x1033C5C8): an exit's name on the minimap (LD_MiniMap_AreaText_*:
// "Brick Lane Markets", "Victoria Memorial", ...), which the minimap shows as one of its four exits
// (dps_minimap_sortie1..4 and their texts, 0x101E86E0) once its macro map link is open or its hub
// analysed. Applied, it's on the players list's area texts (rabbids::PlayerManager's minimap
// lists). docs/gameplay/minimap.md 2, 6.
namespace rabbids {

class MiniMap_AreaText final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_AreaText";
    static constexpr u32 kHash = 0x3E429644;

    explicit MiniMap_AreaText(const reflx::View& values);

    // 0x101F1A70: (with the players list) out of its area texts (0x101F1CD0)
    ~MiniMap_AreaText() override;

    // 0x101F1EA0's methods (vt+0x28): ApplyOn_CB (0x101F1A40 -> 0x101F1B20) and ApplyOff_CB
    // (0x101F1A10 -> 0x101F1AF0)
    static void methodsRegister();

    // vt+0x18 (0x101F1DF0): ApplyOn_CB and ApplyOff_CB hooked on its AI modifier's apply events
    // (0x14FFFF, 0x15FFFF; 0x1000B280); (with the players list) on its area texts (0x101F1BD0)
    void start() override;

    // 0x101F1B20 (ApplyOn_CB) / 0x101F1AF0 (ApplyOff_CB): on, off the players list's area texts
    void applyOn();
    void applyOff();

    // 0x101F1B50: shown: mb_Visible; else the macro map's (application 24, 0x102AABF0(0x18)) link
    // m_MacroMapLink open (+0x6B8 + 8 × link; past 9 closed; true without the macro map) and its
    // hub (m_CCTV_Hub, whose object's scanner pickable, 0x1001B0F0) analysed (0x101E0570; true
    // without a hub or a pickable)
    bool shown() const;

    i32 macroMapLink() const { return m_MacroMapLink; }        // m_MacroMapLink (+0x30)
    i32 areaText() const { return m_AreaText; }                // m_AreaText (+0x34)
    i32 textAlign() const { return m_TextAlign; }              // m_TextAlign (+0x38): 0 left, 1 right, else centre
    bool useSpecificFloor() const { return m_Use_Specific_MiniMap_Floor; }  // m_Use_Specific_MiniMap_Floor (+0x44)
    i32 specificFloor() const { return m_Specific_MiniMap_Floor_ID; }         // m_Specific_MiniMap_Floor_ID (+0x48)

private:
    i32 m_MacroMapLink = 0;         // +0x30 m_MacroMapLink (an enum's value)
    i32 m_AreaText = 0;             // +0x34 m_AreaText (the MiniMap's m_AreaTextNameToOasis's names)
    i32 m_TextAlign = 0;            // +0x38 m_TextAlign
    u32 m_CCTV_Hub = 0;               // +0x3C m_CCTV_Hub (an object reference)
    bool m_Use_Specific_MiniMap_Floor = false;  // +0x44 m_Use_Specific_MiniMap_Floor
    i32 m_Specific_MiniMap_Floor_ID = 0;          // +0x48 m_Specific_MiniMap_Floor_ID
    bool visible_ = false;           // +0x4C mb_Visible
};

}  // namespace rabbids
