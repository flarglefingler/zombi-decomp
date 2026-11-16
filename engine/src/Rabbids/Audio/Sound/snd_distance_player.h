#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::SND_DistancePlayer (hash 0xE8648E1A, size 0x30, registration 0x10250F70, constructor
// 0x10250EC0, vtable 0x103455A0; base rabbids::AIBasic, no fields of its own): feeds the sound
// system's global parameter 20 (slib::ai vt+0x88 id 0xAA) with the distance between its object and
// the first active player's actor while its object applies. Mission 10's labyrinth chill
// (SND_Global20_Chill_Labyrinth) is the only one in the data; its script method switches it off.
// docs/formats/sound.md.
namespace rabbids {

class SND_DistancePlayer final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SND_DistancePlayer";

    explicit SND_DistancePlayer(const reflx::View& values);

    // vt+0x1C (0x10250DC0): the distance from the first active player's actor's object (0x102DB610;
    // the origin without one) to this object, as global parameter 20 of the sound system
    void update(f32 dt) override;

    // 0x10250D40 (Exec_ComputeStartStop {m_Start}): a zero m_Start sets global parameter 20 to 0; either
    // way the object applies or not as m_Start says
    void startStop(i32 start);

    // 0x10250F70's method (vt+0x28)
    static void methodsRegister();

    // Global parameter 20: slib::ai vt+0x88 id 0xAA (0x96 + 20)
    static constexpr u32 kGlobalParameterId = 0xAA;
};

}  // namespace rabbids
