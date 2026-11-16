#include "Rabbids/Gameplay/Interactive/interactive_callback.h"

#include <cmath>

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/tuning.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {


InteractiveCallback::InteractiveCallback(const reflx::View& values) : InteractiveCallback(values, kClassName) {}

InteractiveCallback::InteractiveCallback(const reflx::View& values, const char* className)
    : InteractiveTemplate(values, className), m_Text(values, "m_Text") {
    Tuning t(values, className);
    m_Button = t.i("m_Button");
    m_AdditionalButton = t.i("m_AdditionalButton");
    m_Press = t.i("m_Press");
    m_InteractionDuration = t.f("m_InteractionDuration");
    m_Reach_Position = t.b("m_Reach_Position");
    m_Reach_Orientation = values.boolField("m_Reach_Orientation").value_or(false);
    m_Reach_Waypoint = values.keyField("m_Reach_Waypoint").value_or(0);
    m_Reach_Teleport = values.boolField("m_Reach_Teleport").value_or(false);
    m_RenderParamId = values.i32Field("m_RenderParamId").value_or(-1);
    m_SpeedAtInteractionPosition = t.f("m_SpeedAtInteractionPosition");
    m_AllowedAngle = t.f("m_AllowedAngle");
    m_Range = t.f("m_Range");
    m_Angle = t.f("m_Angle");
    m_Direction = t.f("m_Direction");
    m_Position = t.v("m_Position");
    m_PositionGlobal = t.v("m_PositionGlobal");
    for (size_t i = 0; i < 2; i++)
        m_ZoneInteraction[i] = values.vec3Element("m_ZoneInteraction", i).value_or(core::Vec3{});
    m_CheckCollisionToInteract = t.b("m_CheckCollisionToInteract");
    m_InteractivePositionUpdate = t.b("m_InteractivePositionUpdate");
    m_ForceInteraction = t.b("m_ForceInteraction");
    m_AnimToPlay = t.i("m_AnimToPlay");
}

void InteractiveCallback::objectSet(OBJ* o, MDF* m) {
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

void InteractiveCallback::reset() {
    // 0x1015E440
    InteractiveTemplate::reset();
    displayed_ = displayed2_ = false;  // (u16 +0x158)
    animSaved_ = -1;                    // vt+0xFC
    if (object) basePosition_ = object->posGet();
    timer_ = -1.0f;      // +0x254
    timedUser_ = nullptr;  // +0x250
    pointHeight_ = m_PositionGlobal.z + m_Position.z;
}

void InteractiveCallback::beforeDestroy() {
    // 0x1015DA80: clear the prompt while the manager is still alive, then unregister.
    if (const AIManager* ai = AIManager::instance(); ai && ai->interactiveObjects()) promptOff();
    InteractiveTemplate::beforeDestroy();
}

void InteractiveCallback::callbackUpdate(f32 dt) {
    // 0x1015D790
    InteractiveTemplate::update(dt);  // 0x10161300
    core::Vec3 local;
    if (object) {
        if (m_InteractivePositionUpdate) {
            g_AIFunctionTable->OBJ_VecLocalToGlobal(object, &m_Position, &local);
        } else {
            // m_Position through the object's initial frame (+0x1DC)
            const core::Vec3 p = m_Position;
            const core::Vec3* r = initRows_;
            local = {r[1].x * p.y + p.x * r[0].x + r[2].x * p.z, r[0].y * p.x + r[1].y * p.y + r[2].y * p.z,
                     r[0].z * p.x + r[1].z * p.y + r[2].z * p.z};
        }
    }

    const core::Vec3 g{m_PositionGlobal.x + local.x, m_PositionGlobal.y + local.y, m_PositionGlobal.z + local.z};
    position_ = {basePosition_.x + g.x, basePosition_.y + g.y, basePosition_.z + g.z};

    // The base direction turned by m_Direction about Z (FUN_10301500, DAT_1035C0E8)
    direction_ = rotateCW(baseDirection_, m_Direction * 0.017453292f, core::Vec3{0, 0, 1});

    // A timed text's end: for the user it was shown to, the HUD's message hidden when its slots
    // are empty (0x1012F9B0, then 0x1012E530(0, "", 10)), the text it replaced back, the prompt
    // shown again with it when it was showing. [I] Player 0's actor's vt+0x12C and 0x100E6330
    // after it aren't mirrored (docs/deviations.md T24).
    if (-1.0f < timer_) {
        timer_ = timer_ - dt;
        if (timer_ <= 0.0f) {
            const bool showing = displayed_ || displayed2_;
            timer_ = -1.0f;
            if (timedUser_) {
                if (Hud* hud = gameHud(); hud && hud->activeTextEmpty()) hud->activeTextSet(false, "", 10);
                timedUser_ = nullptr;
            }

            m_Text = savedText_;  // 0x10098A10(+0x258)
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
    savedText_ = m_Text;  // 0x100501D0 into +0x258
    m_Text = s;           // 0x10098A10
    promptRefresh();     // (the same steps, inlined)
    timer_ = seconds;
    timedUser_ = user();
}

OBJ* InteractiveCallback::reachWaypoint() const {
    // 0x100F66B0: m_Reach_Waypoint's object when its reference is loaded
    return m_Reach_Waypoint ? g_ai_EngineInterface->levelObjectGet(m_Reach_Waypoint) : nullptr;
}

void InteractiveCallback::promptOff() {
    // 0x1015E130 (the icon of the user's device, 0x1012F200, as promptShow's; the players list's
    // +0x10E4 and the AI manager's +0x44 asked first)
    Player* u = user() ? user() : timedUser_;
    Hud* hud = gameHud();
    if (!u || !hud) return;
    const i32 type = u->controller ? u->controller->inputType() : 0;
    const i32 icon = Hud::icon(type, primaryAction(), pressMode());
    const bool hide = (timedUser_ && hud->activeTextEmpty()) || displayed_ || displayed2_;

    if (hide) hud->activeTextSet(false, "", icon);
    userSet(nullptr);  // +0xA8
    timedUser_ = nullptr;
    displayed_ = displayed2_ = false;
}

bool InteractiveCallback::aimBox(core::Vec3* lo, core::Vec3* hi) const {
    // 0x1015E0B0: none when both corners are zero (the bits of the six floats but the signs)
    auto zero = [](core::Vec3 v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; };
    if (zero(m_ZoneInteraction[0]) && zero(m_ZoneInteraction[1])) return false;
    *lo = m_ZoneInteraction[0];
    *hi = m_ZoneInteraction[1];

    return true;
}

void InteractiveCallback::startUse(Player* player) {
    // 0x1015E300: the begin delegate (+0x188) may refuse
    if (beginCheck_ && !beginCheck_(player)) return;
    InteractiveTemplate::startUse(player);  // 0x10161CE0
    if (animSaved_ == -1) animSaved_ = m_AnimToPlay;  // vt+0xFC
    m_AnimToPlay = animSaved_;                        // vt+0xF8
}

void InteractiveCallback::use(Player* player) {
    // 0x1015E380
    InteractiveTemplate::use(player);
    if (activation_) activation_();
}

bool InteractiveCallback::canInteract(Player* player) {
    // 0x1015DB00: the base's first, then the delegate's, the two anded
    const bool b = InteractiveTemplate::canInteract(player);  // 0x10161400
    if (!test_) return b;
    const bool d = test_(player);

    return b && d;
}

void InteractiveCallback::endUse(bool aborted) {
    // 0x1015E3E0: the delegate first, then what the base's 0x10106090 clears
    if (end_) end_(aborted);
    InteractiveTemplate::endUse(aborted);
}

bool InteractiveCallback::offered() const {
    // 0x1015DAA0. [I] Without the game manager's HUD the DLL calls 0x1012F9B0 on none; taken as no
    if (user()) {
        const Hud* hud = gameHud();
        if (hud && hud->activeTextEmpty()) return true;
    }

    return displayed_ || displayed2_;
}

void InteractiveCallback::promptShow(bool show) {
    // 0x1015DB70 (its filter delegate, +0x1C0: none). Not when forced (m_ForceInteraction), nor
    // without the HUD; the icon of its action (vt+0x98 with its press mode, vt+0x94) for the
    // user's device type (0x1012F200). Hidden: from the HUD when it was shown (+0x158). Shown once
    // when it has a text and its object renders (OBJ_IsRender) or has custom bit 2: with icon 10,
    // no button, when its text entry is a message (0x10010C50: the entry's mu16_User0 is 1, as
    // "Locked Door"'s), which the HUD shows at once as displayActiveText2Event and empties the
    // cross for (0x1012E530's other icons; docs/formats/fire.md 7.4), else with its icon
    Hud* hud = gameHud();
    if (!user() || m_ForceInteraction || !hud) return;
    const i32 type = user()->controller ? user()->controller->inputType() : 0;
    const i32 icon = Hud::icon(type, primaryAction(), pressMode());
    if (icon == -1) return;

    // ZD_LOOT_TRACE: the prompts of the loot containers and bodies
    const bool lootPrompt = loot_trace::on() && object && instanceOf<AI_InteractiveObjectCallback>(object);
    if (!show) {
        if (displayed_) {
            if (lootPrompt)
                loot_trace::line("loot prompt HIDDEN on %08X (serial %u)", object->saveKeyGet(),
                                 object->debugSerialGet());
            displayed_ = false;
            hud->activeTextSet(false, "", icon);
        }

        return;
    }

    const std::string text = m_Text.text();
    if (displayed_ || text.empty()) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (object && ai.OBJ_IsRender(object) == 0 && (ai.OBJ_CustomBitsGet(object) & 2) == 0) {
        if (lootPrompt)
            loot_trace::line("loot prompt NOT shown on %08X (serial %u): its object doesn't render",
                             object->saveKeyGet(), object->debugSerialGet());
        return;
    }

    if (lootPrompt)
        loot_trace::line("loot prompt SHOWN on %08X (serial %u): \"%s\"", object->saveKeyGet(),
                         object->debugSerialGet(), text.c_str());
    displayed_ = true;
    if (m_Text.user0() == 1) {
        hud->activeTextSet(true, text, 10);
        return;
    }

    hud->activeTextSet(true, text, icon);
}

}  // namespace rabbids
