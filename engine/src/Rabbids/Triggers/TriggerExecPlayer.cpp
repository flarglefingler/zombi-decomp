#include <cmath>
#include <cstdio>
#include <memory>

#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Behaviours/Player/PlayerInteraction.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Triggers/TriggerExec.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Triggers/ActivatorEvent.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"

// TriggerExecPlayer (source): the execs of sharedLib::TriggerExec that act on the players and the cinematic controls
// of the event tracks (no class of its own; each exec is a method of the AI function table's trigger class,
// docs/gameplay/flow/scripts.md 2).
//   - On the players (DLL 0x1001B6D0..0x1001BE80 -> 0x1001FE40..0x10023600): the torch's script modes, the health and
//     torch refill, a scripted action and a sound on a player, ForcePlayerMoves and the steering force, a camera
//     shake and the teleport of an object to a player's bone.
//   - On the event tracks (DLL 0x1001B2B0..0x1001BDC0 -> 0x1001EA30..0x10022E90): the activator event's input, player,
//     HUD and crosshair locks, the intro text, pause, credits, main menu and rebirth, the render parameter and the
//     cinematic cameras.
// Was: trigger_exec_player.cpp (the players' execs, the first namespace block below),
//      trigger_exec_events.cpp (the event tracks' execs, the second namespace block).
// Each part keeps its own comments, addresses and markers.

// sharedLib::TriggerExec's execs on the players: the torch's script modes, a scripted action and
// a sound on a player (docs/gameplay/flow/scripts.md 2).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

namespace {
// The player manager's slots (0x102DB610, 0x102DB320: a slot id is below 4)
constexpr u32 kPlayerSlotCount = 4;

// Offsets into the SCR stock (the script's own parameter block), per exec
constexpr size_t kStockFlashLightType = 0x00;    // switchPlayerFlashLightMode
constexpr size_t kStockActionPlayer = 0x00;      // startPlayerAction: the player id
constexpr size_t kStockActionId = 0x04;          // ... and the action
constexpr size_t kStockMover = 0x28;             // forcePlayerMovesSet: the object that goes to the player
constexpr size_t kStockTargeter = 0x2C;          // ... and the object the player looks at
constexpr size_t kStockOnlyInFront = 0x00;       // ... only-when-in-front flag (the word's low byte)
constexpr size_t kStockForceTo = 0x00;           // forcePlayerDyn
constexpr size_t kStockSoundPlayer = 0x00;       // startPlayersound: the player id
constexpr size_t kStockSoundId = 0x04;           // ... the item
constexpr size_t kStockSoundBank = 0x08;         // ... and its kit
constexpr size_t kStockShakePlayer = 0x00;       // shakeCamOfPlayer: the player id
constexpr size_t kStockShakeAnimation = 0x04;    // ... the camera animation
constexpr size_t kStockShakeDuration = 0x14;     // ... and its duration (a float)
constexpr size_t kStockTeleportBone = 0x04;      // teleportObjectToPlayerBone: the bone
constexpr size_t kStockTeleportObject = 0x28;    // ... the object
constexpr size_t kStockTeleportOffsetX = 0x50;   // ... the vector the body uses (m_PositionOffset), x
constexpr size_t kStockTeleportOffsetY = 0x54;   // ... y
constexpr size_t kStockTeleportOffsetZ = 0x58;   // ... z

constexpr u32 kBoolByteMask = 0xFF;  // a bool of the stock is the word's low byte

// forcePlayerMovesSet (0x1001FF30)
constexpr f32 kGoToObjectDistance = 0.0001f;  // 0x38D1B717: the distance at which the object has arrived
constexpr f32 kHeadLookBlend = 0.1f;          // the slerp factor of the look direction (0x103006B0)

// teleportObjectToPlayerBone: the matrix's rows in the DLL's memory (Mat4::m in fours)
constexpr int kMatrixAxisX = 0;
constexpr int kMatrixAxisY = 4;
constexpr int kMatrixAxisZ = 8;
constexpr int kMatrixTranslation = 12;
}  // namespace

i32 switchPlayerFlashLightMode(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BDF0 -> 0x10022F90 {m_FlashLightType}: the SCR stock's word 0, else the trigger's
    // struct (0xB8CC131E, 0x1001A7F0); 0 without parameters. The active players' actors
    // (0x102DB610, at most 4): none, 0; else the first one's torch mode (the jump table at
    // 0x1002307C, PlayableActor::switchFlashLightMode) and 1, a type past 23 included
    i32 flashLightType = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        flashLightType = i32(stockWord(stock, kStockFlashLightType));
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        flashLightType = values->i32Field("m_FlashLightType").value_or(0);
    }

    PlayerManager* playerManager = PlayerManager::instance();
    Player* first = nullptr;
    for (u32 slot = 0; playerManager && slot < kPlayerSlotCount && !first; ++slot) {
        if (Player* player = playerManager->player(slot); player && player->state == 0 && player->actor) {
            first = player;
        }
    }

    if (!first) return 0;
    first->actor->switchFlashLightMode(flashLightType);

    return 1;
}

i32 resetPlayerHealthAndFlashLight(ai::Model*, const reflx::MethodParams*) {
    // 0x1001BB50 -> 0x10021F30 (no parameters read): the first active player's actor (0x102DB610: state 0
    // with an actor) gets its health back to its maximum (vt+0xE0(0x10255240(0), 0, 0)), its battery
    // (+0xEC0) to 99 and its torch count to 99 (0x100E2650): PlayableActor::refill, the body of
    // 0x1001E290. 1; 0 without one.
    PlayerManager* playerManager = PlayerManager::instance();
    for (u32 slot = 0; playerManager && slot < kPlayerSlotCount; ++slot) {
        Player* player = playerManager->player(slot);
        if (player && player->state == 0 && player->actor) {
            player->actor->refill();
            return 1;
        }
    }

    return 0;
}

namespace {
// 0x102DB320: slot `id` (below 4) active with a game player: that player's actor (+0x44)
PlayableActor* playerActor(u32 id) {
    PlayerManager* playerManager = PlayerManager::instance();
    Player* player = playerManager && id < kPlayerSlotCount ? playerManager->player(id) : nullptr;
    return player ? player->actor : nullptr;
}
}  // namespace

i32 startPlayerAction(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BD30 -> 0x10022D20 {m_PlayerId, m_ActionId}: the SCR stock's words 0 and 4, else the
    // trigger's struct (0x1001A2E0); 0 without parameters. With that player's actor (0x102DB320),
    // 0x100242E0: behaviour 0x23 from its table (0x1025D300; without the table's slot a bare
    // object of the same class, vtable 0x1031A89C) with the action at +8, started directly
    // (0x10253F60). 1 whether or not the player exists.
    u32 id = 0;
    i32 action = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        id = stockWord(stock, kStockActionPlayer);
        action = i32(stockWord(stock, kStockActionId));
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        id = u32(values->i32Field("m_PlayerId").value_or(0));
        action = values->i32Field("m_ActionId").value_or(0);
    }

    if (PlayableActor* actor = playerActor(id)) {
        BehaviourHandle handle;
        actor->startDirect(handle, std::make_unique<BehaviourPlayerAction>(action));
    }

    return 1;
}

i32 forcePlayerMovesSet(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B700 -> 0x1001FF30, ForcePlayerMoves (0x48BA4E85).
    // Event tracks call this every frame; they merge into +0x1010 rather
    // than moving or teleporting the actor directly.
    OBJ* mover = nullptr;
    OBJ* targeter = nullptr;
    bool onlyInFront = false;

    if (const auto stock = methodStock(params); !stock.empty()) {
        mover = stockObject(stock, kStockMover);
        targeter = stockObject(stock, kStockTargeter);
        onlyInFront = (stockWord(stock, kStockOnlyInFront) & kBoolByteMask) != 0;
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        mover = paramObject(*values, "m_Object_Mover");
        targeter = paramObject(*values, "m_Object_Targeter");
        onlyInFront = values->boolField("m_Target_HeadLookAtOnlyWhenTargeterIsInFront").value_or(false);
    }

    PlayableActor* actor = playerActor(0);
    if (!actor || !actor->puppet()) return 0;

    EntityCommand command;
    if (mover) {
        command.goToObject(mover, kGoToObjectDistance);  // 0x38D1B717
        command.speed.factor2(1.0f);
    }

    if (targeter) {
        command.sight.object(targeter);
        const Gear::Vec3 direction = targeter->posGet() - actor->eye();
        const Gear::Vec3 sight = actor->object->sightGet();
        const bool nonzero =
            std::fabs(direction.x) > 1e-7f || std::fabs(direction.y) > 1e-7f || std::fabs(direction.z) > 1e-7f;

        if (!onlyInFront || (nonzero && Gear::dot(sight, direction) > 0.0f)) {
            command.look.direction(vecSlerp(actor->puppet()->look(), direction, kHeadLookBlend, true));  // 0x103006B0
        }
    }

    actor->forcedMoveSet(command);
    return 1;
}

i32 forcePlayerDyn(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B6D0 -> 0x1001FE40 {m_ForceTo}: the SCR stock's word 0, else the trigger's struct
    // (0x10019DF0); 0 without parameters. Player 0's actor (0x102DB320(0)) with a puppet (+0xBC)
    // whose vt+0x94(0) gives one: that puppet's steering (vt+0xD4, 0x1007EF50: its +0x304) gets
    // its control bit 0 (+0x1AC) cleared for a nonzero m_ForceTo, set for 0. Any control bit
    // switches the DYN's apply off and moves the object by the steering's velocity (0x1027FB50).
    // 1 when it was written, else 0.
    i32 forceTo = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        forceTo = i32(stockWord(stock, kStockForceTo));
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        forceTo = values->i32Field("m_ForceTo").value_or(0);
    }

    PlayableActor* actor = playerActor(0);
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;

    // (vt+0x94(0), 0x10072400: kind 0 is the puppet itself)
    if (!puppet || puppet->puppetOfKind(0) != puppet) return 0;
    if (forceTo != 0)
        puppet->steeringControlSet(0, 1);
    else
        puppet->steeringControlSet(1, 0);

    return 1;
}

i32 startPlayersound(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BD60 -> 0x10022D90 {m_PlayerId, m_SoundId, m_soundBank}: the SCR stock's three words,
    // else the trigger's struct (class 0x3E44E9FC, cached at the trigger's +0x70); 0 without
    // parameters. With that player's actor, its puppet (+0xBC) plays the item from that kit
    // (0x10274F20, Entity::playItem). 1 whether or not the player exists.
    u32 id = 0;
    i32 sound = 0;
    i32 bank = 0;

    if (const auto stock = methodStock(params); !stock.empty()) {
        id = stockWord(stock, kStockSoundPlayer);
        sound = i32(stockWord(stock, kStockSoundId));
        bank = i32(stockWord(stock, kStockSoundBank));
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        id = u32(values->i32Field("m_PlayerId").value_or(0));
        sound = values->i32Field("m_SoundId").value_or(0);
        bank = values->i32Field("m_soundBank").value_or(0);
    }

    if (PlayableActor* actor = playerActor(id)) actor->playItem(sound, bank);
    return 1;
}

i32 shakeCamOfPlayer(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BC70 -> 0x10022A00 {playerId, animation, duration}: the SCR stock's words 0 and 4
    // and its float at +0x14, else the trigger's struct (class 0x21CEB97F, cached at the
    // trigger's +0x70); 0 without parameters. With that player's actor (0x102DB320), its camera
    // action list takes the animation on channel 8 for the duration, duplicates allowed
    // (0x100E31B0(animation, 8, duration, 0)). 1 whether or not the player exists.
    u32 id = 0;
    i32 animation = 0;
    f32 duration = 0.0f;

    if (const auto stock = methodStock(params); !stock.empty()) {
        id = stockWord(stock, kStockShakePlayer);
        animation = i32(stockWord(stock, kStockShakeAnimation));
        duration = stockFloat(stock, kStockShakeDuration);
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        id = u32(values->i32Field("playerId").value_or(0));
        animation = values->i32Field("animation").value_or(0);
        duration = values->f32Field("duration").value_or(0.0f);
    }

    constexpr i32 kScriptChannel = 8;
    if (PlayableActor* actor = playerActor(id)) {
        actor->shakeAdd(animation, kScriptChannel, duration, false);

        FlowEvent event{FlowEvent::kNote};  // (tools)
        std::snprintf(event.text, sizeof(event.text), "shake cam of player %u: animation %d for %.3f s", id, animation,
                      f64(duration));
        flowLogAdd(event);
    }

    return 1;
}

i32 teleportObjectToPlayerBone(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BE80 -> 0x10023600, TeleportObjectToPlayerBoneParam (class 0x915DA8BB, registration
    // 0x10027590: m_Object +0, m_Bone +8, m_RotationOffset +0xC, m_PositionOffset +0x18). The SCR
    // stock holds the object at +0x28, the bone at +4, the vector the body uses at +0x50 and the
    // other one at +0x5C. 0 without parameters, the object, player 0 or its puppet.
    //
    // The body reads only m_PositionOffset (its local at -0x18; m_RotationOffset's, at -0x24, is
    // written and never read): scaled by -pi/180 it's the three angles, and the scaled values
    // are then the offset along the bone's axes (docs/known-bugs.md #217). Both vectors are
    // zero in the two shipped cues.
    OBJ* object = nullptr;
    u32 bone = 0;
    Gear::Vec3 offset;

    if (const auto stock = methodStock(params); !stock.empty()) {
        object = stockObject(stock, kStockTeleportObject);
        bone = stockWord(stock, kStockTeleportBone);
        offset = {stockFloat(stock, kStockTeleportOffsetX), stockFloat(stock, kStockTeleportOffsetY),
                  stockFloat(stock, kStockTeleportOffsetZ)};
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        object = paramObject(*values, "m_Object");
        bone = u32(values->i32Field("m_Bone").value_or(0));
        offset = values->vec3Field("m_PositionOffset").value_or(Gear::Vec3{});
    }

    if (!object) return 0;

    // Player 0 (0x102DBCF0(0), the manager's +0x10C8), its actor's puppet (+0xBC) of kind 0
    PlayableActor* actor = playerActor(0);
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    Puppet* body = puppet ? puppet->puppetOfKind(0) : nullptr;

    if (!body) return 0;

    // The bone's world matrix, the puppet's object's without that bone (0x10273E30)
    Gear::Mat4 boneMatrix;
    body->boneMatrixGet(bone, &boneMatrix);

    constexpr f32 kMinusDegrees = -0.017453292f;  // DAT_1031CAD4
    const f32 angle[3] = {offset.x * kMinusDegrees, offset.y * kMinusDegrees, offset.z * kMinusDegrees};

    // The matrix's rows in the DLL's memory are its axes and its translation: Mat4::m in fours
    Gear::Mat4 result = boneMatrix;  // 0x1000C8C0
    f32* axisX = &result.m[kMatrixAxisX];
    f32* axisY = &result.m[kMatrixAxisY];
    f32* axisZ = &result.m[kMatrixAxisZ];
    f32 turned[3];

    // About X: Z' = Z cos - Y sin (kept aside), Y = Z sin + Y cos
    f32 cosine = std::cos(angle[0]);
    f32 sine = std::sin(angle[0]);
    for (int i = 0; i < 3; i++) {
        turned[i] = axisZ[i] * cosine - axisY[i] * sine;
        axisY[i] = axisZ[i] * sine + axisY[i] * cosine;
    }

    // About Y: Z = Z' cos + X sin, X' = X cos - Z' sin (kept aside)
    cosine = std::cos(angle[1]);
    sine = std::sin(angle[1]);
    for (int i = 0; i < 3; i++) {
        const f32 rotatedX = axisX[i] * cosine - turned[i] * sine;
        axisZ[i] = turned[i] * cosine + axisX[i] * sine;
        turned[i] = rotatedX;
    }

    // About Z: Y = Y cos - X' sin, X = X' cos + Y sin
    cosine = std::cos(angle[2]);
    sine = std::sin(angle[2]);
    for (int i = 0; i < 3; i++) {
        const f32 previousY = axisY[i];
        axisY[i] = previousY * cosine - turned[i] * sine;
        axisX[i] = turned[i] * cosine + previousY * sine;
    }

    // The translation moved along the bone's own axes by the same scaled values
    for (int i = 0; i < 3; i++) {
        result.m[kMatrixTranslation + i] += boneMatrix.m[kMatrixAxisY + i] * angle[1] +
                                            boneMatrix.m[kMatrixAxisX + i] * angle[0] +
                                            boneMatrix.m[kMatrixAxisZ + i] * angle[2];
    }

    object->matrixSetM44(&result);  // the object's vt+0x40
    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// The event tracks' cinematic controls (the second part, trigger_exec_events.cpp): the activator event's locks and
// hides, the intro text, pause, credits, rebirth and the cinematic cameras.
namespace sharedLib::exec {

namespace {
// The FIRe player of the HUD movie (HUD_VIDEO) that the intro text event goes to (0x1001F700)
constexpr i32 kFirePlayerHudVideo = 9;

// The Wii U GamePad application that the unlock-the-door placeholder opens (0x1001EA30)
constexpr i32 kDrcApplicationUnlockDoor = 6;

// The modifier class that WOR_MDFGetByID looks the render parameter up in (0x10021E40)
constexpr i64 kRenderParamModifierClass = 0x28;

// displayRebirthMessage's offsets into the SCR stock (0x1001F7A0)
constexpr size_t kStockRebirthDisplay = 0x00;  // m_Display: the line key's word 0
constexpr size_t kStockRebirthTime = 0x14;  // m_Time (a float)

// Tools only (the flow log, deviations.md #7): the game flow's cinematic camera bit as a script
// left it
void cameraBitNote(const Rabbids::GameFlow& flow) {
    FlowEvent event{FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "cinematic camera bit %s (flags %X)",
                  (flow.flags() & Rabbids::GameFlow::kFlagCinematicCamera) ? "on" : "off", flow.flags());
    Rabbids::flowLogAdd(event);
}

// 0x1001ADD0 looks for the target object's class-0x45 modifier whose
// model derives from rabbids::ActivatorEvent. The reflected parameter
// structs all have m_ActivatorEvent at +0 and their bool at +8
// (registrations 0x10025130..0x100254A0).
Rabbids::ActivatorEvent* eventParam(const reflx::MethodParams* params) {
    const reflx::View* view = Rabbids::methodParams(params);
    OBJ* object = view ? Rabbids::paramObject(*view, "m_ActivatorEvent") : nullptr;
    return object ? Rabbids::instanceOf<Rabbids::ActivatorEvent>(object) : nullptr;
}
}  // namespace

i32 activatorEventLockInputs(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B3A0 -> 0x1001ED60, m_LockPlayerInputs -> event +0x28.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    if (auto* event = eventParam(params)) {
        event->lockInputsSet(view->boolField("m_LockPlayerInputs").value_or(false));
    }

    return 0;
}

i32 activatorEventLockPlayer(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B3D0 -> 0x1001EE00, m_LockPlayer -> event +0x29.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    if (auto* event = eventParam(params)) {
        event->lockPlayersSet(view->boolField("m_LockPlayer").value_or(false));
    }

    return 0;
}

i32 activatorEventHidePlayer(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B370 -> 0x1001ECB0: m_HidePlayer writes the event's +0x2A,
    // then 0x102DF440 lays out the views again.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    if (auto* event = eventParam(params)) {
        event->hidePlayersSet(view->boolField("m_HidePlayer").value_or(false));
        if (auto* views = Rabbids::ViewportManager::instance()) views->layout();
    }

    return 0;
}

i32 activatorEventDrcUnlockDoorPlaceholder(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B2B0 -> 0x1001EA30 {m_Source} (0x50DB69AA; the SCR stock's object at +0x28): a Wii U GamePad "unlock
    // the door" hook that was never finished. The DRC manager opens its application 6 (0x102AC4B0(6, 1): current
    // when entry 6's group, 0 since the table never fills 6, is nonzero, none is current or the current one's group
    // is nonzero), then hands the object to entry 6's application (0x102AABF0(6) -> 0x101CF4F0: the reference at
    // +0xB0). No application is listed for 6 (APPDefend's class is not the table's; the fills skip 6), so the entry
    // is null and the DLL writes through address 0xB0: an access violation. No shipped object names the method
    // (census.md 1), so retail never reaches it. [I] Here the call stops after the open: the manager's current
    // application is 6 (nothing opens afterwards, entry 6's group being 0), and the write isn't made
    // (known-bugs.md 237)
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view && Rabbids::methodStock(params).empty()) return 0;  // 0x1001EA30's `*param == 0`

    if (Rabbids::DRCManager* drc = Rabbids::DRCManager::instance()) drc->applicationOpen(kDrcApplicationUnlockDoor);

    return 0;
}

i32 activatorEventHideHUD(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B310 -> 0x1001EB60 -> 0x1014E200, m_HideHUD -> event +0x2D
    // and a refresh of the cinematic player mask.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    if (auto* event = eventParam(params)) {
        event->hideHUDSet(view->boolField("m_HideHUD").value_or(false));
    }

    return 0;
}

i32 activatorEventHideCrosshair(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B2E0 -> 0x1001EAC0, m_HideCrosshair -> event +0x2E.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    if (auto* event = eventParam(params)) {
        event->hideCrosshairSet(view->boolField("m_HideCrosshair").value_or(false));
    }

    return 0;
}

i32 displayIntroCinematicText(ai::Model*, const reflx::MethodParams*) {
    // 0x1001B580 -> 0x1001F700 tail-calls FIRe's vt+0x0C on player 9
    // (HUD_VIDEO), with this exact event and no arguments. The movie's own
    // ActionScript controls its text and timing.
    return Rabbids::g_FIRe_FIRe_Interface &&
           Rabbids::g_FIRe_FIRe_Interface->eventCall(kFirePlayerHudVideo, "displayIntroTextEvent", 0, nullptr);
}

i32 setGameInPause(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BC10 -> 0x10022880: PauseParam (registration 0x10026760)
    // contains m_on. Unpause is withheld while GameFlow+0x84 has bit 0x100
    // (loading), but pause is always applied immediately to world level 0.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    if (view->boolField("m_on").value_or(false)) {
        Rabbids::g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    } else if (const Rabbids::GameFlow* flow = Rabbids::GameFlow::instance();
               !flow || !(flow->flags() & Rabbids::GameFlow::kFlagLoading)) {
        Rabbids::g_AIFunctionTable->WOR_UnPauseApply(0, 0, 1, 0);
    }

    return 0;
}

i32 launchCredits(ai::Model*, const reflx::MethodParams*) {
    // 0x1001B8E0 -> 0x10020F00: no parameters, returns 1.
    if (auto* flow = Rabbids::GameFlow::instance()) flow->launchCredits();
    return 1;
}

i32 saveAndGoToMainMenu(ai::Model*, const reflx::MethodParams*) {
    // 0x1001BBB0 -> 0x10022080: no parameters, returns 1 (CineEVT_Outro_EvacFinal's and
    // CineEVT_BK_FinalEVAC_EndVideo's stop lists).
    if (auto* flow = Rabbids::GameFlow::instance()) flow->saveAndGoToMainMenu();
    return 1;
}

i32 startRebirthLoading(ai::Model*, const reflx::MethodParams*) {
    // 0x1001BD90 -> 0x10022E70 calls GameFlow::rebirthLoad at 0x101A0C70
    // with no stock and returns 1. FailedEvacHd_Death's cue reaches it.
    if (auto* flow = Rabbids::GameFlow::instance()) flow->rebirthLoad();
    return 1;
}

i32 renderParamActivate(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BAF0 -> 0x10021E40: the reflected {m_Active, m_RdpId}
    // becomes WOR_MDFGetByID(class 0x28, id) then MDF_ControlApplySet.
    // The DLL returns 0 even when the modifier is present.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    const i64 id = view->i32Field("m_RdpId").value_or(-1);
    if (MDF* modifier = Rabbids::g_AIFunctionTable->WOR_MDFGetByID(kRenderParamModifierClass, id)) {
        Rabbids::g_AIFunctionTable->MDF_ControlApplySet(modifier, view->boolField("m_Active").value_or(false) ? 1 : 0);
    }

    return 0;
}

i32 displayRebirthMessage(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B5E0 -> 0x1001F7A0 {m_Display +0, m_Time +4} (DisplayRebirthParams, registration
    // 0x10025BC0, decoded by 0x10019C00); from the SCR stock, m_Display the line key's word 0 not
    // 0 and m_Time its +0x14. With the game manager's HUD (its +0x508): the duration (+0x28) and
    // the state (+0x1C, 1 or 0) written; 1 in any case but no parameters.
    bool display = false;
    f32 time = 0.0f;
    if (const auto stock = Rabbids::methodStock(params); !stock.empty()) {
        display = Rabbids::stockWord(stock, kStockRebirthDisplay) != 0;
        time = Rabbids::stockFloat(stock, kStockRebirthTime);
    } else {
        const reflx::View* view = Rabbids::methodParams(params);
        if (!view) return 0;
        display = view->boolField("m_Display").value_or(false);
        time = view->f32Field("m_Time").value_or(0.0f);
    }

    if (Rabbids::Hud* hud = Rabbids::gameHud()) hud->rebirthMessageSet(display, time);
    return 1;
}

i32 startCinematicCamera(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BCD0 -> 0x10022B80: CinematicCamera (registration 0x10025820)
    // selects m_CameraObject's CAM_BaseCamera, gives it m_TargetViewport, sets
    // the game flow's +0x84 bit 0x200 ([Universe+0x10CC]+0x84, the word holding
    // the loading bit 0x100), then 0x102E07D0 takes that screen.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    OBJ* object = Rabbids::paramObject(*view, "m_CameraObject");
    auto* camera = object ? Rabbids::instanceOf<Rabbids::CAM_BaseCamera>(object) : nullptr;
    auto* views = Rabbids::ViewportManager::instance();

    if (!object || !views) return 0;
    if (auto* flow = Rabbids::GameFlow::instance()) {
        flow->flagsSet(Rabbids::GameFlow::kFlagCinematicCamera, true);
        cameraBitNote(*flow);
    }

    if (camera) {
        camera->displayTarget = view->i32Field("m_TargetViewport").value_or(0);
        views->cinematicCameraStart(camera, view->f32Field("m_BlendDuration").value_or(0));
    }

    return 1;
}

i32 stopCinematicCamera(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BDC0 -> 0x10022E90: only the active m_CameraObject is removed
    // (0x102DF780); the game flow's +0x84 bit 0x200 is cleared first, and
    // 0x102E0890 restores the player's camera with the requested blend.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;

    OBJ* object = Rabbids::paramObject(*view, "m_CameraObject");
    auto* camera = object ? Rabbids::instanceOf<Rabbids::CAM_BaseCamera>(object) : nullptr;
    auto* views = Rabbids::ViewportManager::instance();

    if (!object || !views) return 0;
    if (auto* flow = Rabbids::GameFlow::instance()) {
        flow->flagsSet(Rabbids::GameFlow::kFlagCinematicCamera, false);
        cameraBitNote(*flow);
    }

    return camera && views->cinematicCameraStop(camera, view->f32Field("m_BlendDuration").value_or(0)) ? 1 : 0;
}

}  // namespace sharedLib::exec
