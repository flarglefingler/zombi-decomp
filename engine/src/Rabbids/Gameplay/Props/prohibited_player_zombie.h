#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::ProhibitedPlayerZombie (hash 0xE77EFB0F, size 0x24, registration 0x1018D910, constructor
// 0x1018D8B0, vtable 0x10335098; the 98 AI_NoRespawn objects of the revisit worlds, each a zone): a
// place where the player's dead survivor doesn't come back as a zombie. Its object is on the game
// manager's list (+0x4FC) from the class's init (vt+0x14, 0x1018D870) until its destructor
// (0x1018D810); a death inside one of its zones is moved to the object's position
// (rabbids::GameManager::prohibitedZoneMove, docs/gameplay/flow/death.md 4). It has no fields.
namespace rabbids {

class ProhibitedPlayerZombie final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ProhibitedPlayerZombie";

    explicit ProhibitedPlayerZombie(const reflx::View&) {}
    ~ProhibitedPlayerZombie() override;

    // vt+0x14 (0x1018D870): with the game manager (the AI manager's +0x44), the object added to its list
    void init() override;
};

}  // namespace rabbids
