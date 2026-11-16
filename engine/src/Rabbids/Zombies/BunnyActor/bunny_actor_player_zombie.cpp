#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/shape_manager.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

namespace {
constexpr i32 kBugOutBag = 0x214;             // the little backpack
constexpr i32 kPistolDiscoveryRank = 0x8F;    // PlayerItemDiscovery.txd: the pistol's first-time line
constexpr i32 kCountMaxFromTemplate = -1;     // Inventory::add takes the item template's maximum
}  // namespace

void BunnyActor::playerCorpseSearched() {
    // 0x10099060: the ordinary death hook skips a scripted dead stance (+0xE8A).
    // Opening/closing its loot instead retires that former survivor's saved record.
    if (playerZombie_ && deadStance_) playerZombieKilled();
}

void BunnyActor::damageDone(Actor*, f32, bool) {
    // 0x10097F00: the three arguments are ignored; the same two actor flags gate retirement.
    if (playerZombie_ && deadStance_) playerZombieKilled();
}

void BunnyActor::pafBatchEnd(f32) {
    // 0x100974E0: retire an already-dead survivor after receiving a PAF as well as after a search.
    if (playerZombie_ && deadStance_) playerZombieKilled();
}

void BunnyActor::playerZombieKilled() {
    // 0x10098600. Offline actors have no network identity (+0xC98..+0xCA0 are -1, T93).
    if (playerZombieKilled_) return;
    playerZombieKilled_ = true;
    const GameFlow* flow = GameFlow::instance();
    if (!playerZombie_ || (flow && flow->lifeEnded())) return;
    if (Universe* universe = Universe::instance()) universe->saves().lastZombieClear();
    if (DRCManager* drc = DRCManager::instance())
        if (APPMacroMap* map = drc->macroMap()) map->zombiePlaceSet(true);
}

void BunnyActor::playerZombieRecordSet(bool fake, const std::vector<PlayerZombieLootItem>& items, i32 id, i32 score,
                                       const std::string& name) {
    // 0x102373B0: the fake John Doe takes 0x10098870's 100-health stuck-zombie path; the body's
    // loot (0x10093150) becomes type 9 with the saved item/count pairs (0x10178170(items, player 0,
    // the fake, the identity's flag): the flag set when the bunny's +0xC98 & +0xC9C and +0xCA0
    // aren't −1, which turns a weapon into its ammunition; [I] those fields aren't mirrored, −1, so
    // the weapons stay (T93)
    playerZombie_ = true;  // +0xE7A, on both paths
    gamerTagId_ = id;      // +0xE7C
    gamerTagScore_ = score;  // +0xE80
    gamerTagName_ = name;    // +0xE84
    fakePlayerZombie_ = fake;
    if (fake) {
        stuckSet(true, 1);

        // 0x10098870: the maximum health 100, the health that × the difficulty's coefficient
        maxHealth_ = 100.0f;
        healthSet(healthCoefficient() * maxHealth_, false, true);
    }

    if (AI_InteractiveObjectCallback* c = instanceOf<AI_InteractiveObjectCallback>(object)) {
        std::vector<AI_InteractiveObjectCallback::Saved> saved;
        for (const PlayerZombieLootItem& item : items) saved.push_back({item.type, item.count});
        c->lootTypeSet(9);
        c->load(saved, 0, fake, false);
    }
}

i32 BunnyActor::playerZombieLootTake() {
    // 0x10097C80: John Doe's bug-out bag (0x214) and every entry of his loot given to the first game
    // player's actor (0x102DB610(…, 4): a player of state 0 with an actor), whose inventory adds each
    // (0x100DC1E0 -> Inventory 0x1024A1C0(type, count, countMax, 1): the item seen with its notice, so
    // the Prepper's first-time line for it) and taken out of the loot (0x10178060(0)). The puppet's
    // class-0x45 Shape_Manager (0x100717C0) hides body part 8 via 0x1027B7F0(8, 0). After the bag, the
    // dialogue manager is told to skip the next play of rank 0x8F once (+0xEC, 0x10097CD7: the pistol's
    // line of PlayerItemDiscovery.txd, which the entries' pistol would start). The tools' handover of
    // a real former survivor's loot (--loot-zombie) takes the same path
    if (Puppet* body = puppet_ ? puppet_->puppetOfKind(0) : nullptr)
        if (body->object)
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->partsShow(8, false);
    PlayerManager* players = PlayerManager::instance();
    const PlayableActor* first = nullptr;
    for (u32 i = 0; players && i < 4 && !first; i++) {
        const Player* player = players->player(i);
        if (player && player->state == 0 && player->actor) first = player->actor;
    }

    Inventory* inventory = first ? first->inventory() : nullptr;
    if (!inventory) return 0;
    i32 taken = inventory->add(kBugOutBag, 1, 1, true);
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->skipRankSet(kPistolDiscoveryRank);
    if (AI_InteractiveObjectCallback* c = loot_ ? loot_ : instanceOf<AI_InteractiveObjectCallback>(object))
        for (i32 n = c->entryCount(); n != 0; n--) {
            const AI_InteractiveObjectCallback::Item item = c->item(0);
            if (item.type >= 0 && item.count != 0)
                taken += inventory->add(item.type, item.count, kCountMaxFromTemplate, true);
            c->remove(0);
        }

    return taken;
}

}  // namespace rabbids
