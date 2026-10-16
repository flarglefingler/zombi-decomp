#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::C4_Wall (hash 0xD59B5579, registration 0x101837C0's class info 0x10358430, vtable
// 0x10334B58): a wall the player blows up with a C4 charge (PFB_GPE_C4_Blocker). Its init
// (0x10184350) sets it up by its save's state (0x101BDF10, 0x10183C90), which switches its
// MiniMap_Danger's AI modifier off and retires it whatever the state; the charge planted (its
// interaction's 0x10184240) applies it again, its radius the explosion's, alerted: the C4's ring is
// on the minimap only while its charge counts down. docs/gameplay/minimap.md 4.7.
// Only the danger's part of its init is mirrored; the walls' visuals, collisions and charge by
// the saved state, the interaction, the countdown and the explosion (0x10184500) aren't
// (docs/deviations.md T220 (3)), so its ring never shows here.
namespace rabbids {

class C4_Wall final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::C4_Wall";
    static constexpr u32 kHash = 0xD59B5579;

    explicit C4_Wall(const reflx::View& values) { (void)values; }

    // vt+0x14 (0x10184350) -> 0x10183C90(its saved state): its MiniMap_Danger's AI modifier off
    // (MDF_ControlApplySet(0)) and retired (0x101F0EC0)
    void zd_Init() override;
};

}  // namespace rabbids
