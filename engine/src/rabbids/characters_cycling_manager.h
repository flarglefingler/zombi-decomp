#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::CharactersCyclingManager (MNG_CharactersCycling.obj's AI, in the kit world
// _kit_fixe; registration 0x102BD9F0, size 0x100): the survivors the player cycles through. Only
// what the first-person puppet needs is here: m_PlayerPuppetFixedPartFirst, the object whose
// modifiers make a survivor the player's puppet, and the sound bank object whose sound kits it
// gets (0x102BC930; docs/player.md, Objects).
namespace rabbids {

class CharactersCyclingManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CharactersCyclingManager";

    explicit CharactersCyclingManager(const reflx::View& manager);
    ~CharactersCyclingManager() override;
    void zd_Init() override;

    // [I] How the gamecode reaches the manager isn't traced: the one in the world.
    static CharactersCyclingManager* instance();

    // m_PlayerPuppetFixedPartFirst's key (0x102BC930 reads the fixed parts at +0x88 and +0x90).
    u32 playerPuppetFixedPartFirst() const { return fixedPartFirst_; }

    // +0xF4: the survivor's sound bank object, whose object's sound kits the puppet gets
    // (0x102BC930); set by its init (0x102BD710). Null until one is loaded.
    void setSoundBankObject(ai::Model* bank) { soundBankObject_ = bank; }
    ai::Model* soundBankObject() const { return soundBankObject_; }

private:
    u32 fixedPartFirst_ = 0;
    ai::Model* soundBankObject_ = nullptr;
};

}  // namespace rabbids
