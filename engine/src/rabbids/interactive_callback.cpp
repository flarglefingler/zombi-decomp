#include "rabbids/interactive_callback.h"

#include <cmath>

#include "rabbids/hud_active_text.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"
#include "rabbids/vector.h"

namespace rabbids {

InteractiveCallback::InteractiveCallback(const reflx::View& values)
    : InteractiveTemplate(values, kClassName), text_(values, "m_Text") {
    Tuning t(values, kClassName);
    button_ = t.i("m_Button");
    additionalButton_ = t.i("m_AdditionalButton");
    press_ = t.i("m_Press");
    duration_ = t.f("m_InteractionDuration");
    reachPosition_ = t.b("m_Reach_Position");
    speedAtPosition_ = t.f("m_SpeedAtInteractionPosition");
    allowedAngle_ = t.f("m_AllowedAngle");
    range_ = t.f("m_Range");
    angle_ = t.f("m_Angle");
    directionDeg_ = t.f("m_Direction");
    localPosition_ = t.v("m_Position");
    globalPosition_ = t.v("m_PositionGlobal");
    for (size_t i = 0; i < 2; i++) zone_[i] = values.vec3Element("m_ZoneInteraction", i).value_or(core::Vec3{});
    checkCollision_ = t.b("m_CheckCollisionToInteract");
    positionUpdate_ = t.b("m_InteractivePositionUpdate");
    force_ = t.b("m_ForceInteraction");
    animToPlay_ = t.i("m_AnimToPlay");
}

void InteractiveCallback::zd_Reset() {
    // 0x1015E440
    InteractiveTemplate::zd_Reset();
    displayed_ = false;  // (u16 +0x158: +0x159 too)
    animSaved_ = -1;     // vt+0xFC(−1)
    if (object) basePosition_ = object->zd_PosGet();
    pointHeight_ = globalPosition_.z + localPosition_.z;
}

void InteractiveCallback::update(f32 dt) {
    // 0x1015D790
    InteractiveTemplate::zd_Update(dt);  // 0x10161300
    core::Vec3 local;
    if (object) {
        if (positionUpdate_) {
            g_AIFunctionTable->OBJ_VecLocalToGlobal(object, &localPosition_, &local);
        } else {
            // (m_Position through the object's initial matrix, +0x1DC: no shipped ladder; [I] taken
            // through its current one)
            g_AIFunctionTable->OBJ_VecLocalToGlobal(object, &localPosition_, &local);
        }
    }
    const core::Vec3 g{globalPosition_.x + local.x, globalPosition_.y + local.y, globalPosition_.z + local.z};
    position_ = {basePosition_.x + g.x, basePosition_.y + g.y, basePosition_.z + g.z};
    // The base direction turned by m_Direction about Z (FUN_10301500, DAT_1035C0E8)
    direction_ = rotateCW(baseDirection_, directionDeg_ * 0.017453292f, core::Vec3{0, 0, 1});
}

bool InteractiveCallback::aimBox(core::Vec3* lo, core::Vec3* hi) const {
    // 0x1015E0B0: none when both corners are zero (the bits of the six floats but the signs)
    auto zero = [](core::Vec3 v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; };
    if (zero(zone_[0]) && zero(zone_[1])) return false;
    *lo = zone_[0];
    *hi = zone_[1];
    return true;
}

void InteractiveCallback::startUse(zd_Player* player) {
    // 0x1015E300 (the pre-use delegate, +0x188: none here)
    InteractiveTemplate::startUse(player);  // 0x10161CE0
    if (animSaved_ == -1) animSaved_ = animToPlay_;  // vt+0xFC
    animToPlay_ = animSaved_;                        // vt+0xF8
}

void InteractiveCallback::use(zd_Player* player) {
    // 0x1015E380
    InteractiveTemplate::use(player);
    if (activation_) activation_();
}

void InteractiveCallback::promptShow(bool show) {
    // 0x1015DB70 (its filter delegate, +0x1C0: none). Not when forced (m_ForceInteraction); shown
    // once (+0x158) when it has a text and its object renders (OBJ_IsRender) or has custom bit 2.
    // (The HUD's quick-select page, 0x10010C50, and the button's glyph aren't kept: hud_active_text.h)
    if (!user() || force_) return;
    if (!show) {
        if (displayed_) {
            displayed_ = false;
            zd_HudActiveTextSet(false, "");
        }
        return;
    }
    const std::string text = text_.text();
    if (displayed_ || text.empty()) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (object && ai.OBJ_IsRender(object) == 0 && (ai.OBJ_CustomBitsGet(object) & 2) == 0) return;
    displayed_ = true;
    zd_HudActiveTextSet(true, text);
}

}  // namespace rabbids
