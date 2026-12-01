// InteractiveCallback.cpp (was interactive_callback.cpp): the code of rabbids::InteractiveCallback (hash 0x4E7CAE20,
// registration 0x1015E4D0, constructor 0x1015D4B0), the interactive template whose point, direction, ranges, angles,
// zone, button and text are data and whose owner hooks delegates on its use: the point and direction each frame
// (0x1015D790), the prompt (0x1015DB70), its refresh (0x1015E020) and a text shown for a while (0x1015DF70). The class
// is in InteractiveCallback.h, its base in InteractiveTemplate.h.
//
// Was: interactive_callback.h / interactive_callback.cpp (moved only).
// Spec: docs/gpe/doors.md 7, docs/gameplay/melee.md 6, docs/gameplay/loot.md, docs/player.md (Vault and ladders;
// Doors).
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cmath>

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"

namespace Rabbids {

namespace {

// Degrees to radians, as FUN_10301500's caller multiplies m_Direction by (0x1015D790)
constexpr f32 kDegreesToRadians = 0.017453292f;

// The HUD icon of a message: 10, no button (0x1015DB70, 0x1015D790; 0x1012E530's other icons)
constexpr i32 kMessageIcon = 10;

// [I] untraced: the object's custom bit 2 (OBJ_CustomBitsGet & 2) that lets the prompt show for an object that does
// not render (0x1015DB70); only its position in the mask is known
constexpr i32 kCustomBitPromptWithoutRender = 2;

}  // namespace

InteractiveCallback::InteractiveCallback(const reflx::View& values) : InteractiveCallback(values, kClassName) {}

InteractiveCallback::InteractiveCallback(const reflx::View& values, const char* className)
    : InteractiveTemplate(values, className), m_Text(values, "m_Text") {
    Tuning tuning(values, className);
    m_Button = tuning.readInt("m_Button");
    m_AdditionalButton = tuning.readInt("m_AdditionalButton");
    m_Press = tuning.readInt("m_Press");
    m_InteractionDuration = tuning.readFloat("m_InteractionDuration");
    m_Reach_Position = tuning.readBool("m_Reach_Position");
    m_Reach_Orientation = values.boolField("m_Reach_Orientation").value_or(false);
    m_Reach_Waypoint = values.keyField("m_Reach_Waypoint").value_or(0);
    m_Reach_Teleport = values.boolField("m_Reach_Teleport").value_or(false);
    m_RenderParamId = values.i32Field("m_RenderParamId").value_or(-1);
    m_SpeedAtInteractionPosition = tuning.readFloat("m_SpeedAtInteractionPosition");

    m_AllowedAngle = tuning.readFloat("m_AllowedAngle");
    m_Range = tuning.readFloat("m_Range");
    m_Angle = tuning.readFloat("m_Angle");
    m_Direction = tuning.readFloat("m_Direction");
    m_Position = tuning.readVec3("m_Position");
    m_PositionGlobal = tuning.readVec3("m_PositionGlobal");
    for (size_t i = 0; i < 2; i++)
        m_ZoneInteraction[i] = values.vec3Element("m_ZoneInteraction", i).value_or(Gear::Vec3{});
    m_CheckCollisionToInteract = tuning.readBool("m_CheckCollisionToInteract");
    m_InteractivePositionUpdate = tuning.readBool("m_InteractivePositionUpdate");
    m_ForceInteraction = tuning.readBool("m_ForceInteraction");
    m_AnimToPlay = tuning.readInt("m_AnimToPlay");
}

void InteractiveCallback::objectSet(OBJ* ownerObject, MDF* ownerModifier) {
    // 0x1015E270 (the AI modifier, +0x20, is the owner's: the door sets it before)
    object = ownerObject;
    modifier = ownerModifier;
    if (!ownerObject) return;

    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    Gear::Vec3 position;
    Gear::Vec3 sight;
    Gear::Vec3 banking;

    functions.OBJ_PosInitGet(ownerObject, &position);
    functions.OBJ_SightInitGet(ownerObject, &sight);
    functions.OBJ_BankingInitGet(ownerObject, &banking);
    frameRows(sight, banking, initRows_);  // +0x1DC
    initPosition_ = position;              // +0x20C
}

void InteractiveCallback::reset() {
    // 0x1015E440
    InteractiveTemplate::reset();
    displayed_ = false;  // (u16 +0x158, with the next)
    secondaryDisplayed_ = false;
    animSaved_ = -1;  // vt+0xFC
    if (object) basePosition_ = object->posGet();

    timer_ = -1.0f;        // +0x254
    timedUser_ = nullptr;  // +0x250
    pointHeight_ = m_PositionGlobal.z + m_Position.z;
}

void InteractiveCallback::beforeDestroy() {
    // 0x1015DA80: clear the prompt while the manager is still alive, then unregister.
    if (const AIManager* aiManager = AIManager::instance(); aiManager && aiManager->interactiveObjects()) promptOff();
    InteractiveTemplate::beforeDestroy();
}

void InteractiveCallback::callbackUpdate(f32 dt) {
    // 0x1015D790
    InteractiveTemplate::update(dt);  // 0x10161300

    Gear::Vec3 localPoint;
    if (object) {
        if (m_InteractivePositionUpdate) {
            g_AIFunctionTable->OBJ_VecLocalToGlobal(object, &m_Position, &localPoint);
        } else {
            // m_Position through the object's initial frame (+0x1DC)
            const Gear::Vec3 position = m_Position;
            const Gear::Vec3* rows = initRows_;
            localPoint = {rows[1].x * position.y + position.x * rows[0].x + rows[2].x * position.z,
                          rows[0].y * position.x + rows[1].y * position.y + rows[2].y * position.z,
                          rows[0].z * position.x + rows[1].z * position.y + rows[2].z * position.z};
        }
    }

    const Gear::Vec3 globalPoint{m_PositionGlobal.x + localPoint.x, m_PositionGlobal.y + localPoint.y,
                                 m_PositionGlobal.z + localPoint.z};
    position_ = {basePosition_.x + globalPoint.x, basePosition_.y + globalPoint.y, basePosition_.z + globalPoint.z};

    // The base direction turned by m_Direction about Z (FUN_10301500, DAT_1035C0E8)
    direction_ = rotateCW(baseDirection_, m_Direction * kDegreesToRadians, Gear::Vec3{0, 0, 1});

    // A timed text's end: for the user it was shown to, the HUD's message hidden when its slots
    // are empty (0x1012F9B0, then 0x1012E530(0, "", 10)), the text it replaced back, the prompt
    // shown again with it when it was showing. [I] Player 0's actor's vt+0x12C and 0x100E6330
    // after it aren't mirrored (docs/deviations.md T24).
    if (-1.0f < timer_) {
        timer_ = timer_ - dt;
        if (timer_ <= 0.0f) {
            const bool showing = displayed_ || secondaryDisplayed_;
            timer_ = -1.0f;
            if (timedUser_) {
                if (Hud* hud = gameHud(); hud && hud->activeTextEmpty()) hud->activeTextSet(false, "", kMessageIcon);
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
        if (secondaryDisplayed_) {
            secondaryDisplayed_ = false;  // (vt+0x5C(1): no secondary display here)
            return;
        }
    } else {
        displayed_ = false;
    }

    promptShow(true);
}

void InteractiveCallback::timedTextShow(const StringStruct& message, f32 seconds) {
    // 0x1015DF70
    if (timer_ != -1.0f) return;

    const AIManager* aiManager = AIManager::instance();
    if (const InteractiveObjectsManager* manager = aiManager ? aiManager->interactiveObjects() : nullptr;
        manager && manager->anyBusy())
        return;

    savedText_ = m_Text;  // 0x100501D0 into +0x258
    m_Text = message;     // 0x10098A10
    promptRefresh();      // (the same steps, inlined)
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
    Player* promptUser = user() ? user() : timedUser_;
    Hud* hud = gameHud();
    if (!promptUser || !hud) return;

    const i32 type = promptUser->controller ? promptUser->controller->inputType() : 0;
    const i32 icon = Hud::icon(type, primaryAction(), pressMode());
    const bool hide = (timedUser_ && hud->activeTextEmpty()) || displayed_ || secondaryDisplayed_;

    if (hide) hud->activeTextSet(false, "", icon);
    userSet(nullptr);  // +0xA8
    timedUser_ = nullptr;
    displayed_ = false;
    secondaryDisplayed_ = false;
}

bool InteractiveCallback::aimBox(Gear::Vec3* lo, Gear::Vec3* hi) const {
    // 0x1015E0B0: none when both corners are zero (the bits of the six floats but the signs)
    auto zero = [](Gear::Vec3 corner) { return corner.x == 0.0f && corner.y == 0.0f && corner.z == 0.0f; };
    if (zero(m_ZoneInteraction[0]) && zero(m_ZoneInteraction[1])) return false;
    *lo = m_ZoneInteraction[0];
    *hi = m_ZoneInteraction[1];

    return true;
}

void InteractiveCallback::startUse(Player* player) {
    // 0x1015E300: the begin delegate (+0x188) may refuse
    if (beginCheck_ && !beginCheck_(player)) return;

    InteractiveTemplate::startUse(player);            // 0x10161CE0
    if (animSaved_ == -1) animSaved_ = m_AnimToPlay;  // vt+0xFC
    m_AnimToPlay = animSaved_;                        // vt+0xF8
}

void InteractiveCallback::use(Player* player) {
    // 0x1015E380
    // Ours: on a guest the use of an owner the host runs is the host's to do (Rabbids/Coop/CoopLink.h)
    if (CoopLink::interactiveForward(*this, player)) return;

    InteractiveTemplate::use(player);
    if (activation_) activation_();
}

bool InteractiveCallback::canInteract(Player* player) {
    // 0x1015DB00: the base's first, then the delegate's, the two anded
    const bool baseAnswer = InteractiveTemplate::canInteract(player);  // 0x10161400
    if (!test_) return baseAnswer;

    const bool delegateAnswer = test_(player);

    return baseAnswer && delegateAnswer;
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

    return displayed_ || secondaryDisplayed_;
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

    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (object && functions.OBJ_IsRender(object) == 0 &&
        (functions.OBJ_CustomBitsGet(object) & kCustomBitPromptWithoutRender) == 0) {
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
        hud->activeTextSet(true, text, kMessageIcon);
        return;
    }

    hud->activeTextSet(true, text, icon);
}

}  // namespace Rabbids
