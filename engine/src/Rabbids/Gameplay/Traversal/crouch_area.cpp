#include "Rabbids/Gameplay/Traversal/crouch_area.h"

#include <cmath>

#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

CrouchArea::CrouchArea(const reflx::View& values) : InteractiveTemplate(values, kClassName), m_Text(values, "m_Text") {
    Tuning t(values, kClassName);
    m_AllowedAngle = t.f("m_AllowedAngle");
    m_AllowedVerticalAngle = t.f("m_AllowedVerticalAngle");
    m_Range = t.f("m_Range");
    m_Angle = t.f("m_Angle");
    m_InteractionOnlyInZDE = t.b("m_InteractionOnlyInZDE");
    m_NoZombieGrab = t.b("m_NoZombieGrab");
}

void CrouchArea::reset() {
    // 0x10179BB0
    InteractiveTemplate::reset();

    // (Callback_ControlApplyOn / Off hooked on the object's apply events 0x14FFFF / 0x15FFFF, which
    // enable and disable the area: no such events here, the area stays enabled)
    type_ = 2;
    enabledSet(true);
    Gear::Mat4 m;
    object->matrixGetM44(&m);  // rows X +0xFC, Y +0x10C, Z +0x11C, T +0x12C
    const Gear::Vec3 X{m.at(0, 0), m.at(1, 0), m.at(2, 0)}, Y{m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    const Gear::Vec3 T{m.at(0, 3), m.at(1, 3), m.at(2, 3)};

    // X and Y turned by π about Z: cos and sin of π as a double (0x1032B2C0), to float
    const f32 c = f32(std::cos(3.1415927410125732)), s = f32(std::sin(3.1415927410125732));
    frameX_ = {Y.x * s + X.x * c, Y.y * s + X.y * c, Y.z * s + X.z * c};
    frameY_ = {Y.x * c - X.x * s, Y.y * c - X.y * s, Y.z * c - X.z * s};

    // The anchor: (T + Z·0.9) + Y'·0.03 = T + 0.9·Z − 0.03·Y
    anchor_ = {T.x + frameZ_.x * 0.9f + frameY_.x * 0.03f, T.y + frameZ_.y * 0.9f + frameY_.y * 0.03f,
               T.z + frameZ_.z * 0.9f + frameY_.z * 0.03f};
    zone0_ = g_AIFunctionTable->OBJ_MDFGetByID(object, 0x13, 0);
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, 0x13, 0xF);
}

void CrouchArea::promptShow(bool show) {
    // 0x101799D0: its text (0x10010D10, none: nothing) to the HUD with its icon
    if (!user()) return;
    const std::string text = m_Text.text();
    if (text.empty()) return;
    promptToHud(*this, show, text);
}

bool CrouchArea::canInteract(Player* player) {
    // 0x10179910
    if (!InteractiveTemplate::canInteract(player) || !player) return false;
    if (player->actor->inCrouchArea()) return false;  // vt+0x134
    if (m_InteractionOnlyInZDE && zoneF_) {
        const Gear::Vec3 p = player->actor->object->posGet();  // FUN_1019A150
        if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &p) == 0) return false;
    }

    return true;
}

void CrouchArea::use(Player* player) {
    // 0x10179B50
    InteractiveTemplate::use(player);
    player->actor->crouchAreaSet(this);  // 0x100DD6C0: PA +0xC90 = +0xC98 = the area
}

}  // namespace Rabbids
