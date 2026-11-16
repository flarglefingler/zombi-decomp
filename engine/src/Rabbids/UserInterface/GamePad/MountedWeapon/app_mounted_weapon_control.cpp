#include "Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.h"

#include "Rabbids/Library/interfaces.h"

#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"
#include "Rabbids/Puppet/human_puppet.h"

namespace rabbids {

void AppMountedWeapon::puppetVisibility(bool visible) {
    // 0x1020B4B0 / 0x1020C860: torch effects plus viewport bit 0, not separate body/head objects.
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    if (!puppet || !puppet->puppetOfKind(2)) return;
    if (OBJ* halo = actor->torchHalo()) halo->controlRenderSet(visible);
    if (OBJ* flare = actor->torchFlare()) flare->controlRenderSet(visible);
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
