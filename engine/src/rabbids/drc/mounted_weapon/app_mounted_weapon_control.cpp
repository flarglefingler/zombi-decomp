#include "rabbids/drc/mounted_weapon/app_mounted_weapon.h"

#include "rabbids/interfaces.h"

#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/sound/sound_kit_player.h"
#include "rabbids/puppet/human_puppet.h"

namespace rabbids {

void AppMountedWeapon::puppetVisibility(bool visible) {
    // 0x1020B4B0 / 0x1020C860: torch effects plus viewport bit 0, not separate body/head objects.
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    if (!puppet || !puppet->puppetOfKind(2)) return;
    if (zd_OBJ* halo = actor->torchHalo()) halo->zd_ControlRenderSet(visible);
    if (zd_OBJ* flare = actor->torchFlare()) flare->zd_ControlRenderSet(visible);
    if (Puppet* current = puppet->puppetOfKind(0)) {
        const u32 mask = current->viewportMask();
        actor->viewportSet(visible ? mask | 1 : mask & ~1u, 0xF);
    }

    puppetHidden_ = !visible;
}

void AppMountedWeapon::inputUpdate() {
    // 0x1020C6B0: fire and reload are held actions, not rising-edge tests.
    if (controller_->held(6)) {
        if (!weapon_->canFire_ || weapon_->ammunition_ < 1) {
            weapon_->sounds_.play(weapon_->shots_, 4, weapon_->object, 0, false, -1, -1, -1, 0);
        } else {
            shakeFirst_ = shakeSecond_ = false;
            firing_ = true;
            reload_ = idle_ = false;
        }
    } else {
        soundListStop(weapon_->shots_);
    }

    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (controller_->held(20) && !reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ && inventory &&
        inventory->has(110)) {
        firing_ = idle_ = false;
        reload_ = true;
    }
}

void AppMountedWeapon::firingStop() {
    // 0x1020D190: caller chooses the next app state.
    weapon_->firing_ = false;
    cartridgeEmissionSet(false);
    dispersionTime_ = shotDelay_ = 0;
    soundListStop(weapon_->shots_);
    soundListStop(weapon_->firingSound_);
}

void AppMountedWeapon::reloadUpdate() {
    // 0x1020C860: the actor behaviour owns the animation and ammunition transfer.
    const Inventory* inventory = player_->actor ? player_->actor->inventory() : nullptr;
    if (!reloading_ && weapon_->ammunition_ < weapon_->magazineSize_ && inventory && inventory->has(110)) {
        if (puppetHidden_) puppetVisibility(true);

        // 0x1015B170
        weapon_->reloadRequested_ = weapon_->reloading_ = weapon_->reloadCamera_ = true;
    }

    reloading_ = weapon_->reloading_;
    if (!reloading_) {
        hudDirty_ = true;
        firing_ = reload_ = false;
        idle_ = true;
    }
}

}  // namespace rabbids
