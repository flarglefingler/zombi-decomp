// The former survivor's name tag: rabbids::BunnyActor +0xE7C..+0xE88 and +0xEB4 (docs/gameplay/zombie_actor_fields.md 7).
// The spawner (0x102373B0) stores the survivor's index, score and name; the actor's vt+0x50 tail
// (0x10094640) makes the HUD's tag once and positions it at the zombie's head every frame; the teardown
// (0x10097E10) removes it. Rabbids/UserInterface/Hud/hud_gamertag.cpp is the HUD's side (and why nothing is drawn in
// the shipped data).

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"

#include "Abi/ai_function_table.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
constexpr f32 kAboveEye = 0.2f;  // 0x10094640: the tag's point above the zombie's eye
constexpr i32 kLayout = 2;  // 0x10125570's layout: 1280 x 720
constexpr i32 kFrame = 2;  // 0x10096440(2, 1): the tag's movie clip plays from its frame 2
constexpr i64 kDrcView = 2;  // 0x1000E540: the view a HUD on the GamePad's screen draws in
}  // namespace

void BunnyActor::gamerTagUpdate(PlayableActor& player, f32 dt) {
    // 0x10094640 from `if (+0xE7A == 0) return`: the HUD's FIRe player must be drawn (vt+0x2C)
    if (!playerZombie_) return;
    Hud* hud = gameHud();
    if (!hud || !g_FIRe_FIRe_Interface || !g_FIRe_FIRe_Interface->playerDrawnGet(hud->firePlayer())) return;

    // Made once: the survivor's name (empty when none), score and whether a network identity is held
    // (0x10097A70: never offline, T93), the element's own movie element made (vt+0x14)
    if (!gamerTag_) {
        const bool identity = false;
        gamerTag_ = hud->gamerTagAdd(gamerTagId_, gamerTagName_, gamerTagScore_, identity,
                                     g_AIFunctionTable->OBJ_ObjRefGet(object));  // 0x1012D2F0
        gamerTag_->elementCreate();
    }

    // The zombie in front of the player (its vector from the player's object along the player's sight)
    const core::Vec3 zombie = object->posGet();
    const core::Vec3 at = player.object->posGet();
    const core::Vec3 sight = player.object->sightGet();
    const f32 ahead = sight.y * (zombie.y - at.y) + sight.x * (zombie.x - at.x) + sight.z * (zombie.z - at.z);
    Player* owner = player.player();
    bool shown = false;

    // ... that it sees (the line of sight with no angle, 0x10097AB0(π)), the player's view known
    if (0.0f < ahead && lineOfSight(player, 3.1415927f) && owner && owner->view) {
        // Its point at its eye (vt+0x5C), 0.2 above, in the HUD's view (0 or 2, 0x1000E540)
        core::Vec3 point = eye();
        point.z += kAboveEye;
        core::Vec3 screen{};
        g_AIFunctionTable->CAM_View3Dto2D(hud->hudOnDrc() ? kDrcView : 0, &point, &screen);
        if (0.0f < screen.x && screen.x < 1.0f && 0.0f < screen.y && screen.y < 1.0f) {
            gamerTag_->visibleSet(true);  // 0x10098A80
            gamerTag_->positionSetRatio(screen.x, screen.y, kLayout, false);
            if (!gamerTagShown_) {
                gamerTag_->framePlaySet(kFrame, true);  // 0x10096440
                gamerTagShown_ = true;
            }

            shown = true;
        }
    }

    if (!shown) {
        gamerTagShown_ = false;
        gamerTag_->visibleSet(false);
    }

    gamerTag_->update(dt);  // vt+0x10
}

void BunnyActor::gamerTagRemove() {
    // 0x10097E10: a former survivor's zombie with the first local player (0x102DB610) and the HUD
    if (!playerZombie_) return;
    PlayerManager* players = PlayerManager::instance();
    bool local = false;
    for (u32 i = 0; players && i < 4 && !local; i++) {
        const Player* p = players->player(i);
        local = p && p->state == 0 && p->actor;
    }

    Hud* hud = gameHud();
    if (!local || !hud) return;
    hud->gamerTagRemove(gamerTagId_, false);  // 0x1012FBC0
    gamerTag_ = nullptr;
}

}  // namespace rabbids
