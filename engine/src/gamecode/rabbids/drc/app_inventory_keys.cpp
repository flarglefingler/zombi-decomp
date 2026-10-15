// rabbids::AppInventory's keys (0x101FA990): the screen's selection, quick slots, drop, use and
// item information while on, and the game's quick-slot keys (docs/gameplay/inventory.md 9.4). The
// controller's tests inline in the DLL (the pad's slot +4, the game flow's sequence check
// 0x10288D60, the set's mask, the group being the set, the binding's held vt+0x1C and changed
// vt+0x20) are the player manager's (menuPressed, held, changed, menuStick); [I] the pad's slot and
// the sequence check pass, as for the other keys. On PC the keys' and the pad's bindings of
// 0x115..0x118 answer false at vt+0x8 / vt+0x10 (0x100051A0, 0x1006DA10), so each quick slot key's
// first test never passes and its second (held and changed) is the one that runs. While looting
// (+0x9C4) the loot side takes from the container and T switches the sides (docs/gameplay/loot.md 4).
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "rabbids/drc/app_inventory.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/hud/hud_bag_item.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/interfaces.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"
#include "rabbids/weapons/weapon_stats.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->zd_EventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

bool isWeapon(i32 type) { return (0 <= type && type < 0x56) || type == 0x12E || type == 0x12F; }  // 0x100E0630
bool medicine(i32 t) { return (0xC9 <= t && t <= 0xD0) || (0xD3 <= t && t <= 0xD5); }      // 0x101F8960

// 0x101F8530: the quest items, which go to the quest items' application (none in a slot)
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

// The controller's vt+0xA8 (0x10005740): the quick slot's blink, 0.35 s ([0x10319684])
constexpr f32 kBlink = 0.35f;

// The first `n` characters of a UTF-8 text (wcsncpy_s(buffer, 8, text, 7): a statistic's text kept to
// 7 characters)
std::string firstCharacters(const std::string& text, size_t n) {
    size_t at = 0;
    for (size_t count = 0; at < text.size() && count < n; count++) {
        at++;
        while (at < text.size() && (u8(text[at]) & 0xC0) == 0x80) at++;
    }
    return text.substr(0, at);
}

// The weapon's description formatted with its statistics' texts (0x102FDC20: _snwprintf_s into 0x100
// characters, 0xFF at most): each string conversion (%s, %ls with its flags and width) takes the next
// text, %% a percent; the texts are the fire power's, the firing speed's, the precision's and the
// clip capacity's, in that order
std::string formatStatistics(const std::string& format, const std::array<std::string, 4>& texts) {
    std::string out;
    size_t next = 0;
    for (size_t i = 0; i < format.size(); i++) {
        if (format[i] != '%') {
            out += format[i];
            continue;
        }
        if (i + 1 < format.size() && format[i + 1] == '%') {
            out += '%';
            i++;
            continue;
        }
        size_t j = i + 1;
        bool left = false;
        while (j < format.size() && std::strchr("-+ #0", format[j])) left |= format[j++] == '-';
        size_t width = 0;
        while (j < format.size() && std::isdigit(u8(format[j]))) width = width * 10 + size_t(format[j++] - '0');
        while (j < format.size() && std::strchr("lhL", format[j])) j++;
        const bool text = j < format.size() && (format[j] == 's' || format[j] == 'S') && next < texts.size();
        std::string arg = text ? texts[next++] : std::string();
        if (arg.size() < width) arg = left ? arg + std::string(width - arg.size(), ' ') : std::string(width - arg.size(), ' ') + arg;
        out += arg;
        i = j;
    }
    return firstCharacters(out, 0xFF);
}

}  // namespace

void AppInventory::screenKeys() {
    // 0x101FA990
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    PlayerManager* in = controller_;
    core::Vec3 stick{};  // DAT_1039A3B0: (0, 0, 0)
    // (0x101F89A0: a loot container of type 6 (+0x9C8): the looting's)
    if (!inventory_ && player_ && player_->actor) inventory_ = player_->actor->inventory();  // +0x90C
    if (on_) {
        selectTimer_ = ai.MTH_FloatBlend(selectTimer_, 50.0f, ai.TIME_GetDT() * 3.0f);
        lootSelectTimer_ = ai.MTH_FloatBlend(lootSelectTimer_, 50.0f, ai.TIME_GetDT() * 3.0f);
        if (!looting_ || !lootRight_) {
            // The selection: the stick (0x110) past 0.8 long with the timer past 20: a column right
            // or left (x past ±0.7), else up to the top row from the bottom one (odd) or down
            // (even) (y past ±0.7); kept within the slots in use, the timer restarted
            if (in && in->menuStick(&stick) &&
                0.8f < std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z) && 20.0f < selectTimer_) {
                i32 to = selection_;
                if (0.7f < stick.x) {
                    to = selection_ + 2;
                } else if (stick.x < -0.7f) {
                    to = selection_ - 2;
                } else if (0.7f < stick.y && selection_ % 2 == 1) {
                    to = selection_ - 1;
                } else if (stick.y < -0.7f && selection_ % 2 == 0) {
                    to = selection_ + 1;
                }
                if (nbSlot_ <= to) to -= 2;
                if (to < 0) to += 2;
                if (to != selection_) {
                    selectTimer_ = 0;
                    selection_ = to;
                }
            }
            // A quick slot's old icon cleared once its blink is over ("10")
            if (quickBlink_ != -1) {
                const f32 left = quickBlinkTimer_ - ai.TIME_GetDT();
                quickBlinkTimer_ = left;
                if (left < 0.0f) {
                    quickBlinkTimer_ = 0;
                    event("setQuickSlotEvent", {"bag_" + std::to_string(quickBlink_), "10"});
                    quickBlink_ = -1;
                }
            }
            // The quick slots' keys, for a weapon or a medicine: 1 and 2 (0x115, 0x116) make the
            // selection quick slot 1 / 2 (no other quick slot keeps it), the slot they held
            // blinking for 0.35 s; 3 and 4 (0x117, 0x118) make it quick slot 3 / 4 and give a
            // blinking slot back to quick slot 1 / 2 (the GamePad's double presses: the first
            // press is a single one)
            const i32 type = slots_[size_t(selection_)].type;
            if (isWeapon(type) || medicine(type)) {
                auto unique = [&]() {
                    for (i32& h : hotkeys_)
                        if (h == selection_) h = -1;
                };
                for (i32 k = 0; k < 4; k++) {
                    if (!in || !in->menuPressed(0x115 + u32(k))) continue;
                    unique();
                    if (k < 2) {
                        if (hotkeys_[k] != -1) {
                            quickBlink_ = hotkeys_[k];
                            quickBlinkTimer_ = kBlink;
                        }
                    } else if (quickBlink_ != -1) {
                        hotkeys_[k - 2] = quickBlink_;
                        quickBlink_ = -1;
                    }
                    hotkeys_[k] = selection_;
                }
            }
            // R: the selected item dropped
            if (slots_[size_t(selection_)].type != -1 && in && in->menuPressed(0x101)) drop();
            // E (0x103), not looting: a weapon taken out (forced), a medicine taken below full
            // health; the drag ended for anything else
            if (!looting_ && in && in->menuPressed(0x103)) {
                const i32 t = slots_[size_t(selection_)].type;
                if (!isWeapon(t)) {
                    dragCancel();
                    PlayableActor* a = player_ ? player_->actor : nullptr;
                    if (a && a->healthOf(false) < a->maxHealth() && medicine(t)) use(selection_, false);
                } else {
                    use(selection_, true);
                }
            } else if (looting_) {
                chestPut();  // E into a chest (type 6)
            }
        } else {
            lootKeys(stick);  // the loot list's side
        }
        itemInfoSend();
        // Looting: T (0x106) switches the side (+0x9C5), the drag ended (0x101F9400), the notice 3
        if (looting_ && in && in->menuPressed(0x106)) {
            dragCancel();
            lootRight_ = !lootRight_;
            notice(3);  // 0x101CF150
        }
        // The scrolling, with the stick past 0.8: the columns shown follow the selection's (7 of
        // them), the scroll bar's ratio past 14 slots (its frame 1..100), the slots' offset
        if (0.8f < std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z)) {
            i32 first = 0;
            if (!looting_ || !lootRight_) {
                const i32 column = selection_ / 2;
                if (columnLast_ < column) {
                    columnLast_ = column;
                    columnFirst_ = column - 6;
                }
                if (column < columnFirst_) {
                    columnLast_ = column + 6;
                    columnFirst_ = column;
                }
                first = columnFirst_;
            } else {
                const i32 column = lootSelection_ / 2;
                if (lootColumnLast_ < column) {
                    lootColumnLast_ = column;
                    lootColumnFirst_ = column - 6;
                }
                if (column < lootColumnFirst_) {
                    lootColumnLast_ = column + 6;
                    lootColumnFirst_ = column;
                }
                first = lootColumnFirst_;
            }
            const f32 size = dragSize_;  // +0x9E4
            f32* ratio = nullptr;
            const bool lootBar = looting_ && lootRight_ && 15 <= lootCount_;
            if (lootBar) {
                ratio = &lootScrollRatio_;
                *ratio = f32((f64(lootColumnLast_) - 6.0) / (f64(lootCount_ / 2 - 1 + lootCount_ % 2) - 6.0));
            }
            if ((!looting_ || !lootRight_) && 14 < nbSlot_) {
                ratio = &scrollRatio_;
                *ratio = f32((f64(columnLast_) - 6.0) / (f64(nbSlot_ / 2 - 1 + nbSlot_ % 2) - 6.0));
            } else if (!lootBar) {
                ratio = nullptr;
            }
            if (!ratio) {
                scrolling_ = false;
            } else {
                if (scrollbar_) {
                    const i32 frame = i32(f64(*ratio) * 99.0 + 1.0);
                    if (scrollbar_->frame() != frame || (scrollbar_->flags() & 4)) {
                        scrollbar_->frameSet(frame);
                        scrollbar_->flagsSet((scrollbar_->flags() & ~4u) | 8u);
                    }
                }
                scrolling_ = true;
                xOffset_ = f32((f64(size) * 0.92 * f64(first)) / 684.0);
            }
        }
    }
    // The game's quick-slot keys (11..14: 1..4 in set 0, the first pressed): its slot used, forced
    if (!in) return;
    for (i32 k = 0; k < 4; k++) {
        const u32 a = 11 + u32(k);
        if (!(in->held(a) && in->changed(a))) continue;
        if (hotkeys_[k] != -1) use(hotkeys_[k], true);
        return;
    }
}

void AppInventory::drop() {
    // 0x101FA990's R (0x101F9400 inline first)
    dragCancel();
    Slot& s = slots_[size_t(selection_)];
    const i32 type = s.type;
    bool droppable = false;
    if (!questItem(type)) {
        if (type < 7)
            droppable = type != 6 && type != 1;   // not the bat or the pistol
        else
            droppable = u32(type - 0x1F6) > 1;    // not a torch
        // (the versus modes' bit 6 aside: not a letter of Dee, 0x218, nor a map piece 0x259..0x266)
        droppable = droppable && type != 0x218 && (type < 0x259 || 0x266 < type) && equipped_ != selection_;
    }
    if (!droppable) {
        notice(6);  // 0x101CF150
        return;
    }
    // The playable actor's 0x100DEA90(type, count, -1): its pickup dropped at the feet. [I] Not
    // made: the pickups' duplicates (0x100DECD0: the puppet's DYN position, a ray down along a
    // random direction, OBJ_DuplicatePosSet, the pickup's count) aren't mirrored, like the add's
    // leftover (0x100DEC20) (docs/deviations.md T77)
    // None left (0x101F6E30): its instance forgotten (the instances' entry of 0x1024A360's index:
    // [I] without one the DLL writes -1 before the array, not reproduced)
    if (countOf(type) < 1 && inventory_) inventory_->forget(type);
    s = Slot{};
    notice(2);
    for (i32 i = 0; i < 4; i++) {
        if (hotkeys_[i] != selection_) continue;
        hotkeys_[i] = -1;
        hotkeyTypes_[i] = -1;
        hotkeyCounts_[i] = 0;
        break;
    }
}

void AppInventory::lootKeys(core::Vec3& stick) {
    // 0x101FA990's loot side (looting, +0x9C5): with entries (+0x130), the stick (0x110) moves the
    // selection (+0x868) as the slots' does with the loot's timer (+0x86C), within the entries, onto
    // a held entry (any in a chest, 0x101F89A0); E (0x103) takes the selected entry: refused (the
    // notice 6) unless it fits (0x101F8620), else added (0x101F3720: 0x101F31E0 at the identity),
    // its instance made (0x10249EC0(type, 1)), the drag ended, the container's entry taken out
    // (0x10178060) with what didn't fit put back (vt+0x54), the notice 0x2A; the loot entry cleared
    // (0x101F6450), the last column back by one when the entries are odd and it was the last, the
    // selection back by one
    PlayerManager* in = controller_;
    if (lootCount_ <= 0) return;
    AI_InteractiveObjectCallback* c = lootContainer();  // 0x101F6CA0
    const bool chest = c && c->lootType() == 6;          // 0x101F89A0
    if (in && in->menuStick(&stick) &&
        0.8f < std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z) && 20.0f < lootSelectTimer_) {
        i32 to = lootSelection_;
        if (0.7f < stick.x) {
            to = lootSelection_ + 2;
        } else if (stick.x < -0.7f) {
            to = lootSelection_ - 2;
        } else if (0.7f < stick.y && lootSelection_ % 2 == 1) {
            to = lootSelection_ - 1;
        } else if (stick.y < -0.7f && lootSelection_ % 2 == 0) {
            to = lootSelection_ + 1;
        }
        if (lootCount_ <= to) to -= 2;
        if (to < 0) to += 2;
        if (0 <= to && to < 32 && (chest || loot_[size_t(to)].type != -1) && to != lootSelection_) {
            lootSelectTimer_ = 0;
            lootSelection_ = to;
        }
    }
    if (lootSelection_ < 0 || 32 <= lootSelection_) return;
    const Slot e = loot_[size_t(lootSelection_)];
    if (e.type == -1 || !in || !in->menuPressed(0x103)) return;
    if (!fits(e.type, e.count)) {
        notice(6);
        return;
    }
    const i32 placed = add(e.type, core::Mat4::identity(), e.count, e.countMax);  // 0x101F3720
    if (inventory_) inventory_->itemInstance(e.type, true);                      // 0x10249EC0(type, 1)
    dragCancel();
    if (c) {
        c->remove(lootSelection_);                            // 0x10178060
        if (placed < e.count) c->add(e.type, e.count - placed);  // vt+0x54
        notice(0x2A);
    }
    loot_[size_t(lootSelection_)] = Slot{-1, 0, 0};  // 0x101F6450
    if (lootCount_ / 2 == lootColumnLast_ && lootCount_ % 2 == 1) {
        lootColumnLast_--;
        if (0 < lootColumnFirst_) lootColumnFirst_--;
    }
    if (--lootSelection_ < 0) lootSelection_ = 0;
}

void AppInventory::chestPut() {
    // 0x101FA990's E while looting from the slots' side: into a chest (type 6, 0x101F6CA0) the
    // selected slot's item (not the bat, the pistol or a torch): the drag ended, the chest's put-in
    // (0x10177100); all placed: the slot cleared (0x101F6450), the notice 0x2B; else the slot's count
    // what's left and the notice 6 (nothing placed) or 0x2B; its hotkey cleared (0x101F9470)
    PlayerManager* in = controller_;
    AI_InteractiveObjectCallback* c = lootContainer();
    if (!c || c->lootType() != 6) return;
    Slot& s = slots_[size_t(selection_)];
    const i32 t = s.type;
    if (t == -1) return;
    if (t < 7 ? (t == 6 || t == 1) : u32(t - 0x1F6) <= 1) return;
    if (!in || !in->menuPressed(0x103)) return;
    dragCancel();
    bool placed = false;
    const i32 rest = c->putIn(t, s.count, s.countMax, &placed);
    if (!placed) {
        notice(s.count == rest ? 6 : 0x2B);
        s.count = rest;
    } else {
        s = Slot{};
        notice(0x2B);
    }
    hotkeyClear(selection_);
}

void AppInventory::itemInfoSend() {
    // 0x101FA990's end: the selected entry's (the loot's while looting on its side) title and
    // description (0x101F6FC0: the first m_OasisItemInfos of its type, -1 / -1 without), its icon
    // (0x10125D40), the texts of the application's own object (0x10010D10 with file 1, sub-entry 0)
    const bool loot = looting_ && lootRight_ && 0 <= lootSelection_ && lootSelection_ < 32;
    const i32 type = loot ? loot_[size_t(lootSelection_)].type : slots_[size_t(selection_)].type;
    i32 title = -1, description = -1;
    for (const zd_Oasis& o : oasis_) {
        if (o.item != type) continue;
        title = o.title;
        description = o.description;
        break;
    }
    const i32 icon = zd_HudBagItem::iconRank(type);
    const std::string titleText = StringStruct::textOf(object, 1, title, 0);
    const std::string descriptionText = StringStruct::textOf(object, 1, description, 0);
    // 0x101F5F60: displayItemInfoEvent("1", icon, title, description, a, b, "PLACEHOLDER EXTRA")
    auto send = [](i32 iconRank, const std::string& t, const std::string& d, i32 a, i32 b) {
        event("displayItemInfoEvent", {"1", std::to_string(iconRank), t, d, std::to_string(a), std::to_string(b),
                                       "PLACEHOLDER EXTRA"});
    };
    if (title == -1) {
        send(0, "PLACEHOLDER TITLE", "PLACEHOLDER DESCRIPTION", 0, 0);
        return;
    }
    // A weapon's (its template's pickup's item instance has a weapon, 0x1024A530 → 0x100D9000 →
    // 0x10169600 → 0x100D9140): its description formatted with its statistics' texts (0x10054750,
    // 0x10054950, 0x10054E40, 0x10054630, each kept to 7 characters), 4 and 0x4D; another item's
    // 0xB and 0x21
    zd_WeaponStats stats;
    if (!inventory_ || !inventory_->templateWeaponStats(type, &stats)) {
        send(icon, titleText, descriptionText, 0xB, 0x21);
        return;
    }
    const std::array<std::string, 4> texts = {firstCharacters(stats.firePowerText(), 7), firstCharacters(stats.firingSpeedText(), 7),
                                              firstCharacters(stats.precisionText(), 7), firstCharacters(stats.capacityText(), 7)};
    send(icon, titleText, formatStatistics(descriptionText, texts), 4, 0x4D);
}

}  // namespace rabbids
