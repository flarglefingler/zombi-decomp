#pragma once

#include <array>
#include <memory>

#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Audio/SoundPlayers.h"

namespace Rabbids {
class HudElement;
class HudDrc;

// Registration 0x1022F0B0, PC vtable 0x10342358. FIRe HUD_DRC_SP supplies the keypad.
class APPDigicode final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPDigicode";
    explicit APPDigicode(const reflx::View& values);
    ~APPDigicode() override;
    void reset() override;             // 0x1022EF90
    void update(f32 dt) override;      // 0x1022E2D0
    void iconsUpdate() override;          // 0x1022DFA0
    std::string name() const override { return {}; }
    void activeSet(bool on) override;    // 0x1022D860
    bool ready() override;               // 0x1022D480
    void openingPhase(f32 dt) override { shownStart(dt); } // 0x101E3410
    void shownPhase(f32 dt) override {  // 0x1022D370: stays on (m_status 1)
        (void)dt;
        m_status = kStatusOn;
    }

    void closingPhase(f32 dt) override { (void)dt; }          // 0x1022D390
    void codeSet(i32 code) { code_ = code; }                 // 0x1022F190
    i32 digits() const { return entered_; }
    bool accepted() const { return accepted_; }

private:
    struct Button {
        u32 zone = 0x80;
        std::unique_ptr<HudElement> element;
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

    HudDrc* hudDrc_ = nullptr;
    Button valid_, cancel_;
    std::array<Button, 10> digits_;
    std::array<std::unique_ptr<HudElement>, 4> numbers_;
    std::array<i32, 4> values_{};
    std::unique_ptr<HudElement> green_, red_;
    i32 entered_ = 0;  // the digits typed so far (up to 4)
    i32 code_ = 1234;  // the lock's code (codeSet)
    bool accepted_ = false;
    bool notice_ = false;
    f32 acceptedTime_ = 0;  // the seconds since the right code
    i32 selection_ = 0;                  // +0x190, 3 columns (1..9, erase/0/OK)
    f32 repeat_ = 0;                     // +0x194
    SoundKitPlayer sounds_;
};
}  // namespace Rabbids
