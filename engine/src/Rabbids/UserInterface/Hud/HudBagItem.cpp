#include "Rabbids/UserInterface/Hud/HudBagItem.h"

#include <cstdio>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// HudBagItem (source): the code of the inventory screen's slot element. The constructor and destructor, the parts'
// movie elements (made and removed with the slot's own), the update that sends the changed parts (the texts of the
// count and the maximum in their colour modes, the content's icon frame, the selection, the visibility), the setters
// that mark a part to send, the item type to icon table (iconRank) and the touch zone the mouse reaches on PC.
// Was: HudBagItem.cpp (never folded together with another file).
// Specified in docs/gameplay/inventory.md 9.4 and docs/gameplay/quest_items.md; the addresses are in HudBagItem.h.

namespace Rabbids {

namespace {

// The 1280 x 720 window the zone's rectangle is normalised over (0x10197DE0's input is a ratio of the window).
constexpr f32 kInverseWindowWidth = 0.00078125f;    // 1 / 1280
constexpr f32 kInverseWindowHeight = 0.0013888889f;  // 1 / 720

// The slot's clip origin in the screen the zone is placed in: the zone is the clip's place + (298, 168) (0x10125C30).
constexpr f32 kZoneOffsetX = 298.0f;
constexpr f32 kZoneOffsetY = 168.0f;

}  // namespace

HudBagItem::HudBagItem(const std::string& dpsId, const std::string& content, const std::string& count,
                       const std::string& max, const std::string& selection, u32 player)
    : HudElement(dpsId, player), contentId_(content), countId_(count), maxId_(max), selectionId_(selection) {}

HudBagItem::~HudBagItem() {
    // 0x10125AC0: the content, the count, the selection and the maximum removed
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    for (i32* partElement : {&content_, &count_, &selection_, &max_}) {
        if (*partElement != -1 && fire->playerActiveGet(player())) {
            fire->movieElementRemove(player(), *partElement);
            *partElement = -1;
        }
    }
}

void HudBagItem::elementCreate() {
    // 0x10126A70
    HudElement::elementCreate();
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    if (content_ == -1) content_ = fire->movieElementCreate(player(), contentId_.c_str());
    if (count_ == -1) count_ = fire->movieElementCreate(player(), countId_.c_str());
    if (selection_ == -1) selection_ = fire->movieElementCreate(player(), selectionId_.c_str());
    if (max_ == -1) max_ = fire->movieElementCreate(player(), maxId_.c_str());
}

namespace {

// The size of the buffer a count's font text is formatted into.
constexpr size_t kCountTextSize = 64;

// The icon ranks (the content clip's frames) that iconRank gives for no item and for a type it does not know.
constexpr i32 kIconNone = 1;     // no item (type -1): the empty slot's frame
constexpr i32 kIconUnknown = 2;  // every type the table does not list

// The types iconRank tests outside its switch: 0x218 and 0x25A..0x266 share one icon.
constexpr i32 kSharedIconTypeSingle = 0x218;
constexpr i32 kSharedIconTypeFirst = 0x25A;
constexpr i32 kSharedIconTypeLast = 0x266;
constexpr i32 kSharedIcon = 0x52;

// 0x101267F0's texts: a count in its colour mode's font colour, or none (mode 3)
std::string countText(i32 mode, i32 value, const char* otherColour) {
    const char* colour = otherColour;
    switch (mode) {
        case HudBagItem::kCountModeGreen:
            colour = "#99FF00";
            break;
        case HudBagItem::kCountModeRed:
            colour = "#CC0000";
            break;
        case HudBagItem::kCountModeNone:
            return std::string();
        case HudBagItem::kCountModeOrange:
            colour = "#FF9900";
            break;
        default:
            break;
    }

    char text[kCountTextSize];
    std::snprintf(text, sizeof text, "<font color=\"%s\">%d</font>", colour, value);
    return text;
}

}  // namespace

void HudBagItem::update(f32 dt) {
    // 0x101267F0
    HudElement::update(dt);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const u32 playerId = player();
    if ((partFlags_ & kPartCountText) && fire->isMovieElementValid(playerId, count_)) {
        // (the count's text in white when its mode has no colour of its own, the maximum's in black)
        fire->movieElementSetText(playerId, count_, countText(countMode_, countValue_, "#FFFFFF").c_str());  // vt+0x80

        // (The maximum's orange mode shows the count, +0x5C: the DLL's)
        const i32 maxShown = maxMode_ == kCountModeOrange ? countValue_ : maxValue_;
        fire->movieElementSetText(playerId, max_, countText(maxMode_, maxShown, "#000000").c_str());
        partFlags_ &= ~kPartCountText;
    }

    if ((partFlags_ & kPartContentFrame) && fire->isMovieElementValid(playerId, content_)) {
        fire->movieElementGotoFrame(playerId, content_, contentFrame_, false);  // vt+0x84
        partFlags_ &= ~kPartContentFrame;
    }

    if ((partFlags_ & kPartSelection) && fire->isMovieElementValid(playerId, selection_)) {
        fire->movieElementSetVisible(playerId, selection_, selected_ != 0);
        partFlags_ &= ~kPartSelection;
    }

    if (partFlags_ & kPartCountShown) {
        partFlags_ &= ~kPartCountShown;
        fire->movieElementSetVisible(playerId, count_, 0 < countShown_);
        if (fire->isMovieElementValid(playerId, max_)) fire->movieElementSetVisible(playerId, max_, 0 < countShown_);
    }
}

void HudBagItem::partsVisibleSet(bool visible) {
    // 0x10126390
    if (partsShown_ == visible) return;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    const u32 playerId = player();
    const bool contentValid = fire->isMovieElementValid(playerId, content_);
    if (contentValid) fire->movieElementSetVisible(playerId, content_, visible);
    const bool countValid = fire->isMovieElementValid(playerId, count_);
    if (countValid) fire->movieElementSetVisible(playerId, count_, visible);
    const bool maxValid = fire->isMovieElementValid(playerId, max_);
    if (maxValid) {
        fire->movieElementSetVisible(playerId, max_, visible);
        if (countValid && contentValid) partsShown_ = visible;
    }
}

void HudBagItem::typeSet(i32 type) {
    // 0x10126350
    if (type_ == type) return;
    partFlags_ |= kPartContentFrame;
    type_ = type;
    contentFrame_ = iconRank(type);
}

void HudBagItem::selectionSet(bool on) {
    // 0x10126710
    if (selected_ == i32(on)) return;
    partFlags_ |= kPartSelection;
    selected_ = on ? 1 : 0;
}

void HudBagItem::countShownSet(bool shown) {
    // 0x10126490
    if (countShown_ == i32(shown)) return;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player(), count_)) return;
    partFlags_ |= kPartCountShown;
    countShown_ = shown ? 1 : 0;
}

void HudBagItem::countsSet(i32 count, i32 max, i32 countMode, i32 maxMode) {
    // 0x10126450
    if (countValue_ == count && maxValue_ == max && countMode_ == countMode && maxMode_ == maxMode) return;
    partFlags_ |= kPartCountText;
    countValue_ = count;
    maxValue_ = max;
    countMode_ = countMode;
    maxMode_ = maxMode;
}

void HudBagItem::contentFrameSet(i32 frame) {
    // 0x101262E0
    if (frameSent_ == frame || content_ == -1) return;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player(), content_)) return;

    // 0x10096440 on the item itself: its own frame set to the content's element index, played
    // when `frame` isn't 0 (the DLL's: the slot's clip asked for that frame at its next update)
    frameSet(content_);
    flagsSet((flags() & ~kFlagFramePlays) | ((frame != 0 ? kFlagFramePlays : 0u) | kFlagFrameToSend));
    fire->movieElementGotoFrame(player(), content_, frame == -1 ? 1 : frame, false);
    frameSent_ = frame;
}

i32 HudBagItem::iconRank(i32 type) {
    // 0x10125D40
    // The table is one switch of the DLL's, kept whole (it has no steps to cut at): each row is
    //   case <item type>[, <more types with the same icon>]: return <icon rank, the content clip's frame>;
    // The item types are the game's own ids (docs/gameplay/inventory.md), the ranks the frames of the slot's content
    // clip, [V] from the DLL: neither has a name in the data, so they stay numbers.
    switch (type) {
        case -1:
            return kIconNone;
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
    if (type == kSharedIconTypeSingle || (kSharedIconTypeFirst <= type && type <= kSharedIconTypeLast))
        return kSharedIcon;
    return kIconUnknown;
}

void HudBagItem::positionSet(f32 x, f32 y) {
    // 0x101264D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(this->x() - x) != 0 && ai.MTH_FloatNullEpsilon(this->y() - y) != 0) return;
    positionKeep(x, y);
    if (zone_ == kNoZone || !zoneController_) return;
    f32 scaleX = 0, scaleY = 0, elementWidth = 0, elementHeight = 0;
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        fire->movieElementScaleGet(player(), element(), &scaleX, &scaleY);  // vt+0x98
        fire->movieElementSizeGet(player(), element(), &elementWidth, &elementHeight);  // vt+0x94
    }

    zoneController_->zoneMove(zone_, x * kInverseWindowWidth, y * kInverseWindowHeight,
                              elementWidth * scaleX * kInverseWindowWidth + x * kInverseWindowWidth,
                              elementHeight * scaleY * kInverseWindowHeight + y * kInverseWindowHeight);
}

void HudBagItem::zoneAdd(PlayerManager* controller) {
    // 0x10125C30
    if (controller) zoneController_ = controller;
    if (!zoneController_) return;
    const f32 x = (this->x() + kZoneOffsetX) * kInverseWindowWidth;
    const f32 y = (this->y() + kZoneOffsetY) * kInverseWindowHeight;
    if (zone_ != kNoZone) {
        zoneController_->zoneRemove(zone_);
        zone_ = kNoZone;
    }

    zone_ = zoneController_->zoneAdd(x, y, width() * kInverseWindowWidth + x, height() * kInverseWindowHeight + y);
}

void HudBagItem::zoneRemove() {
    // 0x10125D20
    if (zone_ != kNoZone && zoneController_) zoneController_->zoneRemove(zone_);
    zone_ = kNoZone;
}

bool HudBagItem::zonePressed() const {
    // 0x101F7600 (+0x2A1)
    return zone_ < kNoZone && zoneController_ && zoneController_->zonePressed(zone_);
}

void HudBagItem::reset() {
    // 0x101262A0
    partFlags_ |= kPartFlagsAll;
    zoneController_ = nullptr;
    zone_ = kNoZone;
    frameSent_ = -1;
    type_ = -1;
    contentFrame_ = 1;
    countShown_ = -1;
}

bool HudBagItem::zoneReleased() const {
    // 0x101F7650 (+0x2A3)
    return zone_ < kNoZone && zoneController_ && zoneController_->zoneReleased(zone_);
}

}  // namespace Rabbids
