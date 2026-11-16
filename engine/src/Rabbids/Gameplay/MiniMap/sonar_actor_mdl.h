#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Gameplay/MiniMap/sonar_actor.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::SonarActorMdl (hash 0x307F8C2F, 0x58 bytes, registration 0x101F1570 over 0x615C5E7A,
// factory 0x101F1540, vtable 0x1033C528): an object the minimap's sonar finds, by its sonar entry
// (+0x30, Rabbids/Gameplay/MiniMap/sonar_actor.h) registered while it's applied. No object of the PC
// data carries one [V: no .ai names its class]; the zombies' actors embed their own entry.
// docs/gameplay/minimap.md 4.
namespace rabbids {

class SonarActorMdl final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SonarActorMdl";
    static constexpr u32 kHash = 0x307F8C2F;

    explicit SonarActorMdl(const reflx::View& values);

    // 0x101F13D0: registered, out of the players list's (0x101F12C0); the reference released
    ~SonarActorMdl() override;

    // 0x101F1570's methods (vt+0x28): ApplyOn_CB (0x101F13A0 -> 0x101F1450) and ApplyOff_CB
    // (0x101F1370 -> 0x101F1440)
    static void methodsRegister();

    // vt+0x10 (0x101F1500): ApplyOn_CB and ApplyOff_CB hooked on its AI modifier's apply events
    // (0x14FFFF, 0x15FFFF; 0x1000B280); its entry reset (0x101F12E0)
    void reset() override;

    // vt+0x14 (0x101F1470): its entry registered as its object (0x101F10D0)
    void init() override;

    // vt+0x1C (0x101F1490): registered, its entry at its object's position (OBJ_PosGet), detectable
    void update(f32 dt) override;

    void applyOn();   // 0x101F1450: registered as its object
    void applyOff();  // 0x101F1440: out of the players list's (0x101F12C0)

private:
    SonarActor sonar_;  // +0x30
};

}  // namespace rabbids
