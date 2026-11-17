#pragma once

#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Reflection/Reflection.h"

// DrcSmallApps (header): two small GamePad applications of the backpack's carousel, both drawn on FIRe's player 2.
// APPCharacterID (the DRC manager's application 22) is the survivor's identity card; APPWeaponLevel (application 23)
// is the weapons' handling skills and the HUD's weapon level notice. The code is in DrcSmallApps.cpp.
// Was: APPCharacterID.h, APPWeaponLevel.h.
// Specified in docs/gameplay/character_id.md and docs/gameplay/weapon_level.md.

namespace Rabbids {

class HudDrc;

// rabbids::APPCharacterID (hash 0x89B8D8DB, size 0xE0, registration 0x1021D770, the factory
// 0x1021D740: the base 0x101CE120, +0xDC 0; vtable 0x103410C8; DRC_APPCharacterID.obj, the DRC
// manager's application 22, of group 1: one of the backpack's carousel, "MY ID CARD"): the GamePad's
// identity card of the current survivor on FIRe's player 2 (HUD_COMMANDER: dps_character_id, the DRC
// manager's +0x6B8): set at the on (setCharacterIDEvent: the first and last names, the job, the age,
// the sex, the score, the kills, the survivor's number and the best score), its time survived
// (dps_time_survived, +0x6BC) written every update. docs/gameplay/character_id.md.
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

    bool ready_ = false;        // +0xD8
    HudDrc* hudDrc_ = nullptr;  // +0xDC
};

// rabbids::APPWeaponLevel (hash 0x13222034, size 0xF8, registration 0x10210450, the factory
// 0x10210420: the base 0x101CE120, +0xDC 0; vtable 0x1033DF20; DRC_AppWeaponLevel.obj, the DRC
// manager's application 23, of group 1: one of the backpack's carousel, "MY SKILLS"): the weapons'
// handling skills on FIRe's player 2 (HUD_COMMANDER: dps_application_weapon_level, the DRC manager's
// +0x6A0): at the on each of the six handling categories' name, level and kills to the next level
// (updateWeaponLevelEvent); and the HUD's weapon level notice (displayHUDWeaponLevelEvent), which the
// player's HUD update asks for every frame (0x100E4220 -> 0x10210140) and which shows once its delay
// is over, a level gained with its sound and loot log line. docs/gameplay/weapon_level.md.
class APPWeaponLevel final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPWeaponLevel";

    // The factory (0x10210420) with the reflected step_Almost (0x10210450)
    explicit APPWeaponLevel(const reflx::View& values);

    // vt+0x10 (0x10210400): the base's reset, not ready (+0xE0), no notice waiting (+0xF4 0)
    void reset() override;

    // vt+0x1C (0x102102F0): ready once vt+0x80 says so; the key guide (the base's); while on or asked
    // for by the carousel, the screen at the carousel's slide; the notice's delay counted, the notice
    // sent once it's over
    void update(f32 dt) override;

    // vt+0x70 (0x10210040): the base's; on, the DRC manager's elements shown and the six categories'
    // lines sent
    void activeSet(bool on) override;

    // vt+0x80 (0x1020FD50): the base's (0x101CF0B0), the game player's actor with an inventory, the
    // HUD's GamePad part (+0xDC)
    bool ready() override;

    // vt+0x8C (0x101E3410): the shown phase at once (vt+0x98)
    void openingPhase(f32 dt) override { shownStart(dt); }

    // 0x10210140(shown, category, level, kind, delay): the notice asked for. The same shown, category
    // and level: the same kind keeps the shorter delay (at least 1e-7), another kind is taken unless
    // one waits; a different one is taken at once. The delay at least 1e-7
    void levelNotice(i32 shown, i32 category, i32 level, i32 kind, f32 delay);

    // step_Almost (+0xD8): the kills to the next level from which the notice says "almost" (kind 1)
    u32 stepAlmost() const { return stepAlmost_; }

private:
    // 0x10210210(category, name): updateWeaponLevelEvent(category, its name, category, level, kills to
    // the next, step_Almost), the numbers "%d"
    void lineSend(i32 category, const std::string& name, i32 level, i32 progress) const;

    // 0x1020FDE0(shown, category, level, kind): kind 2 (a level gained) with the game player's actor,
    // its sound 0x18 and the loot log's "<file 7 0x23> <0x24> <level>" (kind 8); then
    // displayHUDWeaponLevelEvent(shown, category, level, kind)
    void noticeSend(i32 shown, i32 category, i32 level, i32 kind) const;

    u32 stepAlmost_ = 0;        // +0xD8 step_Almost (1 in the data)
    HudDrc* hudDrc_ = nullptr;  // +0xDC
    bool ready_ = false;        // +0xE0
    i32 noticeShown_ = 0;       // +0xE4
    i32 noticeCategory_ = 0;    // +0xE8
    i32 noticeLevel_ = 0;       // +0xEC
    i32 noticeKind_ = 0;        // +0xF0
    f32 noticeDelay_ = 0;       // +0xF4
};

}  // namespace Rabbids
