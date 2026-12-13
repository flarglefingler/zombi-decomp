// PlayerSession (the session's kits and level objects): the kit banks the gamecode asks for, the kit worlds' objects,
// the zombies' kits, the level's MOTION bodies and the navigation. What the host takes in besides the level's own
// worlds: kitBanksLoad takes the voice kit's sound banks; kitLoad takes in the persistent kit objects the exe has from
// the boot (the managers, the GamePad's applications, the effects' template worlds, the player's puppet kits) and then
// the level's objects; zombieKitsLoad takes in the zombies' kit managers; setLevelMotion makes the level's MOTION
// entities (the static ones; the props wait for startSession); loadNavigation loads the NAV modifiers of the level's
// worlds; findStart finds a named start object's matrix. Specs: docs/player.md, docs/engine.md (Direct starts),
// docs/gameplay/zombies.md (2.2, 3.2, 7.7), docs/deviations.md (T10, T22, T42).
//
// Was: player_session.cpp (the kit and level-object half)

#include "Tools/Play/PlayerSession.h"
#include "Tools/Play/PlayerSessionFiles.h"

#include <cctype>
#include <chrono>
#include <initializer_list>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>
#include "AiNative/AiNativeModifier.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Perf.h"  // not used here; its inline sample tables' initialiser stays in this unit's object code
#include "Math/Matrices.h"
#include "NavigationModifier/NavModifier.h"
#include "Objects/GameObject.h"
#include "Objects/Object.h"
#include "World/World.h"
#include "World/WorldGroup.h"

namespace Host::Tools {

namespace {

// The door minigames' applications of _kit_PC_weapons, which the DRC manager lists (docs/gameplay/inventory.md 9.4):
// the lockpick (application 17) and the keypad (application 29)
constexpr u32 kLockpickApplication = 0x2CD00BF1u;
constexpr u32 kKeypadApplication = 0x6E0004DCu;

// The backpack's carousel's other applications of group 1, in the order the comment in kitLoad names them: the mission
// recap (21), the identity card (22), the weapons' levels (23), the notebook (25), the game manual (32). [I] The keys
// pair with the names by that order
constexpr u32 kMissionRecapApplication = 0x2CD011FCu;
constexpr u32 kCharacterIdApplication = 0x330059CEu;
constexpr u32 kWeaponLevelApplication = 0x330059B5u;
constexpr u32 kNotebookApplication = 0x330059CBu;
constexpr u32 kGameManualApplication = 0x6E001BB5u;

// CinePj_Survivor.obj of _kit_PC_character.wor (A6D02886), not the bunker doctor's file of the same name:
// 0x102DD1E0 / 0x102D9470 copies the chosen third-person puppet into it
constexpr u32 kSurvivorCinematicObject = 0xA6D02886;

// How many kinds a taken-in level object is counted by (PlayerSession::LevelTake::Kind: the gamecode objects, the
// zones, the events' components and the props)
constexpr size_t kLevelTakeKindCount = 4;

// The request's kits: the character's, then the voice's (0x1019DB90), then the others (co-op: the other players')
constexpr u32 kOwnVoiceKitIndex = 1;

// ZD_LOAD_PROFILE logs a MOTION load only when it took at least this long (milliseconds)
constexpr double kLoadProfileMinimumMs = 5.0;

}  // namespace

void PlayerSession::kitBanksLoad(const u32* kits, u32 count) {
    const LyN::BigFile::Library& library = objects_.library();

    // 0x1019DB90 requests the character and voice groups with the level state.
    // 0x610F30 / 0x60F430 retain the complete request; 0x6137F0 loads every
    // group. Its templates must therefore pass the same 0x6DAB30 lookup as
    // the state's objects, even when only the voice bank needs a live instance.
    std::unordered_set<u32> held;
    std::set<u32> requested;
    std::set<u32> ownVoice;  // (ours, co-op: the banks of the session's own voice kit, the request's second)
    for (u32 i = 0; i < count; i++) {
        const auto objects = LyN::World::loadedObjects(library, kits[i], false);
        held.insert(objects.begin(), objects.end());

        for (u32 worldKey : LyN::World::worldsToLoad(library, kits[i])) {
            const auto bytes = library.read(worldKey);
            if (!bytes) continue;

            try {
                const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(*bytes));
                for (u32 objectKey : world.objectKeys) {
                    if (!LyN::AiNative::findComponent(library, objectKey, "rabbids::SoundBankObject")) continue;
                    requested.insert(objectKey);
                    if (i == kOwnVoiceKitIndex) ownVoice.insert(objectKey);
                }
            } catch (const std::exception& error) {
                LOG_WARN("player: kit %08X: %s", kits[i], error.what());
            }
        }
    }

    objects_.loadedKitObjectsSet(std::move(held));

    // 0x610FD0 drops the previous session's kit worlds when the next load no
    // longer names them. Keeping their SoundBankObject instances through
    // WOR_Reinit made each old init overwrite CharactersCyclingManager+0xF4
    // in insertion order, so a reborn policeman could inherit the woman's bank.
    for (u32 old : kitBanks_) {
        if (requested.count(old)) continue;
        if (LyN::Objects::GameObject* bank = objects_.kitObject(old)) objects_.unload(*bank);
    }

    kitBanks_ = requested;
    // Each bank's init makes it the characters manager's (CharactersCyclingManager+0xF4, the voice the survivor's puppets copy): ours (co-op),
    // the other players' voice kits come with the request too, so the own voice kit's bank goes last and is the one kept. With one
    // voice kit (single player) the order is the set's, as it was
    std::vector<u32> order;
    for (u32 key : requested)
        if (!ownVoice.count(key)) order.push_back(key);
    for (u32 key : requested)
        if (ownVoice.count(key)) order.push_back(key);
    for (u32 key : order) {
        if (LyN::Objects::GameObject* bank = objects_.kitObject(key)) {
            bank->reinit();
        } else if (!objects_.load(key)) {
            LOG_WARN("player: the voice kit's bank %08X can't be loaded", key);
        } else {
            LOG_INFO("player: the voice kit's bank %s taken in", library.nameOf(key).c_str());
        }
    }
}

// Only inspect files while the front end is running. Object creation must
// still happen in kitLoad, in kit order, after the menu's WOR_Reinit.
PlayerSession::KitIndex PlayerSession::indexKit(const LyN::BigFile::Library& library) {
    KitIndex index;
    const char* playerKits[] = {"_kit_PC_Puppet_Casual.wor",    "_kit_PC_Puppet_BeefEater.wor",
                                "_kit_PC_Puppet_Butler.wor",    "_kit_PC_Puppet_Chav.wor",
                                "_kit_PC_Puppet_Cook.wor",      "_kit_PC_Puppet_Cop.wor",
                                "_kit_PC_Puppet_Military.wor",  "_kit_PC_Puppet_Rotten.wor",
                                "_kit_PC_Puppet_ScotGuard.wor", "_kit_PC_Puppet_Trader.wor"};

    for (const char* name : playerKits) {
        const u32 key = library.keyByName(name);
        if (!key) {
            LOG_WARN("player: no %s", name);
            continue;
        }
        try {
            const auto world = LyN::World::parse(key, LyN::Resource::Resource(readFile(library, key)));
            for (u32 objectKey : world.objectKeys) {
                try {
                    auto component = LyN::AiNative::findComponent(library, objectKey);
                    if (component && component->className == "rabbids::EnumObjectManager")
                        index.managers.push_back(objectKey);
                } catch (const std::exception&) {
                    continue;
                }
            }
        } catch (const std::exception& error) {
            LOG_WARN("player: %s: %s", name, error.what());
        }
    }

    for (u32 worldKey : LyN::World::kitWorlds(library)) {
        const LyN::World::World world =
            LyN::World::parse(worldKey, LyN::Resource::Resource(readFile(library, worldKey)));
        for (u32 key : world.objectKeys)
            if (LyN::AiNative::findComponent(library, key, "rabbids::ActivatorEvent")) index.events.push_back(key);
    }

    return index;
}

void PlayerSession::prepareKitIndex() {
    if (kitLoaded_ || kitIndex_.valid()) return;
    kitIndex_ = std::async(std::launch::async, [library = &objects_.library()] {
        Gear::setThreadQos(Gear::ThreadQos::UserInitiated);
        return indexKit(*library);
    });
}

// kitLoad is the original's own list of loads in its order (the managers before the objects that register with them),
// each "take the kit object by name, warn when it is missing". It stays one function: its steps use the session's
// private members, and a step cut out of the class would need the header, which this rewrite leaves as it is.
void PlayerSession::kitLoad(bool defaultBank) {
    if (kitLoaded_) return;
    const LyN::BigFile::Library& library = objects_.library();

    // The outgame WOG already took in several persistent kit objects.  The
    // direct-start tool path has none.  Both paths must hand gamecode the
    // same single instance for each kit key (0x610FD0 / 0x6311A0).
    const auto loadKitObject = [this](u32 key) -> LyN::Objects::GameObject* {
        if (LyN::Objects::GameObject* existing = objects_.kitObject(key)) return existing;
        return objects_.load(key);
    };

    // The kit world _kit_interne's own AI modifier, rabbids::AIManager (the managers' block,
    // which runs the interactive objects' manager before the objects), [I] that world's
    // modifiers alone (its objects: the managers below), then the level state's worlds' own
    // (rabbids::MapOverwriter...), in the state's order; their instances made now, their init
    // after the objects' (worldModifiersInit below)
    const u32 interne = requireKey(library, "_kit_interne.wor");
    if (objects_.loadWorldModifiers(interne, false) == 0) LOG_WARN("player: no AI manager");

    // The kit worlds' render-parameter blocks (_kit_RDP's FadeBlack, FadeWhite, the cinematics'
    // border, _kit_PC_character's, _kit_PC_weapons' scopes), worlds of MAP_kit, loaded from the boot
    // in the exe. [I] Here with the session's kit, their other own modifiers left out (T10)
    for (u32 worldKey : LyN::World::kitWorlds(library))
        if (worldKey != interne) objects_.loadWorldModifiers(worldKey, false, true);
    for (u32 worldKey : stateWorlds_) objects_.loadWorldModifiers(worldKey, false);

    const u32 cycling = requireKey(library, "MNG_CharactersCycling.obj");
    const u32 manager = requireKey(library, "Mng_Player.obj");
    if (!loadKitObject(cycling) || !loadKitObject(manager)) throw Gear::LoadError("the kit's managers can't be loaded");

    // The views manager (Mng_Viewport.obj, in _kit_fixe, [I] by name): the views' cameras and
    // displays, which the player's camera slots lay out (0x1019A7C0 -> 0x102DF440)
    if (!loadKitObject(requireKey(library, "Mng_Viewport.obj"))) LOG_WARN("player: no views manager");

    // (Not when a front-end session's commit takes the kit in: the flow names the session's
    // voice kit right after, kitBanksLoad, and that bank's init is the characters manager's)
    if (defaultBank) {
        const u32 bank = requireKey(library, "PC_SoundBank_Male_01.obj");
        if (!loadKitObject(bank)) LOG_WARN("player: no sound bank object");
        kitBanks_.insert(bank);
    }

    // The game materials' manager (Mng_GMat.obj, in the kit world _kit_interne, [I] by name),
    // whose ground ray the footsteps and landings read the surface with
    if (!loadKitObject(requireKey(library, "Mng_GMat.obj"))) LOG_WARN("player: no game materials' manager");

    // The interactive objects' manager (Mng_InteractiveObjects.obj, in _kit_interne, [I] by
    // name), which the crouch areas and obstacles register with at their init: before them
    if (!loadKitObject(requireKey(library, "Mng_InteractiveObjects.obj")))
        LOG_WARN("player: no interactive objects' manager");

    // _kit_interne's WeatherManager (0x102BB210): the MapOverwriter and sequencers
    // address this instance by the Mng_Weather object key.
    if (!loadKitObject(requireKey(library, "Mng_Weather.obj"))) LOG_WARN("player: no weather manager");

    // The sound manager (Mng_Sound.obj, in _kit_interne, [I] by name), which the level's sound
    // field objects (rabbids::SoundAreaForManager) give their fields to at their init
    if (!loadKitObject(requireKey(library, "Mng_Sound.obj"))) LOG_WARN("player: no sound manager");

    // The music manager (Mng_Music.obj, in _kit_interne, [I] by name), whose SNL modifier is the
    // music (Sound/SnlModifier.h), and the kit's own music player, SND_Music_AllMap.obj (the
    // silence, music 0 at priority 1, asked for once each world's reinit)
    if (!loadKitObject(requireKey(library, "Mng_Music.obj"))) LOG_WARN("player: no music manager");
    if (!loadKitObject(requireKey(library, "SND_Music_AllMap.obj"))) LOG_WARN("player: no kit music player");

    // The dialogues' ducking (SND_Dialog_Ducking.obj, in _kit_interne, [I] by name): a sound kit of play mode 7
    // whose player (the sound world steps it at its object's turn) plays the snapshot SMX_DIALOG_Ducking while
    // any set instance plays on the dialogue bus (docs/formats/sound.md, Sound kits)
    if (!loadKitObject(requireKey(library, "SND_Dialog_Ducking.obj"))) LOG_WARN("player: no dialogue ducking kit");

    // The weapon-upgrade jingle (SND_UpgradeWeapon.obj, in _kit_interne, [I] by name: a sound kit of play mode 6, which
    // plays when its object is switched on) and its sequencer, which switches it on for each upgrade item the
    // inventory gets (SND_Seq_ActivateUpgradeWeapon.obj, six sequences testing items 451 .. 456)
    if (!loadKitObject(requireKey(library, "SND_UpgradeWeapon.obj"))) LOG_WARN("player: no weapon upgrade jingle");
    if (!loadKitObject(requireKey(library, "SND_Seq_ActivateUpgradeWeapon.obj")))
        LOG_WARN("player: no weapon upgrade sequencer");

    // The SFX manager (Mng_SFX.obj, in _kit_interne, [I] by name): the impacts' effects on the
    // environment (docs/gameplay/gore.md 6.2)
    if (!loadKitObject(requireKey(library, "Mng_SFX.obj"))) LOG_WARN("player: no SFX manager");

    // The entity manager (Mng_Entity.obj, in _kit_interne, [I] by name), which the doors'
    // and the zombies' spawns go through, and the enemy manager (Mng_Enemy.obj), which the
    // zombies register with: before the level's objects
    if (!loadKitObject(requireKey(library, "Mng_Entity.obj"))) LOG_WARN("player: no entity manager");
    if (!loadKitObject(requireKey(library, "Mng_Enemy.obj"))) LOG_WARN("player: no enemy manager");

    // The interest manager (Mng_Interest.obj), the stimuli the zombies perceive
    if (!loadKitObject(requireKey(library, "Mng_Interest.obj"))) LOG_WARN("player: no interest manager");

    // The aiming help manager (Mng_AimingHelp.obj, in _kit_interne, [I] by name): the aim assist's list of
    // targets, which the zombies' bodies' AimingHelpers list themselves with as they initialise
    if (!loadKitObject(requireKey(library, "Mng_AimingHelp.obj"))) LOG_WARN("player: no aiming help manager");

    // The items' drop manager (MNG_ItemsDrop.obj, in _kit_interne, [I] by name), which the zombies
    // register with at their start (docs/gameplay/loot.md 6.1)
    if (!loadKitObject(requireKey(library, "MNG_ItemsDrop.obj"))) LOG_WARN("player: no items' drop manager");

    // The resources manager (Mng_Ressources.obj, in _kit_interne, [I] by name), which the CCTV hubs
    // and the resource spawners register with (docs/gameplay/loot.md 8)
    if (!loadKitObject(requireKey(library, "Mng_Ressources.obj"))) LOG_WARN("player: no resources manager");

    // (The Safe House chest, GPE_SafeChest_BaseNew.obj, whose loot container the resources
    // manager's lost weapons' deal needs, 0x102C3F60, is a member of _kit_interne's prefab group
    // PFB_GPE_SafeChest_New.igr: the level's scene places the kit's groups, k3d::buildScene, and
    // the level's walk below takes it in with its collision and MOTION)
    // The score manager (Mng_Score.obj, in _kit_interne, [I] by name): the AI manager's +0x64,
    // the Prepper's remark a second after the player's death
    if (!loadKitObject(requireKey(library, "Mng_Score.obj"))) LOG_WARN("player: no score manager");

    // The game manager (Mng_Game.obj, in _kit_interne, [I] by name), whose attach makes the
    // HUD, and FIRe's (FireGlobalMng.obj, in _kit_fixe), the movies' fscommand2 listener
    if (!loadKitObject(requireKey(library, "Mng_Game.obj"))) LOG_WARN("player: no game manager");
    if (!loadKitObject(requireKey(library, "FireGlobalMng.obj"))) LOG_WARN("player: no FIRe manager object");

    // _kit_fixe's BasicGlobal selects its m_Fonts for STR on reset
    // (0x1018DF00). [I, T10] Direct-start tools load the kit object by name.
    if (!loadKitObject(requireKey(library, "_global.obj"))) LOG_WARN("player: no basic global object");

    // The mission manager (Mng_Mission.obj, in _kit_interne, [I] by name), after the game manager
    // whose HUD its reset and init send the recap's reset to
    if (!loadKitObject(requireKey(library, "Mng_Mission.obj"))) LOG_WARN("player: no mission manager");

    // The dialogue manager (Mng_Dialog.obj, in _kit_fixe, [I] by name), whose voice the levels'
    // dialogues play (docs/gameplay/flow/dialogues.md)
    if (!loadKitObject(requireKey(library, "Mng_Dialog.obj"))) LOG_WARN("player: no dialogue manager");

    // The tutorials' manager (Mng_Tutorial.obj, in _kit_fixe, [I] by name), whose window the scripts
    // show (docs/gameplay/flow/tutorials.md)
    if (!loadKitObject(requireKey(library, "Mng_Tutorial.obj"))) LOG_WARN("player: no tutorial manager");

    // The GamePad's applications' manager (Mng_DRC.obj, in _kit_interne, [I] by name) and the
    // applications the inventory needs, the inventory's (DRC_AppInventory.obj, listed in its
    // m_AvailableApplications; docs/gameplay/inventory.md 2.3, docs/deviations.md T71)
    if (!loadKitObject(requireKey(library, "Mng_DRC.obj"))) LOG_WARN("player: no DRC manager");
    if (!loadKitObject(requireKey(library, "DRC_AppInventory.obj"))) LOG_WARN("player: no inventory application");

    // and the scanner's (DRC_AppScanner.obj, application 18), whose lists name the loot log's
    // lines (docs/gameplay/inventory.md 8)
    if (!loadKitObject(requireKey(library, "DRC_AppScanner.obj"))) LOG_WARN("player: no scanner application");

    // Its m_scannerObject, the pad's model in the survivor's hand while scanning (behaviour 0x47),
    // with its children in the kit, the blue light's flares (VFX_BlueLight_Third(_Flare).obj, which
    // the scanner's look shows), and its m_BlueLight_Object (ScannerBlueLight.obj, a blue spot and
    // omni; docs/gameplay/scanner.md 3). [I] The kit world's hierarchy isn't made by the load by name:
    // the flares are put under the pad here, their files' transforms their locals
    LyN::Objects::GameObject* pad = loadKitObject(requireKey(library, "GPE_DRC.obj"));
    if (!pad) LOG_WARN("player: no scanner model");
    scannerPad_ = pad;
    for (const char* name : {"VFX_BlueLight_Third.obj", "VFX_BlueLight_Third_Flare.obj"}) {
        LyN::Objects::GameObject* flare = loadKitObject(requireKey(library, name));
        if (!flare || !pad) continue;

        flare->fatherSet(pad);
        flare->hierarchyLocal = flare->matrix;
        const Gear::Mat4 flareMatrix = LyN::Math::mul(flare->hierarchyLocal, pad->matrix);
        flare->matrixSetM44(&flareMatrix);
    }

    if (!loadKitObject(requireKey(library, "ScannerBlueLight.obj"))) LOG_WARN("player: no scanner blue light");

    // Application 19 and its camera are the two AI modifiers of A6D0260A in the
    // shipped kit; 0x102AB360 includes it in DRCManager's application table.
    if (!loadKitObject(requireKey(library, "DRC_AppMountedWeapon.obj")))
        LOG_WARN("player: no mounted weapon application");

    // DRC_AppSniper.obj (33004E28) holds APPAim in mode 1 and its display-1 CAM_BaseCamera;
    // the DRC manager lists it as application 7 (0x102AB360).
    if (!loadKitObject(requireKey(library, "DRC_AppSniper.obj"))) LOG_WARN("player: no sniper application");

    // Its m_Model_IronSight points to this rendered kit object (0x101D6100 / 0x101D74B0).
    if (!loadKitObject(requireKey(library, "WPN_Crossbow_IronSight_DRC.obj"))) LOG_WARN("player: no sniper iron sight");

    // The player camera's custom camera (CineCAM_mesh's m_CustomCam_Object, GPE_Camera.obj, in
    // _kit_PC_character): its skeleton and action kit the third person's mode 5 views from
    // (the backpack's kneel; docs/player.md, Camera). The kit world holds it, applied at the
    // origin; here it's taken into the world by its key ([I] as the kits' managers, T10)
    if (!loadKitObject(requireKey(library, "GPE_Camera.obj"))) LOG_WARN("player: no custom camera object");

    // _kit_PC_character.wor also carries the placed CinePj_Survivor.obj.
    // 0x102DD1E0 / 0x102D9470 copies the chosen third-person puppet into
    // this object before the first-survival and rebirth EVE tracks run.
    // Two files share this name. The manager's field selects the one in
    // _kit_PC_character.wor (A6D02886), not the bunker doctor's copy.
    if (!loadKitObject(kSurvivorCinematicObject)) LOG_WARN("player: no survivor cinematic object");

    // and the quest items' (DRC_AppQuestItems.obj, in _kit_PC_weapons, application 20), which
    // holds the quest items and the backpack (docs/gameplay/inventory.md 9.1)
    if (!loadKitObject(requireKey(library, "DRC_AppQuestItems.obj"))) LOG_WARN("player: no quest items application");

    // and the macro map's (DRC_APPMacromap.obj, in _kit_PC_weapons, application 24), whose methods
    // the scripts call (the new area's banner: docs/gameplay/flow/macro_map.md)
    if (!loadKitObject(requireKey(library, "DRC_APPMacromap.obj"))) LOG_WARN("player: no macro map application");

    // and the minimap's (DRC_AppMiniMap.obj, application 11), whose CAM_BaseCamera (its second AI,
    // DRC_AppMiniMap_0.reflx: display target 1, context 2) its on puts in the game player's camera
    // slot 1 (0x101EBEF0): the views manager's GamePad main view, which shows FIRe's GamePad players
    // over the TV while the GamePad's screen is on (docs/gameplay/inventory.md 9.4)
    if (!loadKitObject(requireKey(library, "DRC_AppMiniMap.obj"))) LOG_WARN("player: no minimap application");

    // and the slider's (DRC_AppSlider.obj, in _kit_interne, application 16), whose presence a key
    // card's use needs (docs/gpe/doors.md 11.1)
    if (!loadKitObject(requireKey(library, "DRC_AppSlider.obj"))) LOG_WARN("player: no slider application");

    // _kit_PC_weapons: the lockpick (17) and keypad (29), listed by the DRC manager.
    for (u32 key : {kLockpickApplication, kKeypadApplication})
        if (!loadKitObject(key)) LOG_WARN("player: no door minigame %08X", key);

    // and the mashing's (DRC_AppMashing.obj, application 30), which a barricade's removal opens
    // (docs/gpe/doors.md 11.1)
    if (!loadKitObject(requireKey(library, "DRC_AppMashing.obj"))) LOG_WARN("player: no mashing application");

    // and the workbench's (DRC_AppWorkbench.obj, in _kit_PC_weapons, application 26), which a
    // workbench's use opens (docs/gameplay/workbench.md 4)
    if (!loadKitObject(requireKey(library, "DRC_AppWorkbench.obj"))) LOG_WARN("player: no workbench application");

    // The same kit holds app 27, opened by the desk through the DRC manager (0x102AC640).
    if (!loadKitObject(requireKey(library, "DRC_AppCCTV.obj"))) LOG_WARN("player: no CCTV application");

    // and the backpack's carousel's other applications of group 1 (docs/gameplay/inventory.md 9.4,
    // The carousel), by the DRC manager's listed objects: the mission recap (DRC_AppMissionRecap.obj,
    // 21), the identity card (DRC_APPCharacterID.obj, 22), the weapons' levels
    // (DRC_AppWeaponLevel.obj, 23), the notebook (DRC_APPNotebook.obj, 25), the game manual
    // (DRC_APPGameManual.obj, 32)
    for (u32 key : {kMissionRecapApplication, kCharacterIdApplication, kWeaponLevelApplication, kNotebookApplication,
                    kGameManualApplication})
        if (!loadKitObject(key)) LOG_WARN("player: no GamePad application %08X", key);

    // The level manager (Mng_Level.obj, in _kit_interne, [I] by name): the player spawns the
    // MapOverwriters set and the game flow's start places the player at
    if (!loadKitObject(requireKey(library, "Mng_Level.obj"))) LOG_WARN("player: no level manager");

    // The AI director (AIDirector.obj, in _kit_interne, [I] by name): the AI manager's init runs its
    // start, which reseeds the seeded generator (Rabbids/Bunnies/Horde/AI_Horde.h, T87 (6))
    if (!loadKitObject(requireKey(library, "AIDirector.obj"))) LOG_WARN("player: no AI director");

    // _kit_interne's first-update dead-survivor spawner (0x10237C10). The host loads
    // individual kit objects here, so it must include this one as well.
    if (!loadKitObject(requireKey(library, "PlayerZombieSpawner.obj")))
        LOG_WARN("player: no previous-survivor spawner");

    // The script methods' objects (docs/gameplay/flow/scripts.md 2, [I] by name): Triggers.obj (in
    // _kit_fixe) and _kit_interne's Dominapse_TrigTest.obj and Dominapse_TrigExec.obj, whose AI
    // instances (sharedLib::TriggerTest, sharedLib::TriggerExec) the level scripts' triggers name
    for (const char* objectName : {"Triggers.obj", "Dominapse_TrigTest.obj", "Dominapse_TrigExec.obj"})
        if (!loadKitObject(requireKey(library, objectName))) LOG_WARN("player: no %s", objectName);

    // 0x1019DB90 requests the survivor's character kit and, when its record is on this map,
    // the previous survivor's kit. The offline host loads kit objects individually. Their
    // three EnumObjectManagers include the zombie body at family+3 (0x102DB3C0).
    const auto index = kitIndex_.valid() ? kitIndex_.get() : indexKit(library);
    for (u32 key : index.managers) objects_.load(key);

    // The effects' template worlds (docs/gameplay/gore.md 2): their objects the models the
    // gamecode copies (the footsteps' puffs, the blood, the impacts; [I] docs/deviations.md T42).
    // (A template that can't be read is logged.)
    for (const char* templateWorld : {"_kit_VFX_characters.wor", "_kit_VFX_weapons.wor"})
        objects_.loadTemplateWorld(requireKey(library, templateWorld));

    // M10_Labyrinth's Spawn_Bouh repositions this placed kit object
    // (OBJ_RejoinAndOrient, 0x6D0BA0), then applies and renders it.
    // The original boots its world through MAP_kit. [I, T10] Take in
    // the placement as well as the kit's templates.
    loadKitObject(requireKey(library, "VFX_Zombies_WaterRise.obj"));

    // MAP_kit's slot-0 groups include the persistent loading cinematics
    // (0x611920 / 0x613670). The flow's 0x1019D830 expects a live AI
    // instance for m_EllipseList, not an unloaded object model. The host
    // still loads kit classes separately [I, T10]; take every ActivatorEvent
    // from the actual kit membership, retaining its file's apply flags.
    for (u32 key : index.events) loadKitObject(key);

    // The level's objects, added first, then initialised by the walk (wor::Objects::levelLoadBegin:
    // the load step 0x60EF60's adds, then 0x601CF0), each at its turn of the scene's order
    // (levelTakes): the ones the gamecode runs, the zones without a gamecode instance (the
    // zombies' crawl zones, ID 14), the events, the props (setLevelMotion: MOTION bodies that
    // move, no gamecode instance)
    objects_.levelLoadBegin();
    size_t counts[kLevelTakeKindCount] = {};
    static const std::vector<LyN::K3D::SceneAiObject> kNone;
    for (const LevelTake& take : levelTakes(levelPlaced_ ? *levelPlaced_ : kNone, levelObjects_, levelZones_,
                                            levelEvents_, levelBodies_, nullptr))
        levelTake(take, counts);

    if (levelObjects_)
        LOG_INFO("player: %zu of the level's %zu objects with a gamecode instance run", counts[LevelTake::kGamecode],
                 levelObjects_->size());
    if (levelZones_)
        LOG_INFO("player: %zu of the level's %zu objects with a zone and no gamecode instance taken in",
                 counts[LevelTake::kZone], levelZones_->size());
    if (!levelBodies_.empty())
        LOG_INFO("player: %zu of the level's %zu objects with moving MOTION bodies and no gamecode instance taken in",
                 counts[LevelTake::kProp], levelBodies_.size());

    objects_.levelLoadEnd();
    kitGroupsIn_ = true;
    kitLoaded_ = true;
}

void PlayerSession::zombieKitsLoad(u32 state) {
    // The zombies' kits (docs/gameplay/zombies.md 2.2, 3.2, 7.7): of the worlds of the state's
    // `_kit_ZombiePuppet_<area>.wog`, the objects the characters manager takes registrations from (the
    // outfit families' EnumObjectManagers, the heads' and accessories' and their lists, the colours',
    // materials', skin sets' and textile sets' managers, and the infected skin association), which the
    // exe's loader makes with the state's worlds. [I] The managers only, by class: the kit worlds'
    // other objects are templates the loader finds by key (docs/deviations.md T10)
    const LyN::BigFile::Library& library = objects_.library();
    static const std::initializer_list<const char*> kManagerClasses = {
        "rabbids::EnumObjectManager",         "rabbids::EnumListEnumManager", "rabbids::EnumMtaManager",
        "rabbids::EnumColorManager",          "rabbids::EnumSkinSetManager",  "rabbids::EnumTextileSetManager",
        "rabbids::MaterialAssociationManager"};
    std::vector<u32> wanted;
    for (u32 worldKey : LyN::World::zombieKitWorlds(library, state)) {
        try {
            const LyN::World::World world =
                LyN::World::parse(worldKey, LyN::Resource::Resource(readFile(library, worldKey)));
            for (u32 key : world.objectKeys) {
                std::optional<LyN::AiNative::Component> component;
                try {
                    component = LyN::AiNative::findComponent(library, key);
                } catch (const std::exception&) {
                    continue;
                }

                if (!component) continue;
                for (const char* className : kManagerClasses)
                    if (component->className == className) wanted.push_back(key);
            }
        } catch (const std::exception& error) {
            LOG_WARN("player: zombie kit %s: %s", library.nameOf(worldKey).c_str(), error.what());
        }
    }

    const std::set<u32> wantedSet(wanted.begin(), wanted.end());
    for (u32 old : zombieKitObjects_) {
        if (wantedSet.count(old)) continue;
        if (LyN::Objects::GameObject* manager = objects_.kitObject(old)) objects_.unload(*manager);
    }

    size_t managers = 0;
    for (u32 key : wanted)
        if (zombieKitObjects_.count(key) || objects_.load(key)) managers++;

    zombieKitObjects_ = wantedSet;
    LOG_INFO("player: %zu of the zombies' kit managers (%s)", managers, library.nameOf(state).c_str());
}

void PlayerSession::setLevelMotion(const LyN::BigFile::Library& library,
                                   const std::vector<LyN::K3D::SceneMotionObject>& objects,
                                   const std::set<u32>* runOverride) {
    std::set<u32> builtRun;
    if (!runOverride) {
        if (levelObjects_)
            for (const LyN::K3D::SceneAiObject& levelObject : *levelObjects_) builtRun.insert(levelObject.objectKey);
        if (levelZones_)
            for (const LyN::K3D::SceneAiObject& levelZone : *levelZones_) builtRun.insert(levelZone.objectKey);
    }

    const std::set<u32>& run = runOverride ? *runOverride : builtRun;
    const bool profile = Gear::switchGet("ZD_LOAD_PROFILE") != nullptr;

    // The proxies' serials follow the world's object order (0x7C8150's turn), whichever the order of the makes below
    for (const LyN::K3D::SceneMotionObject& motionObject : objects)
        LyN::Motion::Modifier::levelOrderAdd(motionObject.objectKey);

    for (const LyN::K3D::SceneMotionObject& motionObject : objects) {
        if (run.count(motionObject.objectKey)) continue;

        try {
            const auto motionStart =
                profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            std::unique_ptr<LyN::Motion::Modifier> probe =
                LyN::Motion::Modifier::load(library, motionObject.mtnKey, motionObject.objectKey);

            if (profile) {
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - motionStart).count();
                if (ms >= kLoadProfileMinimumMs)
                    Gear::traceWrite(Gear::Channel::LoadProfile, "ZD_LOAD_PROFILE MOTION parse %08X: %.1f ms\n",
                                     motionObject.mtnKey, ms);
            }

            bool allStatic = !probe->file().bodies.empty();
            for (const LyN::Motion::Body& body : probe->file().bodies)
                if (body.type != LyN::Motion::Body::kStatic) allStatic = false;

            if (!allStatic) {
                // A prop: its object taken in by startSession (as the scene placed it), once
                if (probe->file().bodies.empty()) continue;

                bool kept = false;
                for (const LyN::K3D::SceneAiObject& levelBody : levelBodies_)
                    kept = kept || levelBody.objectKey == motionObject.objectKey;
                if (kept) continue;

                LyN::K3D::SceneAiObject prop;
                prop.objectKey = motionObject.objectKey;
                prop.transform = motionObject.transform;
                prop.worldKey = motionObject.worldKey;
                if (levelPlaced_) {
                    for (const LyN::K3D::SceneAiObject& placedObject : *levelPlaced_) {
                        if (placedObject.objectKey != motionObject.objectKey) continue;
                        prop = placedObject;
                        break;
                    }
                }

                levelBodies_.push_back(prop);

                continue;
            }

            const auto levelStart =
                profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            auto placed = LyN::Motion::Modifier::level(library, motionObject.mtnKey, motionObject.objectKey,
                                                       motionObject.transform);

            // 0x741160: object-less static placements carry the same initial apply state
            // as the object that would own the modifier (T22).
            placed->applyChanged(motionObject.applied, false);
            levelMotion_.push_back(std::move(placed));
            if (profile) {
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - levelStart).count();
                if (ms >= kLoadProfileMinimumMs)
                    Gear::traceWrite(Gear::Channel::LoadProfile, "ZD_LOAD_PROFILE MOTION entity %08X: %.1f ms\n",
                                     motionObject.mtnKey, ms);
            }

            levelMotionWorlds_.push_back(motionObject.worldKey);
        } catch (const Gear::LoadError& error) {
            LOG_WARN("motion: %08X of %s: %s", motionObject.mtnKey, library.nameOf(motionObject.objectKey).c_str(),
                     error.what());
        }
    }
}

void PlayerSession::loadNavigation(const std::vector<u32>& worldKeys) {
    const LyN::BigFile::Library& library = objects_.library();
    for (u32 worldKey : worldKeys) {
        for (auto& modifier : LyN::NavigationModifier::Modifier::loadWorld(library, worldKey, navEditor_, true)) {
            navModifiers_.push_back(std::move(modifier));
            navWorlds_.push_back(worldKey);
        }
    }
}

std::optional<Gear::Mat4> PlayerSession::findStart(const LyN::BigFile::Library& library,
                                                   const std::vector<u32>& worldKeys, std::string_view name) {
    auto lower = [](std::string text) {
        for (char& letter : text) letter = char(std::tolower(u8(letter)));
        return text;
    };

    const std::string want = lower(std::string(name)) + ".obj";
    for (u32 worldKey : worldKeys) {
        try {
            const LyN::World::World world =
                LyN::World::parse(worldKey, LyN::Resource::Resource(readFile(library, worldKey)));
            for (u32 key : world.objectKeys) {
                if (lower(library.nameOf(key)) != want) continue;

                const LyN::Objects::Object object =
                    LyN::Objects::parse(LyN::Resource::Resource(readFile(library, key)));
                Gear::Mat4 matrix = object.transform.matrix();

                if (object.fatherKey) {
                    // (a child's transform is relative to its father's: the scene's rule)
                    const LyN::Objects::Object father =
                        LyN::Objects::parse(LyN::Resource::Resource(readFile(library, object.fatherKey)));
                    matrix = father.transform.matrix() * matrix;
                }

                LOG_INFO("player start: %s in %s", library.nameOf(key).c_str(), library.nameOf(worldKey).c_str());
                return matrix;
            }
        } catch (const std::exception& error) {
            LOG_WARN("player start: world %08X: %s", worldKey, error.what());
        }
    }

    return std::nullopt;
}

}  // namespace Host::Tools
