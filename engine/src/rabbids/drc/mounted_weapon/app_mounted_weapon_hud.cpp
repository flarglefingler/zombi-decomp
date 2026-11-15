#include "rabbids/drc/mounted_weapon/app_mounted_weapon.h"

#include "rabbids/interfaces.h"

#include <algorithm>

#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"
#include "rabbids/hud/hud.h"
#include "rabbids/hud/hud_crosshair.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {

void AppMountedWeapon::hudUpdate(f32 dt) {
    // 0x1020B970
    zd_Hud* hud = zd_GameHud();
    if (!player_ || !weapon_ || !hud) return;
    if (hud->crosshair()) {
        hud->crosshairIndexSet(1);
        zd_Crosshair* crosshair = hud->crosshair();
        crosshair->visibleSet(!reloadCamera_);
        crosshair->alternateSet(weapon_->targetHit());
        crosshair->positionSet(0.5f, 0.5f);
        i32 frame = crosshairMin_;
        if (movementMaximum_ > 0) {
            const i32 target = i32(f32(crosshairMax_ - crosshairMin_) * (movement_ / movementMaximum_)) +
                crosshairMin_;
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
        const i32 icon = zd_Hud::icon(controller_ ? controller_->inputType() : 0, 20, 0);
        hud->activeTextSet(prompt, text.text(), icon);
    }
    const bool changed = lastCanFire_ != weapon_->canFire_;
    if (changed) lastCanFire_ = weapon_->canFire_;
    if (hudDirty_ || changed) {
        hudDirty_ = false;
        hud->mountedWeaponDisplay(weapon_->ammunition_, weapon_->magazineSize_, !weapon_->canFire_);
    }
}

}  // namespace rabbids
