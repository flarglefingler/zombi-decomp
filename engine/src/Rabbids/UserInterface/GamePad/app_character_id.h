#pragma once

#include "Rabbids/UserInterface/GamePad/drc_application.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::APPCharacterID (hash 0x89B8D8DB, size 0xE0, registration 0x1021D770, the factory
// 0x1021D740: the base 0x101CE120, +0xDC 0; vtable 0x103410C8; DRC_APPCharacterID.obj, the DRC
// manager's application 22, of group 1: one of the backpack's carousel, "MY ID CARD"): the GamePad's
// identity card of the current survivor on FIRe's player 2 (HUD_COMMANDER: dps_character_id, the DRC
// manager's +0x6B8): set at the on (setCharacterIDEvent: the first and last names, the job, the age,
// the sex, the score, the kills, the survivor's number and the best score), its time survived
// (dps_time_survived, +0x6BC) written every update. docs/gameplay/character_id.md.
namespace rabbids {

class HudDrc;

class APPCharacterID final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPCharacterID";

    explicit APPCharacterID(const reflx::View& values) : DRCApplication(values) {}

    // vt+0x10 (0x1021D720): the base's reset, not ready (+0xD8)
    void reset() override;

    // vt+0x1C (0x1021D5E0): ready once vt+0x80 says so; the key guide (the base's, vt+0x64); while
    // on or asked for by the carousel, the card at the carousel's slide and the time survived
    void update(f32 dt) override;

    // vt+0x70 (0x1021D4E0): the base's; on, the card's event and the DRC manager's elements shown
    void activeSet(bool on) override;

    // vt+0x80 (0x1021D320): the base's (0x101CF0B0), the game player's actor with an inventory, the
    // HUD's GamePad part (+0xDC) and the DRC manager (+0x94)
    bool ready() override;

    // vt+0x8C (0x101E3410): the shown phase at once (vt+0x98)
    void openingPhase(f32 dt) override { shownStart(dt); }

private:
    // 0x1021D3C0(name, job, age, sex, score, kills, deaths, best): setCharacterIDEvent on player 2 with
    // the name cut at its first space, the numbers "%d" (the deaths + 1: the survivor's number)
    void cardSend(const std::string& name, const std::string& job, const std::string& age, const std::string& sex,
                  u32 score, u32 kills, u32 deaths, u32 best) const;

    bool ready_ = false;           // +0xD8
    HudDrc* hudDrc_ = nullptr;  // +0xDC
};

}  // namespace rabbids
