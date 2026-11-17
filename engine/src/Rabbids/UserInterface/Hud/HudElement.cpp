#include "Rabbids/UserInterface/Hud/HudElement.h"

#include <cstdarg>
#include <cstdio>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"

// HudElement (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   hud_element.cpp                (no class of its own)
//   string_format.cpp              (no class of its own)
//   HudCrosshair.cpp               (no class of its own)

namespace Rabbids {

HudElement::HudElement(const std::string& dpsId, u32 player) : player_(player), dpsId_(dpsId) {}

HudElement::~HudElement() {
    // 0x10125350
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (element_ != -1 && fire && fire->playerActiveGet(player_)) {
        fire->movieElementRemove(player_, element_);
        element_ = -1;
    }
}

void HudElement::positionSet(f32 x, f32 y) {
    // 0x10125500
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(x_ - x) != 0 && ai.MTH_FloatNullEpsilon(y_ - y) != 0) return;
    flags_ |= 0x40;
    x_ = x;
    y_ = y;
    changed_ = true;
}

void HudElement::scaleSet(f32 x, f32 y) {
    // 0x10125640
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(scaleX_ - x) != 0 && ai.MTH_FloatNullEpsilon(scaleY_ - y) != 0) return;
    flags_ |= 0x20;
    scaleX_ = x;
    scaleY_ = y;
}

void HudElement::sizeSet(f32 width, f32 height) {
    // 0x101256B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(width_ - width) != 0 && ai.MTH_FloatNullEpsilon(height_ - height) != 0) return;
    flags_ |= 0x10;
    width_ = width;
    height_ = height;
    changed_ = true;
}

void HudElement::visibleSet(bool visible) {
    // 0x10098A80
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const bool shown = fire && fire->isMovieElementVisible(player_, element_);  // vt+0x90
    if (shown != visible || (flags_ & 2) || bool(flags_ & 1) != visible)
        flags_ = (flags_ & ~1u) | (visible ? 1u : 0u) | 2u;
}

void HudElement::placeRead() {
    // 0x101258C0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    fire->movieElementSizeGet(player_, element_, &width_, &height_);  // vt+0x94
    fire->movieElementPosGet(player_, element_, &x_, &y_);            // vt+0x9C
}

void HudElement::placeKnow() {
    // 0x101253C0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (sizeKnown_ && changed_) return;
    if (fire && !sizeKnown_) fire->movieElementSizeGet(player_, element_, &width_, &height_);  // vt+0x94
    if (fire && !changed_) fire->movieElementPosGet(player_, element_, &x_, &y_);             // vt+0x9C
    changed_ = sizeKnown_ = true;
}

void HudElement::positionGetRatio(f32* x, f32* y, i32 layout, bool ratio) {
    // 0x10125430
    placeKnow();
    f32 w = 1280.0f, h = 720.0f;
    if (ratio && layout == 0) {
        w = 684.0f;
        h = 384.0f;
    } else if (ratio && layout == 1) {
        w = 854.0f;
        h = 480.0f;
    }

    *x = x_ / w;
    *y = y_ / h;
}

void HudElement::textSet(const std::string& text) {
    // 0x10125720
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->movieElementSetText(player_, element_, text.c_str());  // vt+0x80
}

void HudElement::alphaSetIfChanged(f32 alpha) {
    // 0x100E2420
    if (g_AIFunctionTable->MTH_FloatNullEpsilon(alpha_ - alpha) != 0) return;
    flags_ |= 0x80;
    alpha_ = alpha;
}

void HudElement::positionSetRatio(f32 x, f32 y, i32 layout, bool ratio) {
    // 0x10125570
    f32 w = 1280.0f;
    if (!ratio) {
        y = y * 720.0f;
    } else if (layout == 0) {
        y = y * 384.0f;
        w = 684.0f;
    } else if (layout == 1) {
        y = y * 480.0f;
        w = 854.0f;
    } else {
        y = y * 720.0f;
    }

    positionSet(w * x, y);
    changed_ = true;  // +0x34
}

void HudElement::update(f32) {
    // 0x10125740: while the element is valid (vt+0x8C) and its player active (vt+0x24)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, element_) || !fire->playerActiveGet(player_)) return;
    if (flags_ & 2) {
        fire->movieElementSetVisible(player_, element_, (flags_ & 1) != 0);  // vt+0x74
        flags_ &= ~2u;
    }

    if (flags_ & 0x80) {
        fire->movieElementSetAlpha(player_, element_, alpha_);  // vt+0x78
        flags_ &= ~0x80u;
    }

    if (flags_ & 0x40) {
        fire->movieElementSetPosXY(player_, element_, x_, y_);  // vt+0x64
        flags_ &= ~0x40u;
    }

    if (flags_ & 0x20) {
        fire->movieElementSetScale(player_, element_, scaleX_, scaleY_);  // vt+0x68
        flags_ &= ~0x20u;
    }

    if (0.0f <= rotation_) fire->movieElementSetRotation(player_, element_, rotation_);  // vt+0x70
    if ((flags_ & 8) && (flags_ & 1)) {
        if (fire->movieElementGotoFrame(player_, element_, frame_, (flags_ >> 2) & 1)) flags_ &= ~8u;  // vt+0x84
    }

    if (flags_ & 0x10) {
        if (fire->movieElementSetSize(player_, element_, width_, height_)) flags_ &= ~0x10u;  // vt+0x6C
    }
}

void HudElement::elementCreate() {
    // 0x10125980
    if (element_ == -1 && g_FIRe_FIRe_Interface)
        element_ = g_FIRe_FIRe_Interface->movieElementCreate(player_, dpsId_.c_str());
}

std::string formatW(size_t size, size_t count, const char* format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    if (n < 0) return {};
    std::string s(buffer, size_t(n) < sizeof buffer ? size_t(n) : sizeof buffer - 1);

    // sizeOfBuffer > count: at most count characters (the CRT's truncation); otherwise the CRT
    // refuses a result that doesn't fit the buffer (an empty string, the invalid parameter
    // handler), which no caller here reaches
    if (count < size) {
        if (s.size() > count) s.resize(count);
    } else if (s.size() >= size) {
        s.clear();
    }

    return s;
}

namespace {
// [I] The game flags (DAT_10379E8C +0x10CC -> +0x84: bits 6 and 12, the multiplayer's keyboard
// player) are taken as clear. The universe's +0x10D4 is read from its saved options.
constexpr bool kMultiplayerKeyboard = false;
bool universeHidesCrosshairs() {
    const Universe* u = Universe::instance();
    return u && u->saves().optionBool("noCrosshair", false);
}
}  // namespace

Viseur::Viseur(const std::string& dpsId, u32 player) : Crosshair(player), dpsId_(dpsId) {}

Viseur::~Viseur() {
    // 0x101285B0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (element_ != -1 && fire && fire->playerActiveGet(player_)) {
        fire->movieElementRemove(player_, element_);
        element_ = -1;
    }
}

void Viseur::positionSet(f32 x, f32 y) {
    // 0x10128720
    x_ = x * 1280.0f;
    y_ = y * 720.0f;
}

void Viseur::scaleSet(f32 x, f32 y, bool send) {
    // 0x101287A0
    scaleX_ = x;
    scaleY_ = y;
    bits_ = (bits_ & ~4u) | (send ? 4u : 0u);
}

void Viseur::update(f32) {
    // 0x101287F0: while the element is valid, its place, the scale (with flag 4, or for the
    // multiplayer's keyboard player), the alpha (FIRe refuses 100, its default: outside 0-1), the
    // frame (+400 for the second set) stopped, and shown with flag 1 unless the universe hides it
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, element_)) return;
    fire->movieElementSetPosXY(player_, element_, x_, y_);
    if (kMultiplayerKeyboard || (bits_ & 4)) fire->movieElementSetScale(player_, element_, scaleX_, scaleY_);
    fire->movieElementSetAlpha(player_, element_, alpha_);
    fire->movieElementGotoFrame(player_, element_, (bits_ & 2) ? frame_ + 400 : frame_, false);
    fire->movieElementSetVisible(player_, element_, (bits_ & 1) && !universeHidesCrosshairs());
}

void Viseur::elementCreate() {
    // 0x101289B0
    if (g_FIRe_FIRe_Interface) element_ = g_FIRe_FIRe_Interface->movieElementCreate(player_, dpsId_.c_str());
}

ViseurDouble::ViseurDouble(const std::string& dpsId, const std::string& subDpsId, u32 player)
    : Viseur(dpsId, player), subDpsId_(subDpsId) {
    // 0x10128540
    kind_ = 2;
}

ViseurDouble::~ViseurDouble() {
    // 0x10128610 (then the base's)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (subElement_ != -1 && fire && fire->playerActiveGet(player_)) {
        fire->movieElementRemove(player_, subElement_);
        subElement_ = -1;
    }
}

void ViseurDouble::update(f32 dt) {
    // 0x10128900: the base's, then the second element's place, scale and alpha
    Viseur::update(dt);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, subElement_)) return;
    fire->movieElementSetPosXY(player_, subElement_, subX_, subY_);
    fire->movieElementSetScale(player_, subElement_, subScaleX_, subScaleY_);
    fire->movieElementSetAlpha(player_, subElement_, subAlpha_);
}

void ViseurDouble::elementCreate() {
    // 0x101289E0
    if (!g_FIRe_FIRe_Interface) return;
    element_ = g_FIRe_FIRe_Interface->movieElementCreate(player_, dpsId_.c_str());
    subElement_ = g_FIRe_FIRe_Interface->movieElementCreate(player_, subDpsId_.c_str());
}

}  // namespace Rabbids
