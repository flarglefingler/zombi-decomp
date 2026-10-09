#include "rabbids/bunny/bunny_actor.h"

#include "rabbids/class_registration.h"
#include "rabbids/drc/app_inventory.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/managers/drc_manager.h"

namespace rabbids {

void BunnyActor::playerZombieRecordSet(bool fake, const std::vector<PlayerZombieLootItem>& items) {
    // 0x102373B0: the fake John Doe takes 0x10098870's 100-health stuck-zombie path; the body's
    // loot (0x10093150) becomes type 9 with the saved item/count pairs (0x10178170(items, player 0,
    // the fake, the identity's flag): the flag set when the bunny's +0xC98 & +0xC9C and +0xCA0
    // aren't −1, which turns a weapon into its ammunition; [I] those fields aren't mirrored, −1, so
    // the weapons stay (T93)
    fakePlayerZombie_ = fake;
    if (fake) {
        stuckSet(true, 1);
        healthSet(100.0f, false, true);  // 0x10098870, normal mode
    }
    if (AI_InteractiveObjectCallback* c = instanceOf<AI_InteractiveObjectCallback>(object)) {
        std::vector<AI_InteractiveObjectCallback::Saved> saved;
        for (const PlayerZombieLootItem& item : items) saved.push_back({item.type, item.count});
        c->lootTypeSet(9);
        c->load(saved, 0, fake, false);
    }
}

i32 BunnyActor::playerZombieLootTake() {
    // 0x10097C80: John Doe's bug-out bag (0x214) and every entry of his loot given to the game
    // player (0x100DC1E0) and taken out of it (0x10178060(0)). (His puppet's body part 8 off,
    // 0x1027B7F0(8, 0), and DAT_1038EAFC's +0xEC = 0x8F aren't mirrored.) The tools' handover of a
    // real former survivor's loot (--loot-zombie) takes the same path
    DRCManager* drc = DRCManager::instance();
    AppInventory* inventory = drc ? drc->inventory() : nullptr;
    if (!inventory) return 0;
    i32 taken = 0;
    core::Mat4 at = core::Mat4::identity();
    if (object) object->zd_MatrixGetM44(&at);
    if (fakePlayerZombie_) taken += inventory->add(0x214, at, 1, 1);
    if (AI_InteractiveObjectCallback* c = loot_ ? loot_ : instanceOf<AI_InteractiveObjectCallback>(object))
        for (i32 n = c->entryCount(); n != 0; n--) {
            const AI_InteractiveObjectCallback::Item item = c->item(0);
            if (item.type >= 0 && item.count != 0) taken += inventory->add(item.type, at, item.count, -1);
            c->remove(0);
        }
    return taken;
}

}  // namespace rabbids
