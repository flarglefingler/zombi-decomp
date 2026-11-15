#include "rabbids/hud/hud_bag_item.h"

#include <cstdio>

#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

zd_HudBagItem::zd_HudBagItem(const std::string& dpsId, const std::string& content, const std::string& count,
                             const std::string& max, const std::string& selection, u32 player)
    : zd_HudElement(dpsId, player), contentId_(content), countId_(count), maxId_(max), selectionId_(selection) {}

zd_HudBagItem::~zd_HudBagItem() {
    // 0x10125AC0: the content, the count, the selection and the maximum removed
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    for (i32* e : {&content_, &count_, &selection_, &max_}) {
        if (*e != -1 && fire->zd_PlayerActiveGet(player())) {
            fire->zd_MovieElementRemove(player(), *e);
            *e = -1;
        }
    }
}

void zd_HudBagItem::elementCreate() {
    // 0x10126A70
    zd_HudElement::elementCreate();
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    if (content_ == -1) content_ = fire->zd_MovieElementCreate(player(), contentId_.c_str());
    if (count_ == -1) count_ = fire->zd_MovieElementCreate(player(), countId_.c_str());
    if (selection_ == -1) selection_ = fire->zd_MovieElementCreate(player(), selectionId_.c_str());
    if (max_ == -1) max_ = fire->zd_MovieElementCreate(player(), maxId_.c_str());
}

namespace {

// 0x101267F0's texts: a count in its colour mode's font colour, or none (mode 3)
std::string countText(i32 mode, i32 value, const char* otherColour) {
    const char* colour = otherColour;
    switch (mode) {
        case 1:
            colour = "#99FF00";
            break;
        case 2:
            colour = "#CC0000";
            break;
        case 3:
            return std::string();
        case 4:
            colour = "#FF9900";
            break;
        default:
            break;
    }

    char buf[64];
    std::snprintf(buf, sizeof buf, "<font color=\"%s\">%d</font>", colour, value);
    return buf;
}

}  // namespace

void zd_HudBagItem::update(f32 dt) {
    // 0x101267F0
    zd_HudElement::update(dt);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const u32 p = player();
    if ((partFlags_ & 2) && fire->isMovieElementValid(p, count_)) {
        fire->movieElementSetText(p, count_, countText(countMode_, countValue_, "#FFFFFF").c_str());  // vt+0x80

        // (The maximum's orange mode shows the count, +0x5C: the DLL's)
        const i32 maxShown = maxMode_ == 4 ? countValue_ : maxValue_;
        fire->movieElementSetText(p, max_, countText(maxMode_, maxShown, "#000000").c_str());
        partFlags_ &= ~2u;
    }

    if ((partFlags_ & 0x20) && fire->isMovieElementValid(p, content_)) {
        fire->movieElementGotoFrame(p, content_, contentFrame_, false);  // vt+0x84
        partFlags_ &= ~0x20u;
    }

    if ((partFlags_ & 0x80) && fire->isMovieElementValid(p, selection_)) {
        fire->movieElementSetVisible(p, selection_, selected_ != 0);
        partFlags_ &= ~0x80u;
    }

    if (partFlags_ & 0x40) {
        partFlags_ &= ~0x40u;
        fire->movieElementSetVisible(p, count_, 0 < countShown_);
        if (fire->isMovieElementValid(p, max_)) fire->movieElementSetVisible(p, max_, 0 < countShown_);
    }
}

void zd_HudBagItem::partsVisibleSet(bool visible) {
    // 0x10126390
    if (partsShown_ == visible) return;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const u32 p = player();
    const bool c = fire->isMovieElementValid(p, content_);
    if (c) fire->movieElementSetVisible(p, content_, visible);
    const bool n = fire->isMovieElementValid(p, count_);
    if (n) fire->movieElementSetVisible(p, count_, visible);
    const bool m = fire->isMovieElementValid(p, max_);
    if (m) {
        fire->movieElementSetVisible(p, max_, visible);
        if (n && c) partsShown_ = visible;
    }
}

void zd_HudBagItem::typeSet(i32 type) {
    // 0x10126350
    if (type_ == type) return;
    partFlags_ |= 0x20;
    type_ = type;
    contentFrame_ = iconRank(type);
}

void zd_HudBagItem::selectionSet(bool on) {
    // 0x10126710
    if (selected_ == i32(on)) return;
    partFlags_ |= 0x80;
    selected_ = on ? 1 : 0;
}

void zd_HudBagItem::countShownSet(bool shown) {
    // 0x10126490
    if (countShown_ == i32(shown)) return;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player(), count_)) return;
    partFlags_ |= 0x40;
    countShown_ = shown ? 1 : 0;
}

void zd_HudBagItem::countsSet(i32 count, i32 max, i32 countMode, i32 maxMode) {
    // 0x10126450
    if (countValue_ == count && maxValue_ == max && countMode_ == countMode && maxMode_ == maxMode) return;
    partFlags_ |= 2;
    countValue_ = count;
    maxValue_ = max;
    countMode_ = countMode;
    maxMode_ = maxMode;
}

void zd_HudBagItem::contentFrameSet(i32 frame) {
    // 0x101262E0
    if (frameSent_ == frame || content_ == -1) return;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player(), content_)) return;

    // 0x10096440 on the item itself: its own frame set to the content's element index, played
    // when `frame` isn't 0 (the DLL's: the slot's clip asked for that frame at its next update)
    frameSet(content_);
    flagsSet((flags() & ~4u) | ((frame != 0 ? 1u : 0u) | 2u) << 2);
    fire->movieElementGotoFrame(player(), content_, frame == -1 ? 1 : frame, false);
    frameSent_ = frame;
}

i32 zd_HudBagItem::iconRank(i32 type) {
    // 0x10125D40
    switch (type) {
        case -1:
            return 1;
        case 1:
            return 0x18;
        case 2:
            return 0x19;
        case 3:
            return 0x1A;
        case 4:
            return 0xB;
        case 6:
            return 10;
        case 7:
            return 0xC;
        case 8:
            return 0x1B;
        case 10:
            return 0x53;
        case 0xB:
            return 0x3A;
        case 0xC:
            return 0x29;
        case 0xD:
            return 0x33;
        case 0xE:
            return 0x31;
        case 0xF:
            return 0x34;
        case 0x10:
            return 0x3C;
        case 0x11:
            return 0x32;
        case 0x12:
            return 0x35;
        case 0x13:
            return 0x3D;
        case 0x14:
            return 0x3B;
        case 0x15:
            return 0x5E;
        case 0x16:
            return 0x5D;
        case 0x51:
            return 6;
        case 0x52:
            return 0xD;
        case 0x53:
            return 4;
        case 0x55:
            return 0x14;
        case 0x65:
            return 0x12;
        case 0x66:
            return 0xF;
        case 0x67:
            return 0x10;
        case 0x68:
            return 0x11;
        case 0x69:
            return 0x13;
        case 0x6A:
            return 0x36;
        case 0x6B:
            return 0x39;
        case 0x6C:
            return 0x37;
        case 0x6D:
            return 0x38;
        case 0x6E:
            return 0x5C;
        case 0xC9:
        case 0xCB:
            return 0x15;
        case 0xCA:
            return 0x16;
        case 0xCC:
            return 0x2B;
        case 0xCD:
            return 0x2F;
        case 0xCE:
            return 0x2C;
        case 0xCF:
            return 0x2E;
        case 0xD0:
            return 0x2D;
        case 0xD3:
        case 0xD5:
            return 0x5B;
        case 0xD4:
            return 0x5A;
        case 0x12D:
            return 0x53;
        case 0x12E:
            return 0x1C;
        case 0x12F:
            return 0x47;
        case 0x130:
            return 9;
        case 0x1C3:
            return 0x4B;
        case 0x1C4:
            return 0x4C;
        case 0x1C5:
            return 0x4F;
        case 0x1C6:
            return 0x4D;
        case 0x1C7:
            return 0x4A;
        case 0x1C8:
            return 0x4E;
        case 0x1F5:
            return 0x1D;
        case 0x1F6:
            return 0x1F;
        case 0x1F7:
            return 0x20;
        case 0x1F8:
            return 0x21;
        case 0x1F9:
            return 0x26;
        case 0x1FA:
        case 0x203:
        case 0x20B:
        case 0x20C:
        case 0x20D:
        case 0x20E:
            return 0x27;
        case 0x1FB:
            return 0x49;
        case 0x1FD:
            return 0x24;
        case 0x1FF:
            return 0x22;
        case 0x200:
            return 5;
        case 0x205:
        case 0x211:
        case 0x212:
            return 0x30;
        case 0x206:
        case 0x213:
            return 0x25;
        case 0x207:
            return 0x23;
        case 0x208:
            return 0x50;
        case 0x20A:
            return 0x56;
        case 0x20F:
            return 0x57;
        case 0x210:
            return 0x58;
        case 0x217:
            return 0x42;
        case 0x219:
            return 0x55;
        default:
            break;
    }

    // 0x218 and 0x25A..0x266: 0x52; 0x267 and above, and the rest below 0x25A: 2
    if (type == 0x218 || (0x25A <= type && type <= 0x266)) return 0x52;
    return 2;
}

void zd_HudBagItem::positionSet(f32 x, f32 y) {
    // 0x101264D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(this->x() - x) != 0 && ai.MTH_FloatNullEpsilon(this->y() - y) != 0) return;
    positionKeep(x, y);
    if (zone_ == 0x80 || !zoneController_) return;
    f32 sx = 0, sy = 0, w = 0, h = 0;
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        fire->zd_MovieElementScaleGet(player(), element(), &sx, &sy);  // vt+0x98
        fire->zd_MovieElementSizeGet(player(), element(), &w, &h);     // vt+0x94
    }

    constexpr f32 kX = 0.00078125f, kY = 0.0013888889f;  // 1 / 1280, 1 / 720
    zoneController_->zoneMove(zone_, x * kX, y * kY, w * sx * kX + x * kX, h * sy * kY + y * kY);
}

void zd_HudBagItem::zoneAdd(PlayerManager* controller) {
    // 0x10125C30
    if (controller) zoneController_ = controller;
    if (!zoneController_) return;
    constexpr f32 kX = 0.00078125f, kY = 0.0013888889f;
    const f32 x = (this->x() + 298.0f) * kX, y = (this->y() + 168.0f) * kY;
    if (zone_ != 0x80) {
        zoneController_->zoneRemove(zone_);
        zone_ = 0x80;
    }

    zone_ = zoneController_->zoneAdd(x, y, width() * kX + x, height() * kY + y);
}

void zd_HudBagItem::zoneRemove() {
    // 0x10125D20
    if (zone_ != 0x80 && zoneController_) zoneController_->zoneRemove(zone_);
    zone_ = 0x80;
}

bool zd_HudBagItem::zonePressed() const {
    // 0x101F7600 (+0x2A1)
    return zone_ < 0x80 && zoneController_ && zoneController_->zonePressed(zone_);
}

void zd_HudBagItem::reset() {
    // 0x101262A0
    partFlags_ |= 0xAF;
    zoneController_ = nullptr;
    zone_ = 0x80;
    frameSent_ = -1;
    type_ = -1;
    contentFrame_ = 1;
    countShown_ = -1;
}

bool zd_HudBagItem::zoneReleased() const {
    // 0x101F7650 (+0x2A3)
    return zone_ < 0x80 && zoneController_ && zoneController_->zoneReleased(zone_);
}

}  // namespace rabbids
