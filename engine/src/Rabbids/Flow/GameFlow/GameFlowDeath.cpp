#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Audio/Music.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/UserInterface/Menus/debug_input.h"

// GameFlowDeath (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   game_flow_death.cpp            (no class of its own)
//   game_flow_debug_pause.cpp      (no class of its own)
//   game_flow_rebirth_rules.cpp    (no class of its own)

namespace Rabbids {

// The single-player death and rebirth states (Rabbids.win32.f.dll 0x1019EB40, 0x1019E870,
// 0x101A03E0 and 0x101A0C70). The rebirth event starts after the new world
// loads through its Test_PlayerRebirth trigger (0x1002E9A0 -> 0x10033A30).
namespace {
void note(const char* message) {
    FlowEvent e{FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "%s", message);
    flowLogAdd(e);
}

bool confirmPressed() {
    // 0x1019E870: 0x101A13A0(1), then keyboard slots 0x65 and 0x63.
    if (g_io_Interface) {
        for (i32 pad = 0; pad < 4; pad++)
            if (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
                g_io_Interface->padJustPressed(pad, 1))
                return true;
    }

    return slotKeyJustPressed(0x65, false) || slotKeyJustPressed(0x63, false);
}

void inventoryHotkeysReset() {
    // 0x102AABF0(0xC) -> 0x101F3E20 on the inventory application
    if (DRCManager* drc = DRCManager::instance())
        if (auto* inventory = dynamic_cast<AppInventory*>(drc->application(DRCManager::kInventory)))
            inventory->hotkeysReset();
}
}  // namespace

void GameFlow::deathBookkeeping(i32, bool infected) {
    // 0x101A03E0: once in a life, and never for multiplayer, nor in the protected state
    // (0x101242B0: m_CheatMode_God) or with m_CheatMode_Buddha (+0x106C). The online guard is not
    // reachable in this local session. Its map pins are the macro map's (below); the rest of the
    // function is telemetry (0x102E2950, 0x102E14E0) and the UbiServices leaderboard (0x1019A960).
    if (lifeEnded_ || (flags_ & kFlagMultiplayer)) return;
    if (cheatSpared(nullptr)) return;
    Universe* universe = Universe::instance();
    SaveManager* saves = universe ? &universe->saves() : nullptr;
    const PlayerManager* players = PlayerManager::instance();
    const PlayableActor* actor = players ? players->actor() : nullptr;

    if (!saves || !actor) return;
    for (const ai::Trigger& trigger : deathTriggers_)
        if (trigger.hasMethod()) trigger.run();  // 0x101A03E0, before the inventory snapshot

    if (rule_ & 1) {
        // 0x1019A150, then 0x10288EA0 on the game manager (the AI manager's +0x44): a death inside a
        // ProhibitedPlayerZombie zone is moved to that zone's object (every record below takes it)
        Gear::Vec3 position = actor->object->posGet();
        if (GameManager* game = GameManager::instance()) game->prohibitedZoneMove(position);
        inventoryHotkeysReset();  // after 0x10288EA0, before bits 3/4

        // The GamePad's macro map (0x102AAE70; bit 1's 0x102AABF0(0x18), the same application)
        DRCManager* drc = DRCManager::instance();
        APPMacroMap* map = drc ? drc->macroMap() : nullptr;
        if (rule_ & 8) {
            saves->lastZombieRecord(mapId_, position, infected);  // 0x101BFE90
            if (map) map->zombiePlaceSet(false);                  // 0x10215980(0): the current place
        } else if (rule_ & 0x10) {
            saves->lastZombieClear();  // 0x101A03E0 -> 0x101BDE40, before the snapshot
            if (map) map->zombiePlaceSet(true);  // 0x10215980(1): none
        }

        if ((rule_ & 2) && map) map->shelterSet(0);  // 0x10215A10(0): the Safe House

        // The quest items' application (0x102AAF70): the mission items lost at the death's position,
        // kept as a bag with rule bit 5 (0x10210D20)
        if (drc)
            if (APPQuestItems* q = drc->questItems()) q->missionItemsLost(position, ((rule_ >> 5) & 1) != 0);

        // The resources dealt again, the CCTV log 4 s later for 2 s, after the rebirth's map
        // (0x102C3140(4, 2, 1) on the AI manager's +0x9C, unchecked in the DLL)
        if (RessourcesManager* m = RessourcesManager::instance()) m->death(4.0f, 2.0f, true);
    }

    // The snapshot is after the old survivor's zombie record and before the new player's state.
    saves->snapshot();  // 0x101C0020
    if (rule_ & 1) {
        saves->rebirth((rule_ & 0x80) == 0);  // 0x101BB790(1, !bit7)
        const LoadingManager& loading = universe->loading();
        const u32 state = rebirthMapId_ ? rebirthStates_.key() : loading.rebirthWogByMission().key();
        const i32 map = rebirthMapId_ ? rebirthMapId_ : loading.rebirthMapId();

        saves->resumeSet(state, map);  // 0x101BFC20
    } else {
        saves->gameOver();  // 0x101BFB60(1)
    }

    if (rule_ & 4) saves->requestProfileSave();  // 0x101BE7D0
    lifeEnded_ = true;
}

void GameFlow::deathEnter() {
    // 0x1019EB40: with the game manager's HUD, its active text slots emptied (0x1012DF20); the
    // screen's time reset; outside multiplayer, with a local player's actor: +0x84's 0x4000
    // cleared and 0x2000 set unless +0xD8, the jamming/score panel and the DRC manager's sound
    // item 10 if bit 6, then 0x101A03E0 and the inventory's hotkeys reset (0x101F3E20). The
    // death doesn't pause the single-player world.
    if (Hud* hud = gameHud()) hud->activeTextClear();
    deathTime_ = 0.0f;
    flags_ = (flags_ & ~0x6000u) | (loadFlagD8_ ? 0u : 0x2000u);
    if (rule_ & 0x40) note("death: GamePad jamming on");

    // (the kind and the infection from the player's actor: vt+0x158, vt+0x154 on its +0x358)
    const PlayerManager* players = PlayerManager::instance();
    const PlayableActor* actor = players ? players->actor() : nullptr;
    const u32 by = actor ? actor->killedBy() : 0;

    deathInfected_ = (by & 0x1210000) != 0;
    if (const Universe* u = Universe::instance()) deathBestBefore_ = u->saves().deathBestScore();
    if (rule_ & 0x40) {
        if (g_FIRe_FIRe_Interface) {
            const char* jamming[] = {"1"};
            g_FIRe_FIRe_Interface->eventCall(7, "displayJammingEvent", 1, jamming);
        }

        // 0x102ABFE0(10): the DRC manager's sound helper (+0x468) plays its kit's item 10, tracked
        if (DRCManager* drc = DRCManager::instance())
            drc->sounds().playItem(10, true, nullptr, 0, false, i64(0xFFFFFFFFu));
        deathScreen(false);  // 0x1019EB40 calls 0x101A3D30 before the profile replacement.
    }

    deathBookkeeping((by & 0x210000) != 0 ? 2 : 1, deathInfected_);
    inventoryHotkeysReset();  // again, whatever the rule
}

void GameFlow::deathScreen(bool continueShown) {
    // 0x101A3D30: one nine-string event to FIRe player 8. The first call
    // hides Continue; 0x1019E870 calls it again after the 3 s wait.
    if (!g_FIRe_FIRe_Interface) return;
    const PlayerManager* pm = PlayerManager::instance();
    const Player* slot = pm ? pm->player(0) : nullptr;
    const SaveManager* saves = Universe::instance() ? &Universe::instance()->saves() : nullptr;

    if (!slot || !saves) return;
    const u32 score = slot->score;
    const bool survival = saves->survivorMode();
    const bool record = score > deathBestBefore_;
    const u32 best = std::max(score, deathBestBefore_);
    const char* color = !survival && deathInfected_ ? "FF0000" : "FF6600";
    const u32 bank = pm->localizationMenuBank();
    OBJ* texts = bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr;
    auto label = [texts](i32 rank) { return StringStruct::textOf(texts, 5, rank, 0); };

    auto colored = [color](const std::string& s) {
        return "<FONT COLOR=\"#" + std::string(color) + "\" >" + s + "</FONT>";
    };

    auto numbered = [&colored](const std::string& label, u32 value) {
        return colored(label) + "   <FONT COLOR=\"#FFFFFF\" >" + std::to_string(value) + "</FONT>";
    };

    const i32 kind = survival ? 0 : deathInfected_ ? 1 : 2;
    const std::string title = colored(label(kind == 0 ? 0x8C : kind == 1 ? 0x8A : 0x8B));
    std::string subtitle = label(kind == 0 ? 0x93 : kind == 1 ? 0x8D : 0x8E);

    if (kind != 2) {
        // 0x102FDC20 formats the localized string with 0x102DA810's name.
        const size_t format = subtitle.find("%ls");
        if (format != std::string::npos) subtitle.replace(format, 3, pm->survivorName(slot->dna()));
    }

    const u32 seconds = u32(slot->playTime);
    char clock[24];
    std::snprintf(clock, sizeof(clock), "%02u:%02u:%02u", seconds / 3600, (seconds / 60) % 60, seconds % 60);
    std::array<std::string, 9> args{"1",
                                    title,
                                    subtitle,
                                    numbered(label(0x90), slot->kills),
                                    colored(label(0x8F)) + "   <FONT COLOR=\"#FFFFFF\" >" + clock + "</FONT>",
                                    numbered(label(0x91), score),
                                    numbered(label(0x92), best),
                                    record ? label(0x94) : std::string{},
                                    continueShown ? label(0x95) : std::string{}};
    std::array<const char*, 9> argv{};

    for (size_t i = 0; i < argv.size(); ++i) argv[i] = args[i].c_str();
    g_FIRe_FIRe_Interface->eventCall(8, "displayDeadCampaignScreenEvent", u16(argv.size()), argv.data());
}

void GameFlow::deathExit() {
    // 0x1019EE40: (the AI manager's +0x90 vt+0x48: [I] not mirrored) outside multiplayer the menus'
    // hide (GF+0xCC, 0x101A6A40: the death screen off); except in modes 1, 2 and 4 black at once (the
    // SFX manager's fade {2, 0, black, ...}: [I] its SMX ID isn't written, the stack's: none taken,
    // T166); the GamePad's jamming off (displayJammingEvent "0" to FIRe player 7)
    if (!(flags_ & kFlagMultiplayer)) mainMenu_.hideEverything();
    if (mode_ != 2 && mode_ != 4 && mode_ != 1)
        if (SFXManager* sfx = SFXManager::instance()) sfx->fade({2, 0.0f, 0, -1});
    if (g_FIRe_FIRe_Interface) {
        const char* jamming[] = {"0"};
        g_FIRe_FIRe_Interface->eventCall(7, "displayJammingEvent", 1, jamming);
    }

    note("death: GamePad jamming off");
}

void GameFlow::rebirthLoad() {
    // 0x101A0C70: mode 2, the rebirth state and map chosen at bookkeeping, event 9.
    const SaveManager& saves = Universe::instance()->saves();
    levelChange(saves.resumeWog(), saves.resumeMapId(), 2, true);
    // REBIRTH_Total.wog's ActivatorEvent starts its EVE through Test_PlayerRebirth
    // (0x1002E9A0 -> 0x10033A30) after the new state has loaded.
}

void GameFlow::deathUpdate(f32 dt) {
    // 0x1019E870: exactly over three seconds, then the recap once and the confirmation.
    deathTime_ += dt;
    if (!(deathTime_ > 3.0f) || !PlayerManager::instance() || !PlayerManager::instance()->actor()) return;
    if (!(rule_ & 0x40)) return;  // rules 2/3 wait for a scripted rebirth or load
    if (!(flags_ & 0x4000u)) {
        flags_ |= 0x4000u;
        if (SaveManager* saves = &Universe::instance()->saves()) saves->deathRecap();  // 0x101A3D30
        deathScreen(true);

        // 0x1019EA85: the music 2 (Mus_Gen_Screen_Scores_Lp.set with GameOver.smx), priority 5000,
        // 5000, at the zero vector (0x102BBA80 on the AI manager's +0x88)
        if (MusicManager* mm = MusicManager::instance()) mm->play(2, 5000, 5000, Gear::Vec3{});
    }

    if (!confirmPressed()) return;
    const SaveManager& saves = Universe::instance()->saves();
    if (saves.survivorMode())
        post(0x1B);  // credits, 5
    else if (rule_ & 1)
        rebirthLoad();
    else
        post(0x14);  // back to the front end
}

// The game flow's state 0x16 (0x1019D010 / 0x1019D060 / 0x1019CFE0): the developer pause that
// rabbids::BasicGlobal's pause menu (Rabbids/UserInterface/Menus/Developer) runs in. Its transitions are
// (play 0x14 or pause 0x15, event 0xE) -> 0x16, (0x16, 0x13) -> 0x14 and (0x16, 0x14) -> 0x1E.
// Nothing in the shipped DLL posts event 0xE; ZD_DEBUG=menu does, from the window's F10.
bool GameFlow::debugMenuOpen() {
    if (!currentIs(kPlay) && !currentIs(kPause)) return false;
    post(0xE);
    return true;
}

void GameFlow::debugPauseEnter() {
    // 0x1019D010: GF+0x84 |= 0x10 (paused), +0xF5 = 0; BasicGlobal's +0x4C = 1 and its pause menu shown
    // for player 0 (0x10123B10); the world paused (WOR_PauseApply(0, 0, 1, 0))
    flagsSet(kFlagPaused, true);
    if (BasicGlobal* global = BasicGlobal::instance()) {
        global->pausedSet(true);
        global->menus().open();
    }

    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
}

void GameFlow::debugPauseExit() {
    // 0x1019D060: GF+0x84 &= ~0x10, +0xF5 = 1, the world unpaused (WOR_UnPauseApply(0, 0, 0, 0)), the
    // menu's overlay closed (0x101A6A40: [I] nothing here), BasicGlobal's +0x4C = 0, the pause menu
    // hidden (0x10123BA0) and the Debug and Cheat menus told to stop (0x10124240)
    flagsSet(kFlagPaused, false);
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
    if (BasicGlobal* global = BasicGlobal::instance()) {
        global->pausedSet(false);
        global->menus().close();
    }
}

void GameFlow::debugPauseUpdate() {
    // 0x1019CFE0: a pad's Start (0x101A13A0(0x200): a pad that exists and is in use, just pressed)
    // posts event 0x13, back to play (the window's F10 is the same press, [I])
    if (DebugInput::pressed(DebugInput::kStart)) {
        post(0x13);
        return;
    }

    if (!g_io_Interface) return;
    for (i32 pad = 0; pad < 7; ++pad)
        if (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
            g_io_Interface->padJustPressed(pad, 0x200)) {
            post(0x13);
            return;
        }
}

void GameFlow::debugRestart() {
    // 0x10123C00: GF+0xD8 = 0 and +0xD9 = 1 (a word 0x100), then WOR_Reinit
    loadFlagD8_ = false;
    loadFlagD9_ = true;
    g_AIFunctionTable->WOR_Reinit();
}

void GameFlow::rebirthRuleSet(i32 rule) {
    // 0x102439D0 -> 0x101A0BA0. Survival keeps its rule; unknown numbers leave it alone.
    const Universe* universe = Universe::instance();
    if (universe && universe->saves().survivorMode()) return;
    switch (rule) {
        case 1:
            rule_ = 0x75;
            break;
        case 2:
            rule_ = 0xA3;
            break;
        case 3:
            rule_ = 0x2F;
            break;
        case 4:
            rule_ = 0x4F;
            break;
        default:
            break;
    }
}

void GameFlow::rebirthOverrideSet(i32 mapId, const KeyByMission& states) {
    // 0x101A0BD0 copies the KeyByMission to +0xBC, then its EnumRef to +0xB4.
    rebirthStates_ = states;
    rebirthMapId_ = mapId;
}

void GameFlow::deathTriggersSet(std::vector<ai::Trigger> triggers) {
    // 0x101A0B70: Survival keeps its existing death triggers.
    const Universe* universe = Universe::instance();
    if (universe && universe->saves().survivorMode()) return;
    deathTriggers_ = std::move(triggers);
}

void GameFlow::specificRebirthCancel() {
    // 0x1019CB80 always clears the map/state override; 0x1019CB20 only resets the rule/triggers
    // outside Survival. The inventory calls this when the confiscated backpack is recovered.
    rebirthStates_ = {};
    rebirthMapId_ = 0;
    const Universe* universe = Universe::instance();
    if (universe && universe->saves().survivorMode()) return;
    rule_ = 0x6F;
    deathTriggers_.clear();
}

}  // namespace Rabbids
