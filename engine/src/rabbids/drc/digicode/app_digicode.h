#pragma once

#include <array>
#include <memory>

#include "rabbids/drc/drc_application.h"
#include "rabbids/sound/sound_kit_player.h"

namespace rabbids {
class zd_HudElement;
class zd_HudDrc;

// Registration 0x1022F0B0, PC vtable 0x10342358. FIRe HUD_DRC_SP supplies the keypad.
class APPDigicode final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPDigicode";
    explicit APPDigicode(const reflx::View& values);
    ~APPDigicode() override;
    void zd_Reset() override;             // 0x1022EF90
    void zd_Update(f32 dt) override;      // 0x1022E2D0
    void iconsUpdate() override;          // 0x1022DFA0
    std::string name() const override { return {}; }
    void activeSet(bool on) override;    // 0x1022D860
    bool ready() override;               // 0x1022D480
    void openingPhase(f32 dt) override { shownStart(dt); } // 0x101E3410
    void shownPhase(f32 dt) override {
        (void)dt;
        status_ = 1;
    } // 0x1022D370

    void closingPhase(f32 dt) override { (void)dt; }          // 0x1022D390
    void codeSet(i32 code) { code_ = code; }                 // 0x1022F190
    i32 zd_Digits() const { return entered_; }
    bool zd_Accepted() const { return accepted_; }

private:
    struct Button {
        u32 zone = 0x80;
        std::unique_ptr<zd_HudElement> element;
    };

    void zonesRemove();                  // 0x1022EEC0
    void buttonsReset();                 // 0x1022D5B0
    void numbersClear();
    void digit(i32 digit);               // 0x1022D3A0
    void erase();                        // 0x1022D240
    void validate();                     // 0x1022E0C0
    void sound(i32 item);
    void selectionUpdate(f32 dt);
    void elementsUpdate(f32 dt);

    zd_HudDrc* hudDrc_ = nullptr;
    Button valid_, cancel_;
    std::array<Button, 10> digits_;
    std::array<std::unique_ptr<zd_HudElement>, 4> numbers_;
    std::array<i32, 4> values_{};
    std::unique_ptr<zd_HudElement> green_, red_;
    i32 entered_ = 0, code_ = 1234;
    bool accepted_ = false, notice_ = false;
    f32 acceptedTime_ = 0;
    i32 selection_ = 0;                  // +0x190, 3 columns (1..9, erase/0/OK)
    f32 repeat_ = 0;                     // +0x194
    zd_SoundKitPlayer sounds_;
};
}  // namespace rabbids
