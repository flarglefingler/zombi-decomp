#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"

#include "Rabbids/Library/Interfaces.h"

#include <algorithm>

#include "Rabbids/Gameplay/MountedWeapon/MountedWeapon.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudCrosshair.h"
#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/StringStruct.h"

namespace Rabbids {

void AppMountedWeapon::hudUpdate(f32 dt) {
    // 0x1020B970
    Hud* hud = gameHud();
    if (!player_ || !weapon_ || !hud) return;
    if (hud->crosshair()) {
        hud->crosshairIndexSet(1);
        Crosshair* crosshair = hud->crosshair();
        crosshair->visibleSet(!reloadCamera_);
        crosshair->alternateSet(weapon_->targetHit());
        crosshair->positionSet(0.5f, 0.5f);
        i32 frame = crosshairMin_;
        if (movementMaximum_ > 0) {
            const i32 target = i32(f32(crosshairMax_ - crosshairMin_) * (movement_ / movementMaximum_)) + crosshairMin_;
            crosshairFrame_ = i32((f32(target) - f32(crosshairFrame_)) * dt * 4.0f + f32(crosshairFrame_));
            frame = std::max(frame, crosshairFrame_);
        }

        crosshair->frameSet(frame);
    }

    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    const bool prompt = !reloading_ && weapon_->ammunition_ < 30 && inventory && inventory->has(110);
    if (reloadPrompt_ != prompt) {
        reloadPrompt_ = prompt;
        StringStruct text;
        text.owner = controller_ ? controller_->localizationMenuBank() : 0;
        text.txtRank = 7;
        text.txdRank = 0x11;
        text.subRank = 0;
        const i32 icon = Hud::icon(controller_ ? controller_->inputType() : 0, 20, 0);
        hud->activeTextSet(prompt, text.text(), icon);
    }

    const bool changed = lastCanFire_ != weapon_->canFire_;
    if (changed) lastCanFire_ = weapon_->canFire_;
    if (hudDirty_ || changed) {
        hudDirty_ = false;
        hud->mountedWeaponDisplay(weapon_->ammunition_, weapon_->magazineSize_, !weapon_->canFire_);
    }
}

}  // namespace Rabbids
