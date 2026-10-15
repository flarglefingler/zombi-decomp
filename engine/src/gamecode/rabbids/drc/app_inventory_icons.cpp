// rabbids::AppInventory's key guide (vt+0x64, 0x101FD160): the icons under the backpack's screen
// (E Equip, R Drop, Q Close, the carousel's C and V) by the selected item, and the
// quick slots' helper (HUD_COMMANDER's displayQuickslotsEvent). docs/gameplay/inventory.md 9.4,
// The key guide.
#include "rabbids/drc/app_inventory.h"

#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {

namespace {

bool isWeapon(i32 t) { return (0 <= t && t < 0x56) || t == 0x12E || t == 0x12F; }  // 0x100E0630
bool medicine(i32 t) { return (0xC9 <= t && t <= 0xD0) || (0xD3 <= t && t <= 0xD5); }

// 0x101F8530: the quest items (the quest items' application holds them)
bool questItem(i32 t) {
    switch (t) {
        case 0x1C3: case 0x1C4: case 0x1C5: case 0x1C6: case 0x1C7: case 0x1C8: case 0x1F8: case 0x1F9:
        case 0x1FA: case 0x1FB: case 0x1FD: case 0x1FF: case 0x200: case 0x203: case 0x204: case 0x205:
        case 0x206: case 0x208: case 0x209: case 0x20A: case 0x20B: case 0x20C: case 0x20D: case 0x20E:
        case 0x20F: case 0x210: case 0x211: case 0x212: case 0x213: case 0x214: case 0x215: case 0x216:
        case 0x217: case 0x218: return true;
        default: return false;
    }
}

// 0x101F84F0: a letter of Dee or a map piece (the game flags' bit 6, the versus modes', clear: [I] 0)
bool letterOrMap(i32 t) { return t == 0x218 || (0x258 < t && t < 0x267); }

void quickslotsShow(const char* show, const std::string& title, bool full) {
    // HUD_COMMANDER's displayQuickslotsEvent on FIRe's player 2: "0" alone, or the shown flag, the
    // menu bank's file 5 entry 0xE2 and the four quick slots' glyph codes (24 twice, 25, 35, 36)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    if (!full) {
        const char* argv[1] = {show};
        fire->zd_EventCall(2, "displayQuickslotsEvent", 1, argv);
        return;
    }
    const char* argv[7] = {show, title.c_str(), "24", "24", "25", "35", "36"};
    fire->zd_EventCall(2, "displayQuickslotsEvent", 7, argv);
}

}  // namespace

void AppInventory::iconsUpdate() {
    // 0x101FD160
    if (!on_) return;
    iconsClear();  // 0x101CE310
    if (looting_ && lootRight_) {
        // The loot's side: E takes the selected entry (action 3) when there's room for it: an empty
        // slot, or with none a stack of the type below its maximum (+0x148 below +0x14C), or a quest
        // item, letter or map piece (they go elsewhere); quick slots hidden; T switches the side
        // (action 9)
        i32 take = 0;
        const i32 type = loot_[size_t(lootSelection_)].type;  // +0x490 + 0x1C × +0x868
        if (type != -1) {
            if (emptySlots_ < 1) {  // +0x138
                for (i32 i = 0; i < nbSlot_; i++)
                    if (slots_[size_t(i)].count < slots_[size_t(i)].countMax && slots_[size_t(i)].type == type) {
                        take = 3;
                        break;
                    }
                if (questItem(type) || letterOrMap(type)) take = 3;
            } else {
                take = 3;
            }
        }
        iconSet(0, take);
        quickslotsShow("0", "", false);
        iconSet(1, 9);
    } else {
        const i32 type = slots_[size_t(selection_)].type;  // +0x144 + 0x1C × +0x878
        const bool held = type != -1;
        // The bat (6), the pistol (1) and the torches (0x1F6, 0x1F7): never dropped nor put in (R's
        // refusal, 0x101FA990)
        const bool fixed = type == 6 || type == 1 || type == 0x1F6 || type == 0x1F7;
        const bool weapon = isWeapon(type);
        const bool heals = medicine(type);
        i32 first = 0;
        if (!looting_) {
            // E: a medicine below full health (6, "Use"), else a weapon (8, "Equip")
            const PlayableActor* a = player_ ? player_->actor : nullptr;
            const f32 health = a ? a->healthOf(false) : 0.0f;  // 0x10255200(0)
            const f32 max = a ? a->maxHealth() : 0.0f;         // 0x10255240(0)
            if (heals && health != max) first = 6;
            else if (weapon) first = 8;
        } else {
            // Looting a chest (0x101F89A0) from the slots' side: E puts the held item in (7) when the
            // chest has room (its entries below its slots, +0x134 / +0x130) or a stack of the type
            // below its maximum
            const AI_InteractiveObjectCallback* c = lootContainer();
            if (c && c->lootType() == 6 && held && !fixed) {
                if (lootEntries_ < lootCount_) {
                    first = 7;
                } else {
                    for (i32 i = 0; i < lootCount_ && i < i32(loot_.size()); i++)
                        if (loot_[size_t(i)].count < loot_[size_t(i)].countMax && loot_[size_t(i)].type == type) {
                            first = 7;
                            break;
                        }
                }
            }
        }
        iconSet(0, first);
        // (The keyboard input's key slot of action 0xB and its name, 0x10001460 / 0x10001780: read,
        // not used)
        const PlayerManager* pm = PlayerManager::instance();
        StringStruct title;
        title.owner = pm ? pm->localizationMenuBank() : 0;
        title.txtRank = 5;
        title.txdRank = 0xE2;
        title.subRank = 0;
        quickslotsShow(weapon || heals ? "1" : "0", title.text(), true);  // (0x101CECC0(0xE2))
        // R, the drop (5), for a held slot that isn't fixed nor the equipped one (+0x8EC)
        iconSet(2, held && !fixed && equipped_ != selection_ ? 5 : 0);
        if (!looting_) {
            iconSet(5, 0xB);
            iconSet(6, 0xC);
        } else {
            iconSet(1, 10);
        }
    }
    iconSet(3, 1);  // Q, "Close"
    iconsShow(true);
}

}  // namespace rabbids
