#include "rabbids/hud/hud_element.h"

#include "rabbids/interfaces.h"

namespace rabbids {

zd_HudElement::zd_HudElement(const std::string& dpsId, u32 player) : player_(player), dpsId_(dpsId) {}

zd_HudElement::~zd_HudElement() {
    // 0x10125350
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (element_ != -1 && fire && fire->zd_PlayerActiveGet(player_)) {
        fire->zd_MovieElementRemove(player_, element_);
        element_ = -1;
    }
}

void zd_HudElement::positionSet(f32 x, f32 y) {
    // 0x10125500
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(x_ - x) != 0 && ai.MTH_FloatNullEpsilon(y_ - y) != 0) return;
    flags_ |= 0x40;
    x_ = x;
    y_ = y;
    changed_ = true;
}

void zd_HudElement::scaleSet(f32 x, f32 y) {
    // 0x10125640
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(scaleX_ - x) != 0 && ai.MTH_FloatNullEpsilon(scaleY_ - y) != 0) return;
    flags_ |= 0x20;
    scaleX_ = x;
    scaleY_ = y;
}

void zd_HudElement::sizeSet(f32 width, f32 height) {
    // 0x101256B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatNullEpsilon(width_ - width) != 0 && ai.MTH_FloatNullEpsilon(height_ - height) != 0) return;
    flags_ |= 0x10;
    width_ = width;
    height_ = height;
    changed_ = true;
}

void zd_HudElement::visibleSet(bool visible) {
    // 0x10098A80
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const bool shown = fire && fire->isMovieElementVisible(player_, element_);  // vt+0x90
    if (shown != visible || (flags_ & 2) || bool(flags_ & 1) != visible)
        flags_ = (flags_ & ~1u) | (visible ? 1u : 0u) | 2u;
}

void zd_HudElement::placeRead() {
    // 0x101258C0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    fire->zd_MovieElementSizeGet(player_, element_, &width_, &height_);  // vt+0x94
    fire->zd_MovieElementPosGet(player_, element_, &x_, &y_);            // vt+0x9C
}

void zd_HudElement::placeKnow() {
    // 0x101253C0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (sizeKnown_ && changed_) return;
    if (fire && !sizeKnown_) fire->zd_MovieElementSizeGet(player_, element_, &width_, &height_);  // vt+0x94
    if (fire && !changed_) fire->zd_MovieElementPosGet(player_, element_, &x_, &y_);             // vt+0x9C
    changed_ = sizeKnown_ = true;
}

void zd_HudElement::positionGetRatio(f32* x, f32* y, i32 layout, bool ratio) {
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

void zd_HudElement::textSet(const std::string& text) {
    // 0x10125720
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->movieElementSetText(player_, element_, text.c_str());  // vt+0x80
}

void zd_HudElement::alphaSetIfChanged(f32 alpha) {
    // 0x100E2420
    if (g_AIFunctionTable->MTH_FloatNullEpsilon(alpha_ - alpha) != 0) return;
    flags_ |= 0x80;
    alpha_ = alpha;
}

void zd_HudElement::positionSetRatio(f32 x, f32 y, i32 layout, bool ratio) {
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

void zd_HudElement::update(f32) {
    // 0x10125740: while the element is valid (vt+0x8C) and its player active (vt+0x24)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, element_) || !fire->zd_PlayerActiveGet(player_)) return;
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

void zd_HudElement::elementCreate() {
    // 0x10125980
    if (element_ == -1 && g_FIRe_FIRe_Interface)
        element_ = g_FIRe_FIRe_Interface->zd_MovieElementCreate(player_, dpsId_.c_str());
}

}  // namespace rabbids
