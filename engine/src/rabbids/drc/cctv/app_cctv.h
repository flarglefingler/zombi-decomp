#pragma once

#include <array>
#include <vector>

#include "rabbids/drc/drc_application.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/sound/sound_kit_player.h"

namespace rabbids {

// rabbids::APP_CCTV (0xC377C8FB), DRC app 27: 0x10228C40, vtable 0x10341820.
class APP_CCTV final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APP_CCTV";

    explicit APP_CCTV(const reflx::View& values);
    static void methodsRegister();
    void zd_Reset() override;
    void zd_Update(f32 dt) override;
    bool ready() override;
    void activeSet(bool on) override;
    void lettersUnlock();
    bool closeAsked() const { return closeAsked_; }

    // The tools' view (zd_CctvInfo): the filter, the ward, the row, the popup, the Letters of Dee, and the
    // frame of the pictos (all, guns, ammunition, supplies, Letters of Dee)
    i32 category() const { return category_; }
    i32 ward() const { return i32(ward_); }
    i32 row() const { return i32(row_); }
    i32 popup() const { return popup_; }
    bool lettersUnlocked() const { return lettersUnlocked_; }
    void pictoFrames(i32 (&out)[5]) const;

private:
    enum Clip : size_t {
        Popup,
        All,
        Ammo,
        Letters,
        Various,
        Weapon,
        Right,
        Left,
        Back,
        Area1,
        Pin1,
        Area2,
        Pin2,
        Area3,
        Pin3,
        PopupBack,
        PopupPin,
        PopupGuns,
        PopupAmmo,
        PopupHealth,
        PopupOther,
        ClipCount
    };

    struct Area {
        i32 level;
        bool scanned;
    };

    void wardsRead();
    void wardMove(i32 step);
    void areasRead();
    void screenRefresh();
    void popupSet(i32 row);
    void popupListsAnimate();
    void pinToggle(i32 level);
    void zonesClear();
    bool pressed(Clip clip) const;
    void iconsUpdate() override;

    struct Letter {
        i32 level;
        i32 item;
    };

    std::vector<Letter> letters_; // +0xDC m_deeLetters
    std::array<zd_HudElement, ClipCount> clips_;
    std::array<u32, ClipCount> zones_{};
    std::vector<i32> wards_;
    std::vector<Area> areas_;
    size_t ward_ = 0;  // +0x14C
    size_t row_ = 0; // +0x160
    f32 rowMoveTimer_ = 0, wardMoveTimer_ = 0; // +0x164, +0x168
    i32 popup_ = -1;   // +0x15C
    i32 category_ = -1; // +0x158: all (the summary), or 0 guns, 1 ammunition, 2 supplies, 4 the Letters of Dee
    bool closeAsked_ = false; // +0x155
    bool lettersUnlocked_ = false; // +0x1C9

    // +0x1C4..+0x1C7 (the constructor, 0x10228B5E): moving back
    std::array<bool, 4> listBack_{{true, true, true, true}};
    zd_SoundKitPlayer audio_;
};

}  // namespace rabbids
