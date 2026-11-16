#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"

#include "Rabbids/Flow/universe.h"
#include "Rabbids/Managers/ai_director.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/achievement_manager.h"
#include "Rabbids/Managers/enemy_manager.h"
#include "Rabbids/Managers/entity_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/weather_manager.h"
#include "Rabbids/Audio/Music/MusicManager.h"
#include "Rabbids/Player/pad_rumble.h"
#include "Rabbids/Audio/Sound/sound_manager.h"
#include "Rabbids/Effects/sfx_manager.h"

namespace rabbids {

namespace {
AIManager* g_aiManager = nullptr;  // DAT_1038D7B4
}

AIManager::AIManager(const reflx::View&) {
    // 0x10284B80 (its reflected fields aren't read: nothing here uses them)
    g_aiManager = this;
}

AIManager::~AIManager() {
    if (g_aiManager == this) g_aiManager = nullptr;
}

AIManager* AIManager::instance() { return g_aiManager; }

void AIManager::reset() {
    // 0x10285070: the universe's (DAT_10379E8C) 0x1018F7E0
    if (Universe* u = Universe::instance()) u->managerReset();
}

void AIManager::init() {
    // 0x10284DB0: the managers' vt+0x48, in the DLL's order (ai_manager.h): the game manager's (+0x44,
    // 0x10289080: its lists emptied, the shortcuts restored), the SFX manager's (+0x4C, 0x1028E7F0:
    // the fades), the AI director's (+0x60, 0x1029F3C0: the seeded generator's reseed) and the DRC
    // manager's (+0x5C, 0x102AB360); the others' run at their own init or reset, or change nothing
    // the port holds
    if (game_) game_->worldInit();
    if (sfx_) sfx_->managerReset();
    if (director_) director_->directorStart();
    if (drc_) drc_->appsInit();
    if (achievements_) achievements_->worldInit();
    if (aimingHelp_) aimingHelp_->managerReset();  // +0x78, 0x102B4660: its list emptied
    PadRumble::reset();  // +0x90, 0x102BE470 (the last of the ones that hold state here, after the music's)
}

void AIManager::update(f32 dt) {
    // 0x10284E80
    updates_++;
    if (entities_) entities_->managerUpdate(dt);  // +0x58
    if (game_) game_->managerUpdate(dt);          // +0x44
    if (enemies_) enemies_->managerUpdate(dt);    // +0x54 (0x10292D70)
    if (interest_) interest_->managerUpdate(dt);  // +0x50 (0x10296070)
    if (sound_) sound_->managerUpdate(dt);  // +0x40 (after 0x1029FF80)
    if (drc_) drc_->managerUpdate(dt);      // +0x5C (0x102ACE00)
    if (achievements_) achievements_->managerUpdate(dt);  // +0x6C
    if (interactiveObjects_) interactiveObjects_->managerUpdate(dt);
    if (weather_) weather_->managerUpdate(dt);  // +0x84, 0x102B9220
    if (music_) music_->managerUpdate(dt);      // +0x88, 0x102BBB50
    PadRumble::update(dt);               // +0x90, 0x102BE720 (T64 (3): it ran from the player's input before)
}

}  // namespace rabbids
