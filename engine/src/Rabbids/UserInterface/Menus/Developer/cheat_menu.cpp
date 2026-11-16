#include <cstdio>

#include "Rabbids/Flow/cheat_gate.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"
#include "Rabbids/UserInterface/Menus/Developer/developer_menus.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/human_puppet.h"

namespace rabbids {

namespace {
constexpr u32 kWhite = 0xFFFFFFFF;
constexpr u32 kSelected = 0xFF00FFFF;

CheatModes* modes() {
    Universe* universe = Universe::instance();
    return universe ? &universe->cheats() : nullptr;
}

const char* onOff(bool on) { return on ? "On" : "Off"; }

// 0x101242B0's argument: player 0's puppet of kind 0 (0x102DB320(0): the actor, its +0xBC table's vt+0x94(0)),
// whose ignoring pafs (0x10273FC0) also counts as God Mode
const Puppet* firstPersonPuppet() {
    const PlayerManager* players = PlayerManager::instance();
    const PlayableActor* actor = players ? players->actor() : nullptr;
    return actor && actor->puppet() ? actor->puppet()->puppetOfKind(0) : nullptr;
}
}  // namespace

void CheatMenu::start() {
    // 0x10124210 stores the pause menu's context and posts event 7; the page's enter (0x10125260)
    // starts the machine, shows state 6 and turns the Switch Weapons cheat on (+0x106E = 1)
    if (CheatModes* c = modes()) c->switchWeapon = true;
    active_ = true;
    skip_ = true;
    list_.reset(kItems);
    draw();  // (no frame without the page's text)
}

void CheatMenu::stop() {
    active_ = false;
    skip_ = false;
}

void CheatMenu::update() {
    if (!active_) return;
    if (skip_) {
        // (the frame that opened it: the pause menu's update, which opened it, drew its page already)
        skip_ = false;
        return;
    }

    // 0x101244A0: B (0x201) goes back to the pause menu's list (event 6, then 0x10123B10)
    if (DebugInput::pressed(DebugInput::kBack)) {
        // (the function goes on to print the page this frame, 0x101244A0; the pause list's text comes with
        // its state's next update: no frame is left without text)
        draw();
        active_ = false;
        owner_.pause().show();
        owner_.pause().resume();

        return;
    }

    // 0x10124950: down (0x203) and up (0x202)
    if (DebugInput::pressed(DebugInput::kDown)) list_.down();
    if (DebugInput::pressed(DebugInput::kUp)) list_.up();

    // 0x10124E90: A (0x200) changes the selected cheat (0x101250B0)
    if (DebugInput::pressed(DebugInput::kConfirm)) change(list_.selection);
    draw();
}

std::string CheatMenu::label(i32 item) const {
    // 0x10124FE0
    static const char* const names[] = {
        "God Mode",        "Buddha Mode",         "Invisible",        "Fly Mode (with LB + RB)", "Speed Mode",
        "Unlimited Ammo",  "Unlimited Adrenalin", "Switch Weapons",   "Fullfill Fever meter",    "Unlimited Stamina",
        "Weapon XP Level", "DRC Upgrade Level",   "Force Perk Weapon"};

    return item >= 0 && item < kItems ? names[item] : "";
}

std::string CheatMenu::value(i32 item) const {
    // 0x10124BE0
    const CheatModes* c = modes();
    if (!c) return "";

    switch (item) {
        case 0:
            return onOff(cheatProtected(firstPersonPuppet()));  // 0x101242B0
        case 1:
            return onOff(c->buddha);
        case 2:
            return onOff(c->invisible);
        case 3:
            return onOff(c->fly);
        case 4:
            return onOff(c->doubleSpeed);
        case 5:
            return onOff(c->ammoUnlimited);
        case 6:
            return onOff(c->adrenalinUnlimited);
        case 7:
            return onOff(c->switchWeapon);
        case 8:
            return "";
        case 9:
            return onOff(c->staminaUnlimited);
        case 10:
            switch (c->weaponXPLevel) {
                case -1:
                    return "inactive";
                case 0:
                case 1:
                case 2:
                case 3:
                case 4:
                    return "level " + std::to_string(c->weaponXPLevel);
                default:
                    return "level > 4 (weird)";
            }
        case 11:
            switch (c->drcUpgradeLevel) {
                case 0:
                    return "0 : NO DRC";
                case 1:
                    return "1 : basic Sonar (NO Scanner)";
                case 2:
                    return "2 : add basic Scanner";
                case 3:
                    return "3 : add auto Sonar + improved Scanner";
                case 4:
                    return "4 : add decipher black light";
                case 5:
                    return "5 : add door hacking  + high rande scanner";
                case -1: {
                    // "Cheat disabled (level %d)" with the game player's own level (0x1019A070)
                    const PlayerManager* players = PlayerManager::instance();
                    const Player* player = players ? players->player(0) : nullptr;
                    char text[64];

                    std::snprintf(text, sizeof(text), "Cheat disabled (level %d)", player ? player->drcLevel : 0);
                    return text;
                }
                default:
                    return "level not between 0 and 5 (ERROR !!!???)";
            }
        case 12:
            return onOff(c->forcePerk);
        default:
            return "Unknown selection";
    }
}

void CheatMenu::change(i32 item) {
    // 0x101250B0
    CheatModes* c = modes();
    if (!c) return;

    switch (item) {
        case 0:
            c->god = !cheatProtected(firstPersonPuppet());
            break;  // +0x106B = (0x101242B0() == 0)
        case 1:
            c->buddha = !c->buddha;
            break;
        case 2:
            c->invisible = !c->invisible;
            break;
        case 3:
            c->fly = !c->fly;
            break;
        case 4:
            c->doubleSpeed = !c->doubleSpeed;
            break;
        case 5:
            c->ammoUnlimited = !c->ammoUnlimited;
            break;
        case 6:
            c->adrenalinUnlimited = !c->adrenalinUnlimited;
            break;
        case 7:
            c->switchWeapon = !c->switchWeapon;
            break;
        case 9:
            c->staminaUnlimited = !c->staminaUnlimited;
            break;
        case 10:
            c->weaponXPLevel = (c->weaponXPLevel + 2) % 6 - 1;
            break;  // -1, 0..4
        case 11:
            // +0x107C + 1, past 5 back to -1; 0x10124250 stores it and 0x1019A390 re-tells the GamePad's
            // applications (which read the player's own level)
            c->drcUpgradeLevel = c->drcUpgradeLevel + 1 > 5 ? -1 : c->drcUpgradeLevel + 1;
            break;
        case 12:
            c->forcePerk = !c->forcePerk;
            break;
        default:
            break;  // 8 (Fullfill Fever meter) has no case
    }
}

void CheatMenu::draw() const {
    // 0x101244A0: the title; 0x101248A0: the footer; 0x101246B0: the rows from y = 0.3, 0.04 apart, the
    // label at x = 0.2, the value at x = 0.6, a marker column at x = 0.9
    DebugText::print(0.5f, 0.05f, kWhite, "Pause");
    DebugText::print(0.5f, 0.15f, kWhite, "CHEAT");
    DebugText::print(0.1f, 0.9f, kWhite, "Exit (Back & A)");
    DebugText::print(0.6f, 0.9f, kWhite, "Confirm (A)");
    DebugText::print(0.8f, 0.9f, kWhite, "Change (B)");
    f32 y = 0.3f;
    for (i32 item = list_.first; item < list_.count; ++item, y += 0.04f) {
        const bool selected = item == list_.selection;
        DebugText::print(0.9f, y, kWhite, " |");
        if (selected) DebugText::print(0.9f, y, kWhite, "O");
        DebugText::print(0.2f, y, selected ? kSelected : kWhite, label(item));
        DebugText::print(0.6f, y, selected ? kSelected : kWhite, value(item));
    }
}

}  // namespace rabbids
