#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::SoundBankObject (class hash 0xA4C2A841, size 0x30; vtable 0x1034BC20): the AI of a
// survivor's sound bank object (PC_SoundBank_Male_01.obj ... in the kit worlds
// _kit_PC_SoundBank_*), whose sound kits (Pc_SoundBank_Commun.skm, ID 0: PC_Gen_Sfx.snk and
// PC_Weapon.snk; PC_SoundBank_<voice>.skm, ID 1) become the first-person puppet's (0x102BC930).
namespace rabbids {

class SoundBankObject final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundBankObject";

    explicit SoundBankObject(const reflx::View&) {}

    // vt+0x14 (0x102BDD50): the characters manager's sound bank object (+0xF4) is this one.
    void init() override;
};

}  // namespace rabbids
