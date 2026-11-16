// rabbids::APPQuestItems' screen ("MY GEAR") on FIRe's player 2 (HUD_COMMANDER): the backpack's line,
// the slots' items, the 15 quest items' grid with its selection and the selected item's information.
// docs/gameplay/quest_items.md.
#include <cmath>
#include <string>

#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/UserInterface/Hud/hud_bag_item.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string number(i32 v) { return formatW(8, 7, "%d", v); }

AppInventory* inventoryApp() {
    DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<AppInventory*>(drc->application(DRCManager::kInventory)) : nullptr;  // 0x102AABF0(0xC)
}

}  // namespace

i32 APPQuestItems::icon(i32 type) const {
    // 0x10210B60
    if (type != 0x1FB) return HudBagItem::iconRank(type);  // 0x10125D40
    for (const Entry& e : entries_)
        if (e.type == 0x1FB) return e.count < 1 ? 0x49 : 0x48;

    return 0x49;
}

void APPQuestItems::itemEventSend(i32 first, i32 slot, i32 type, i32 count) const {
    // 0x10211890
    if (type == 0x208) {
        // The Prepper pad: the game player 0's pad level (0x102DBCF0(0), 0x1019A070) less one from
        // 2, at most 4
        const PlayerManager* pm = PlayerManager::instance();
        const Player* gp = pm ? pm->player(0) : nullptr;
        u32 level = gp ? u32(gp->drcLevel) : 0;

        if (level < 5) {
            if (1 < level) level--;
        } else {
            level = 4;
        }

        count = i32(level);
    }

    std::string counted;
    if (type == 0x1C3 || type == 0x1C4 || type == 0x1C7 || type == 0x1C8 || type == 0x208 || type == 0x200 ||
        type == 0x218)
        counted = number(count);
    event("setQuestItemEvent", {number(first), number(slot), number(icon(type)), counted});
}

void APPQuestItems::initEventSend() const {
    // 0x10211450: the inventory application's line (0x101F6F20: "%ls %i" of its object's text file 0
    // entry 0x16 and its m_NbSlot, into 0x20), an empty one, and the backpack's picture
    const AppInventory* inv = inventoryApp();
    std::string line;
    if (inv)
        line = formatW(0x20, 0x1F, "%s %i", StringStruct::textOf(inv->object, 0, 0x16, 0).c_str(), inv->slotCount());
    const i32 type = entries_[kBackpack].type;  // (+0x178)
    i32 picture = type == 0x215 ? 2 : type == 0x216 ? 3 : 1;
    if (player_ && player_->characterWoman()) picture += 3;  // (the game player's +0x3E8)
    event("initQuestItemEvent", {line, "", formatW(0x20, 0x1F, "%d", picture)});
}

void APPQuestItems::activeSet(bool on) {
    // 0x10211520
    DRCApplication::activeSet(on);  // 0x101CF350
    selection_ = 0;
    touchedZone_ = 0x80;
    PlayerManager* c = controller_;
    if (!on) {
        for (Slot& s : slots_)
            if (s.zone != 0x80) {
                if (c) c->zoneRemove(s.zone);  // 0x10196BE0
                s.zone = 0x80;
            }
        if (closeZone_ != 0x80) {
            if (c) c->zoneRemove(closeZone_);  // (the DLL frees it without the controller's test)
            closeZone_ = 0x80;
        }

        return;
    }

    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    for (i32 i = 0; i < 18; i++) {
        HudElement& el = *slots_[size_t(i)].element;
        el.placeRead();       // 0x101258C0
        el.visibleSet(true);  // (inline)
        if (!c || 15 <= i) continue;

        // The quest items' zones: the element's rectangle, its place its centre (0x101254E0: its size)
        el.placeKnow();  // 0x101253C0
        const f32 w = el.width(), h = el.height();
        const f32 x0 = ((el.x() + 213.0f) - w * 0.5f) / 1280.0f;
        const f32 y0 = ((el.y() + 120.0f) - h * 0.5f) / 720.0f;
        const f32 x1 = ((el.width() + el.x() + 213.0f) - w * 0.5f) / 1280.0f;
        const f32 y1 = ((el.height() + el.y() + 120.0f) - h * 0.5f) / 720.0f;
        u32& zone = slots_[size_t(i)].zone;

        if (zone != 0x80) {
            c->zoneRemove(zone);
            zone = 0x80;
        }

        zone = c->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
    }
}

void APPQuestItems::infoSend(i32 type) const {
    // 0x10211C50's end: the type's m_OasisItemInfos (0x101F6FC0) texts of the inventory application's
    // object, file 1 (0x10010D10)
    const AppInventory* inv = inventoryApp();
    i32 title = -1, description = -1;
    if (inv) inv->oasisRanks(type, &title, &description);
    if (title == -1) {
        event("displayQuestItemInfoEvent",
              {number(1), number(0), "PLACEHOLDER TITLE", "PLACEHOLDER DESCRIPTION<br>PLACEHOLDER TEXT"});
        return;
    }

    event("displayQuestItemInfoEvent",
          {number(1), number(icon(entries_[size_t(selection_)].type)), StringStruct::textOf(inv->object, 1, title, 0),
           StringStruct::textOf(inv->object, 1, description, 0)});
}

void APPQuestItems::update(f32 dt) {
    // 0x10211C50
    iconsUpdate();  // vt+0x64 (the base's, 0x101CF600)
    if (!ready_) {
        ready_ = ready();  // vt+0x80
        if (!ready_) return;
    }

    if (!on_ && !(manager_ && manager_->askedIs(type_))) return;  // 0x102ABF60
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The stick's repeat clock toward 50, three times the frame's time (TIME_GetDT)
    repeat_ = ai.MTH_FloatBlend(repeat_, 50.0f, ai.TIME_GetDT() * 3.0f);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire && manager_)  // dps_quest_items (the manager's +0x6A4) at the carousel's slide (0x102AAF80: 1)
        fire->movieElementSetPosXY(kPlayer, manager_->questItemsElement(), 0.0f, (1.0f - 1.0f) * 480.0f);
    PlayerManager* c = controller_;

    if (c && (!(c->touchFlags() & 8) || (manager_ && manager_->askedIs(type_)))) {
        // The menus' stick (action 0x110 in set 1), past 0.8 and the clock past 20: right, left, up,
        // down through the 5 × 3 grid, the notice 8
        core::Vec3 stick{};
        c->menuStick(&stick);
        if (0.8f < std::sqrt(stick.y * stick.y + stick.x * stick.x + stick.z * stick.z) && 20.0f < repeat_) {
            const i32 sel = selection_;
            i32 next = sel;
            if (0.7f < stick.x && sel % 5 <= 3)
                next = sel + 1;
            else if (stick.x < -0.7f && 1 <= sel % 5)
                next = sel - 1;
            else if (0.7f < stick.y && 5 <= sel)
                next = sel - 5;
            else if (stick.y < -0.7f && sel < 10)
                next = sel + 5;
            if (next != sel) {
                repeat_ = 0;
                selection_ = next;
                notice(8);  // 0x101CF150
            }
        }
    } else if (c) {
        // A press: a quest item's slot holding an item selects it
        for (const Slot& s : slots_)
            if (s.zone < 0x80 && c->zonePressed(s.zone) && entries_[size_t(s.index)].type != -1 &&
                s.index < 15) {  // 0x101CEFE0
                selectedType_ = entries_[size_t(s.index)].type;
                selection_ = s.index;
                touchedZone_ = s.zone;
            }
        if (closeZone_ < 0x80 && c->zonePressed(closeZone_)) {
            selectedType_ = -1;
            c->zoneRemove(closeZone_);  // 0x10196BE0
            closeZone_ = 0x80;
        }
    }

    selectedType_ = entries_[size_t(selection_)].type;

    // The 15 quest items' slots: the selected one at frame 2, the others 1 (0x10096440), updated
    for (i32 i = 0; i < 15; i++) {
        HudElement& el = *slots_[size_t(i)].element;
        el.framePlaySet(i == selection_ ? 2 : 1, false);
        el.update(dt);  // vt+0x10
    }

    infoSend(selectedType_);
    touchedZone_ = 0x80;
}

}  // namespace rabbids
