#include "rabbids/interactive_callback.h"

#include <cmath>

#include "rabbids/ai_manager.h"
#include "rabbids/hud_active_text.h"
#include "rabbids/interactive_objects_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {
// 0x102FF6F0: the rows X, Y, Z of a frame from a sight and a banking: Y and Z normalised (zero when
// null), X = Y × Z (Z.y + 1 first when that's within 1e-7 of zero) normalised, then Z = X × Y
void frameRows(core::Vec3 sight, core::Vec3 banking, core::Vec3 rows[3]) {
    auto unit = [](core::Vec3 v) {
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (l == 0.0f) return core::Vec3{};
        const f32 inv = 1.0f / l;
        return core::Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    core::Vec3 y = unit(sight), z = unit(banking);
    core::Vec3 x{y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        z.y = z.y + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }
    const f32 l = std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
    if (l == 0.0f) {
        x = {};
    } else {
        const f32 inv = 1.0f / l;
        x = {inv * x.x, inv * x.y, inv * x.z};
    }
    z = {y.z * x.y - y.y * x.z, y.x * x.z - y.z * x.x, y.y * x.x - y.x * x.y};
    rows[0] = x;
    rows[1] = y;
    rows[2] = z;
}
}  // namespace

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

void InteractiveCallback::objectSet(zd_OBJ* o, zd_MDF* m) {
    // 0x1015E270 (the AI modifier, +0x20, is the owner's: the door sets it before)
    object = o;
    modifier = m;
    if (!o) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Vec3 position, sight, banking;
    ai.OBJ_PosInitGet(o, &position);
    ai.OBJ_SightInitGet(o, &sight);
    ai.OBJ_BankingInitGet(o, &banking);
    frameRows(sight, banking, initRows_);  // +0x1DC
    initPosition_ = position;              // +0x20C
}

void InteractiveCallback::zd_Reset() {
    // 0x1015E440
    InteractiveTemplate::zd_Reset();
    displayed_ = displayed2_ = false;  // (u16 +0x158)
    animSaved_ = -1;                    // vt+0xFC
    if (object) basePosition_ = object->zd_PosGet();
    timer_ = -1.0f;      // +0x254
    timedUser_ = nullptr;  // +0x250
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
            // m_Position through the object's initial frame (+0x1DC)
            const core::Vec3 p = localPosition_;
            const core::Vec3* r = initRows_;
            local = {r[1].x * p.y + p.x * r[0].x + r[2].x * p.z, r[0].y * p.x + r[1].y * p.y + r[2].y * p.z,
                     r[0].z * p.x + r[1].z * p.y + r[2].z * p.z};
        }
    }
    const core::Vec3 g{globalPosition_.x + local.x, globalPosition_.y + local.y, globalPosition_.z + local.z};
    position_ = {basePosition_.x + g.x, basePosition_.y + g.y, basePosition_.z + g.z};
    // The base direction turned by m_Direction about Z (FUN_10301500, DAT_1035C0E8)
    direction_ = rotateCW(baseDirection_, directionDeg_ * 0.017453292f, core::Vec3{0, 0, 1});
    // A timed text's end: hidden from the HUD (0x1012F9B0 / 0x1012E530 for the user it was shown
    // to), the text it replaced back, the prompt shown again with it when it was showing. [I] Player
    // 0's actor's vt+0x12C and 0x100E6330 after it aren't mirrored (docs/deviations.md T24).
    if (-1.0f < timer_) {
        timer_ = timer_ - dt;
        if (timer_ <= 0.0f) {
            const bool showing = displayed_ || displayed2_;
            timer_ = -1.0f;
            if (timedUser_) {
                zd_HudActiveTextSet(false, "");
                timedUser_ = nullptr;
            }
            text_ = savedText_;  // 0x10098A10(+0x258)
            if (showing) promptRefresh();
        }
    }
}

void InteractiveCallback::promptRefresh() {
    // 0x1015E020
    if (!displayed_) {
        if (displayed2_) {
            displayed2_ = false;  // (vt+0x5C(1): no secondary display here)
            return;
        }
    } else {
        displayed_ = false;
    }
    promptShow(true);
}

void InteractiveCallback::timedTextShow(const StringStruct& s, f32 seconds) {
    // 0x1015DF70
    if (timer_ != -1.0f) return;
    const AIManager* am = AIManager::instance();
    if (const InteractiveObjectsManager* m = am ? am->interactiveObjects() : nullptr; m && m->anyBusy()) return;
    savedText_ = text_;  // 0x100501D0 into +0x258
    text_ = s;           // 0x10098A10
    promptRefresh();     // (the same steps, inlined)
    timer_ = seconds;
    timedUser_ = user();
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
    // 0x1015E300: the begin delegate (+0x188) may refuse
    if (beginCheck_ && !beginCheck_(player)) return;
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
