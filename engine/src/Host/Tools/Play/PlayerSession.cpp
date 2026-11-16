#include "Tools/Play/PlayerSession.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <unordered_map>

#include "Camera/View.h"
#include "CollisionObject/COB.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Core/Perf.h"
#include "MotionLibrary/Entity.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_world.h"
#include "AiNative/Instance.h"
#include "Dynamics/DynamicsModifier.h"
#include "FIRe/manager.h"
#include "FIRe/manager_file.h"
#include "Input/Input.h"
#include "FIRe/FIRePlayer.h"
#include "Math/matrix.h"
#include "NavigationModifier/Nmob/modifier.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectNatives.h"
#include "Objects/Object.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SoundNatives.h"
#include "Sound/SoundWorld.h"
#include "Time/Time.h"
#include "World/WorldNatives.h"
#include "Strings/StringSystem.h"
#include "World/WorldGroup.h"
#include "World/World.h"
#include "Zones/ZoneModifier.h"
#include "Zones/ZoneWorld.h"
#include "Rabbids/Reflection/Reflection.h"
#include <chrono>
#include <thread>

namespace Host::Tools {

void PlayerSession::setDeterministicRun(bool on) {
    deterministicSaveJobs_ = on;
    LyN::NavigationModifier::nmobClockStepped(on);
}

void PlayerSession::setSoundWorld(LyN::Sound::SoundWorld* world) {
    snf_.setWorld(world);
    if (world) world->setObjects(&objects_);
}

namespace {

std::vector<u8> readFile(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    return std::move(*bytes);
}

u32 requireKey(const LyN::BigFile::Library& library, const char* name) {
    const u32 key = library.keyByName(name);
    if (!key) throw Gear::LoadError(Gear::format("no %s in the archives", name));
    return key;
}

const LyN::Objects::GameObject* gameObject(OBJ* o) { return o ? LyN::Objects::GameObject::from(o) : nullptr; }

}  // namespace

PlayerSession::PlayerSession(const LyN::BigFile::Library& library, LyN::CollisionObject::World* collision,
                             bool fireEngineClock)
    : objects_(library, classes_), texts_(library), engine_(objects_, callbacks_) {
    LyN::Motion::Physics::setInstance(&motion_);  // DAT_00D327E8, which the MTN modifiers make their entities in
    motion_.queries = &physics_;  // the manager is also physics::Interface in the exe
    motion_.sound = &slibAi_;     // DAT_00DF81FC: MOTION's contact sounds
    objects_.setCollision(collision);
    objects_.setUserManager(&users_);
    objects_.setWorldCallbacks(&callbacks_);
    physics_.setObjects(&objects_);
    loading_.setSwap([this](u32 state) { return levelSwap(state); });  // the loader's commit
    loading_.setKits([this](const u32* kits, u32 count) {
        sessionKitsAsked_ = true;
        kitBanksLoad(kits, count);
    });

    // A request for another state once one is loaded (the outgame's, at the boot): a session's (the
    // game flow's loading enter preloads it, 0x1019E040), whose kit the host takes in after that frame
    loading_.setRequested([this](u32 state) {
        if (state_ && state != state_) sessionStateAsked_ = true;
    });

    // headless loader check; live viewer enables it directly
    if (Gear::switchGet("ZD_ASYNC_LOADING")) enableAsyncLoading();
    registry_.add("ai::EngineInterface", static_cast<ai::EngineInterface*>(&engine_));
    registry_.add("io::Interface", static_cast<io::Interface*>(&pads_));
    registry_.add("physics::Interface", static_cast<physics::Interface*>(&physics_));
    registry_.add("reflx::ClassRegistratorInterface", static_cast<reflx::ClassRegistratorInterface*>(&classes_));
    registry_.add("reflx::IdentifiableServicesInterface",
                  static_cast<reflx::IdentifiableServicesInterface*>(&identifiableServices_));
    registry_.add("LyNUserManagerInterface", static_cast<LyNUserManagerInterface*>(&users_));
    registry_.add("slib::ai", static_cast<slib::ai*>(&slibAi_));
    registry_.add("snk::Interface", static_cast<snk::Interface*>(&snk_));
    registry_.add("snf::Interface", static_cast<snf::Interface*>(&snf_));
    registry_.add("snl::Interface", static_cast<snl::Interface*>(&snl_));  // 0x607F40: the music's
    registry_.add("TeXTs::DialogSDK", static_cast<TeXTs::DialogSDK*>(&texts_));
    registry_.add("navigation::Interface", static_cast<navigation::Interface*>(&navigation_));
    registry_.add("loading::Interface", static_cast<loading::Interface*>(&loading_));
    registry_.add("lynutils::DisplayInterface", static_cast<lynutils::DisplayInterface*>(&displays_));
    registry_.add("savegame::SaveInterface", static_cast<savegame::SaveInterface*>(&saves_));
    registry_.add("bootEnvironment::Interface", static_cast<bootEnvironment::Interface*>(&bootEnvironment_));
    registry_.add("msvcr110::Interface", static_cast<msvcr110::Interface*>(&msvcr110_));  // [I] T335
    LyN::World::nativesSet(&objects_);  // PTR_DAT_00D32724: the WOR_* natives' world
    objects_.setRenderParams(&renderParams_);
    objects_.setNavigationEditor(&navEditor_);

    // The texture projectors' manager, registered under the name "Interface" (0x609110)
    registry_.add("Interface", static_cast<K3D_TextureProjectorManager*>(&projectors_));

    // FIRe's manager from the kit world _kit_fixe's FireGlobalMng.obj, whose FIR modifier holds
    // FireGlobalMng.fir ([I] by name: the FIR modifier's load isn't traced, docs/deviations.md
    // T35), and its interface (0x607F40 registers it as "FIRe::FIRe_Interface")
    try {
        const u32 fir = library.keyByName("FireGlobalMng.fir");
        if (!fir) throw Gear::LoadError("no FireGlobalMng.fir in the archives");
        fire_ = std::make_unique<LyN::FIRe::Manager>(
            library, LyN::FIRe::parseManager(LyN::Resource::Resource(readFile(library, fir))), "English",
            fireEngineClock);
        fireInterface_ = std::make_unique<LyN::FIRe::Interface>(*fire_);
        registry_.add("FIRe::FIRe_Interface", static_cast<FIRe::FIRe_Interface*>(fireInterface_.get()));
    } catch (const std::exception& e) {
        LOG_WARN("player: no FIRe: %s", e.what());
    }

    LyN::Sound::nativesSet(&slibAi_, &snk_);
    library_ = std::make_unique<LyN::AiNative::Library>("librabbids.dylib", registry_);
    const auto toolsGet = reinterpret_cast<RabbidsToolsGetFn>(library_->symbol(kRabbidsToolsGet));
    tools_ = toolsGet ? toolsGet() : nullptr;
    if (!tools_) throw Gear::LoadError("librabbids.dylib: no tools interface");

    // The FIR modifier's localizer with the gamecode's FireLocalizer (0x710380), once its classes are
    // registered
    if (fire_) {
        fireLocalizer_.create(classes_, library);
        fire_->setLocalizeHandler(
            [this](const std::vector<std::string>& args) { return fireLocalizer_.localize(args); });
    }

    tools_->localSecondSet(0);
}

void PlayerSession::kitBanksLoad(const u32* kits, u32 count) {
    const LyN::BigFile::Library& library = objects_.library();

    // 0x1019DB90 requests the character and voice groups with the level state.
    // 0x610F30 / 0x60F430 retain the complete request; 0x6137F0 loads every
    // group. Its templates must therefore pass the same 0x6DAB30 lookup as
    // the state's objects, even when only the voice bank needs a live instance.
    std::unordered_set<u32> held;
    std::set<u32> requested;
    for (u32 i = 0; i < count; i++) {
        const auto objects = LyN::World::loadedObjects(library, kits[i], false);
        held.insert(objects.begin(), objects.end());
        for (u32 w : LyN::World::worldsToLoad(library, kits[i])) {
            const auto bytes = library.read(w);
            if (!bytes) continue;
            try {
                const LyN::World::World world = LyN::World::parse(w, LyN::Resource::Resource(*bytes));
                for (u32 o : world.objectKeys) {
                    if (!LyN::AiNative::findComponent(library, o, "rabbids::SoundBankObject")) continue;
                    requested.insert(o);
                }
            } catch (const std::exception& e) {
                LOG_WARN("player: kit %08X: %s", kits[i], e.what());
            }
        }
    }

    objects_.loadedKitObjectsSet(std::move(held));

    // 0x610FD0 drops the previous session's kit worlds when the next load no
    // longer names them. Keeping their SoundBankObject instances through
    // WOR_Reinit made each old init overwrite CharactersCyclingManager+0xF4
    // in insertion order, so a reborn policeman could inherit the woman's bank.
    for (u32 old : kitBanks_)
        if (!requested.count(old))
            if (LyN::Objects::GameObject* bank = objects_.kitObject(old)) objects_.destroy(*bank);
    kitBanks_ = requested;
    for (u32 key : requested) {
        if (LyN::Objects::GameObject* bank = objects_.kitObject(key)) {
            bank->reinit();
        } else if (!objects_.load(key)) {
            LOG_WARN("player: the voice kit's bank %08X can't be loaded", key);
        } else {
            LOG_INFO("player: the voice kit's bank %s taken in", library.nameOf(key).c_str());
        }
    }
}

void PlayerSession::startSession(const Gear::Mat4* start) {
    if (kitLoaded_) return;
    const LyN::BigFile::Library& library = objects_.library();

    // The AI universe (the boot's config processing, 0x6005A0 -> 0x61E020, before the level state's
    // load): made, initialised (its game flow's machine started), applied first in every object pass
    if (!universe_) {
        universe_ = std::make_unique<LyN::AiNative::Universe>(library, objects_);
        objects_.setUniverse(&universe_->modifier());
        universe_->init();

        // Developer direct starts skip the front end's user-wait state. Run its
        // save activation and jobs before any level object's restore callback.
        tools_->saveServiceStart();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!tools_->saveServiceReady()) {
            saves_.update();
            tools_->saveServiceStep();
            if (std::chrono::steady_clock::now() >= deadline)
                throw Gear::LoadError("save initialization did not finish");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    // The menu reads the slot before the level's object init. Its records must be present when
    // saved doors, sequencers, spawners and pickups initialise below.
    const bool continued = pendingContinue_.has_value();
    if (pendingContinue_) {
        continueOk_ = tools_->saveContinue(*pendingContinue_);
        pendingContinue_.reset();
        if (!continueOk_) throw Gear::LoadError("save: cannot load continue slot");
    }

    if (pendingOpening_) openingDone();
    loading_.setBootState(state_);

    // The kit's managers (in _kit_fixe): the characters manager first, which the player manager
    // asks for the puppet's fixed part; then a survivor's sound bank object (the kit world
    // _kit_PC_SoundBank_Male_01, [I] the first of m_CharacterMaleSoundBankWogs, until the game
    // flow's loading names the session's voice kit: kitBanksLoad), whose AI (rabbids::SoundBankObject)
    // gives the characters manager the object whose sound kits the puppet gets (0x102BDD50, 0x102BC930)
    kitLoad();
    zombieKitsLoad(state_);

    // The mission manager's +0xB4 (docs/engine.md, Direct starts): its update takes it at the
    // session's first play frame (0x102E8B50) and only its constructor clears it, so the game reaches
    // every level but the session's first with it. A New Game's first level (M00_Nightmare,
    // 0x101AFEE0) and a continue's arrive with the manager fresh; any other direct start stands in for
    // an arrival after a level's play
    if (!continued && state_ != library.keyByName("M00_Nightmare.wog")) tools_->testMissionPlayerTake();

    // ZOMBI --headless --start, ZOMBI --play-start: the test switch, before the session's frames
    tools_->playerStartSet(start);
}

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
    for (u32 w : LyN::World::kitWorlds(library))
        if (w != interne) objects_.loadWorldModifiers(w, false, true);
    for (u32 w : stateWorlds_) objects_.loadWorldModifiers(w, false);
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
    // music (Sound/Snl/SnlModifier.h), and the kit's own music player, SND_Music_AllMap.obj (the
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
        const Gear::Mat4 m = LyN::Math::mul(flare->hierarchyLocal, pad->matrix);
        flare->matrixSetM44(&m);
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
    if (!loadKitObject(0xA6D02886)) LOG_WARN("player: no survivor cinematic object");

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
    for (u32 key : {0x2CD00BF1u, 0x6E0004DCu})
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
    for (u32 key : {0x2CD011FCu, 0x330059CEu, 0x330059B5u, 0x330059CBu, 0x6E001BB5u})
        if (!loadKitObject(key)) LOG_WARN("player: no GamePad application %08X", key);

    // The level manager (Mng_Level.obj, in _kit_interne, [I] by name): the player spawns the
    // MapOverwriters set and the game flow's start places the player at
    if (!loadKitObject(requireKey(library, "Mng_Level.obj"))) LOG_WARN("player: no level manager");

    // The AI director (AIDirector.obj, in _kit_interne, [I] by name): the AI manager's init runs its
    // start, which reseeds the seeded generator (Rabbids/Managers/ai_director.h, T87 (6))
    if (!loadKitObject(requireKey(library, "AIDirector.obj"))) LOG_WARN("player: no AI director");

    // _kit_interne's first-update dead-survivor spawner (0x10237C10). The host loads
    // individual kit objects here, so it must include this one as well.
    if (!loadKitObject(requireKey(library, "PlayerZombieSpawner.obj")))
        LOG_WARN("player: no previous-survivor spawner");

    // The script methods' objects (docs/gameplay/flow/scripts.md 2, [I] by name): Triggers.obj (in
    // _kit_fixe) and _kit_interne's Dominapse_TrigTest.obj and Dominapse_TrigExec.obj, whose AI
    // instances (sharedLib::TriggerTest, sharedLib::TriggerExec) the level scripts' triggers name
    for (const char* o : {"Triggers.obj", "Dominapse_TrigTest.obj", "Dominapse_TrigExec.obj"})
        if (!loadKitObject(requireKey(library, o))) LOG_WARN("player: no %s", o);

    // 0x1019DB90 requests the survivor's character kit and, when its record is on this map,
    // the previous survivor's kit. The offline host loads kit objects individually. Their
    // three EnumObjectManagers include the zombie body at family+3 (0x102DB3C0).
    const char* playerKits[] = {"_kit_PC_Puppet_Casual.wor",    "_kit_PC_Puppet_BeefEater.wor",
                                "_kit_PC_Puppet_Butler.wor",    "_kit_PC_Puppet_Chav.wor",
                                "_kit_PC_Puppet_Cook.wor",      "_kit_PC_Puppet_Cop.wor",
                                "_kit_PC_Puppet_Military.wor",  "_kit_PC_Puppet_Rotten.wor",
                                "_kit_PC_Puppet_ScotGuard.wor", "_kit_PC_Puppet_Trader.wor"};

    for (const char* kit : playerKits) loadKitObjects(kit, {"rabbids::EnumObjectManager"});

    // The effects' template worlds (docs/gameplay/gore.md 2): their objects the models the
    // gamecode copies (the footsteps' puffs, the blood, the impacts; [I] docs/deviations.md T42).
    // (A template that can't be read is logged.)
    for (const char* w : {"_kit_VFX_characters.wor", "_kit_VFX_weapons.wor"})
        objects_.loadTemplateWorld(requireKey(library, w));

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
    for (u32 worldKey : LyN::World::kitWorlds(library)) {
        const LyN::World::World world =
            LyN::World::parse(worldKey, LyN::Resource::Resource(readFile(library, worldKey)));
        for (u32 key : world.objectKeys)
            if (LyN::AiNative::findComponent(library, key, "rabbids::ActivatorEvent")) loadKitObject(key);
    }

    // The level's objects, added first, then initialised by the walk (wor::Objects::levelLoadBegin:
    // the load step 0x60EF60's adds, then 0x601CF0), each at its turn of the scene's order
    // (levelTakes): the ones the gamecode runs, the zones without a gamecode instance (the
    // zombies' crawl zones, ID 14), the events, the props (setLevelMotion: MOTION bodies that
    // move, no gamecode instance)
    objects_.levelLoadBegin();
    size_t counts[4] = {};
    static const std::vector<LyN::K3D::SceneAiObject> kNone;
    for (const LevelTake& t : levelTakes(levelPlaced_ ? *levelPlaced_ : kNone, levelObjects_, levelZones_, levelEvents_,
                                         levelBodies_, nullptr))
        levelTake(t, counts);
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

void PlayerSession::startFrontEnd() {
    // 0x45B830: a retail launch supplies no level state. The universe and
    // its game flow start, then state 8 asks the loader for m_OutgameWog.
    if (universe_) return;
    loading_.setBootState(0);
    const LyN::BigFile::Library& library = objects_.library();
    universe_ = std::make_unique<LyN::AiNative::Universe>(library, objects_);
    objects_.setUniverse(&universe_->modifier());
    universe_->init();
}

void PlayerSession::frontEndFrame(f32 dt, const LyN::Input::Input& input) {
    frameRun(dt, input);

    // The outgame state commits with WOR_Reinit (0x1019D6B0). The host's
    // individually loaded _kit_interne AIManager would call directStartCheck
    // during that reinit, bypassing the menu. Take in the session kit once the
    // loader has been asked for a session's state (the flow's loading enter,
    // 0x1019E040, in the frame its loading screen starts): before the loading's
    // update reads the player and characters managers for the session's kits
    // (0x1019DB90: the character's m_WogList entry, the voice's sound bank kit),
    // before that state commits and its objects initialise, as in the exe,
    // where the kit (MAP_kit) is there from the boot. Without the default bank:
    // the voice kit's comes with the kits' request (kitBanksLoad). [I, T10]
    if (!kitLoaded_ && sessionStateAsked_) kitLoad(false);
}

void PlayerSession::runToPlay(f32 dt, const std::function<void(u32)>& onFrame) {
    if (created_ || !kitLoaded_) return;
    const LyN::BigFile::Library& library = objects_.library();

    // The worlds' modifiers initialised: the AI manager's reset starts the game flow's session (the
    // direct start, 0x1019CAC0), the MapOverwriters take the session's map
    objects_.worldModifiersInit();
    if (onFrame) onFrame(0);

    // The session's frames until play (the loading, the set-up that makes the player, the start that
    // places it, play), without input
    const LyN::Input::Input none;
    for (startFrames_ = 0; startFrames_ < 600 && !(tools_->flowStateGet() == 0x14 && spawned());) {
        frameRun(dt, none);
        startFrames_++;
        if (onFrame) onFrame(startFrames_);
    }

    if (!spawned())
        throw Gear::LoadError(Gear::format("the game flow made no player (state %#x after %u frames)",
                                           u32(tools_->flowStateGet()), startFrames_));

    // What the player is made of (the actor, the camera, the puppet's fixed part and DYN, the
    // survivor's skeleton)
    const PlayerObjects p = tools_->playerObjectsGet();
    const LyN::Objects::GameObject* actor = gameObject(p.actor);
    const LyN::Objects::GameObject* camera = gameObject(p.camera);
    const LyN::Objects::GameObject* puppet = gameObject(p.puppet);
    const LyN::Objects::Modifier* dyn = puppet->modifier(LyN::Dynamics::kComponent, 0);
    const auto* skeleton = static_cast<const LyN::Skeleton::Modifier*>(puppet->modifier(LyN::Skeleton::kComponent, 0));

    LOG_INFO("player: %s, %s, %s (DYN %s), skeleton %s", library.nameOf(actor->key()).c_str(),
             library.nameOf(camera->key()).c_str(), library.nameOf(dyn ? dyn->objectKey() : 0).c_str(),
             library.nameOf(dyn ? dyn->fileKey() : 0).c_str(),
             library.nameOf(skeleton ? skeleton->sknKey() : 0).c_str());
    created_ = true;
}

PlayerSession::~PlayerSession() {
    // The worker reads the library while preparing a level. Finish it before the session tears
    // down the objects that own that library reference.
    if (levelPrep_.valid()) levelPrep_.wait();
    for (auto& f : staleLevelPreps_) f.wait();

    // The objects (and the gamecode's instances on them) go first: their destructors release what
    // they hold of the interfaces declared after them (the paths, the rays); the universe's instance
    // before the library that made it
    // 0x610FD0 / 0x6014C0: unload the level's objects while the persistent
    // kit objects still exist. An active ActivatorEvent's destructor runs its
    // stop triggers (0x1014E330); their target is commonly a kit object.
    if (!levelWorlds_.empty()) {
        objects_.worldsDrop(std::unordered_set<u32>(levelWorlds_.begin(), levelWorlds_.end()));
        objects_.flush();
    }

    objects_.clear();
    objects_.setUniverse(nullptr);
    universe_.reset();
    LyN::Sound::nativesSet(nullptr, nullptr);
    LyN::World::nativesSet(nullptr);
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
        } catch (const std::exception& e) {
            LOG_WARN("player: zombie kit %s: %s", library.nameOf(worldKey).c_str(), e.what());
        }
    }

    const std::set<u32> wantedSet(wanted.begin(), wanted.end());
    for (u32 old : zombieKitObjects_)
        if (!wantedSet.count(old))
            if (LyN::Objects::GameObject* manager = objects_.kitObject(old)) objects_.destroy(*manager);
    size_t managers = 0;
    for (u32 key : wanted)
        if (zombieKitObjects_.count(key) || objects_.load(key)) managers++;
    zombieKitObjects_ = wantedSet;
    LOG_INFO("player: %zu of the zombies' kit managers (%s)", managers, library.nameOf(state).c_str());
}

size_t PlayerSession::loadKitObjects(const char* worldName, std::initializer_list<const char*> classes) {
    const LyN::BigFile::Library& library = objects_.library();
    const u32 key = library.keyByName(worldName);
    if (!key) {
        LOG_WARN("player: no %s", worldName);
        return 0;
    }

    size_t n = 0;
    try {
        const LyN::World::World world = LyN::World::parse(key, LyN::Resource::Resource(readFile(library, key)));
        for (u32 o : world.objectKeys) {
            std::optional<LyN::AiNative::Component> c;
            try {
                c = LyN::AiNative::findComponent(library, o);
            } catch (const std::exception&) {
                continue;
            }

            if (!c) continue;
            bool wanted = false;
            for (const char* cls : classes) wanted = wanted || c->className == cls;
            if (wanted && objects_.load(o)) n++;
        }
    } catch (const std::exception& e) {
        LOG_WARN("player: %s: %s", worldName, e.what());
    }

    return n;
}

void PlayerSession::setLevelMotion(const LyN::BigFile::Library& library,
                                   const std::vector<LyN::K3D::SceneMotionObject>& objects,
                                   const std::set<u32>* runOverride) {
    std::set<u32> builtRun;
    if (!runOverride) {
        if (levelObjects_)
            for (const LyN::K3D::SceneAiObject& o : *levelObjects_) builtRun.insert(o.objectKey);
        if (levelZones_)
            for (const LyN::K3D::SceneAiObject& o : *levelZones_) builtRun.insert(o.objectKey);
    }

    const std::set<u32>& run = runOverride ? *runOverride : builtRun;
    const bool profile = Gear::switchGet("ZD_LOAD_PROFILE") != nullptr;
    for (const LyN::K3D::SceneMotionObject& o : objects) {
        if (run.count(o.objectKey)) continue;
        try {
            const auto motionStart =
                profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            std::unique_ptr<LyN::Motion::Modifier> probe = LyN::Motion::Modifier::load(library, o.mtnKey, o.objectKey);

            if (profile) {
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - motionStart).count();
                if (ms >= 5.0) LOG_INFO("ZD_LOAD_PROFILE MOTION parse %08X: %.1f ms", o.mtnKey, ms);
            }

            bool allStatic = !probe->file().bodies.empty();
            for (const LyN::Motion::Body& b : probe->file().bodies)
                if (b.type != LyN::Motion::Body::kStatic) allStatic = false;
            if (!allStatic) {
                // A prop: its object taken in by startSession (as the scene placed it), once
                if (probe->file().bodies.empty()) continue;
                bool kept = false;
                for (const LyN::K3D::SceneAiObject& b : levelBodies_) kept = kept || b.objectKey == o.objectKey;
                if (kept) continue;
                LyN::K3D::SceneAiObject b;
                b.objectKey = o.objectKey;
                b.transform = o.transform;
                b.worldKey = o.worldKey;
                if (levelPlaced_)
                    for (const LyN::K3D::SceneAiObject& p : *levelPlaced_)
                        if (p.objectKey == o.objectKey) {
                            b = p;
                            break;
                        }
                levelBodies_.push_back(b);

                continue;
            }

            const auto levelStart =
                profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            auto placed = LyN::Motion::Modifier::level(library, o.mtnKey, o.objectKey, o.transform);

            // 0x741160: object-less static placements carry the same initial apply state
            // as the object that would own the modifier (T22).
            placed->applyChanged(o.applied, false);
            levelMotion_.push_back(std::move(placed));
            if (profile) {
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - levelStart).count();
                if (ms >= 5.0) LOG_INFO("ZD_LOAD_PROFILE MOTION entity %08X: %.1f ms", o.mtnKey, ms);
            }

            levelMotionWorlds_.push_back(o.worldKey);
        } catch (const Gear::LoadError& e) {
            LOG_WARN("motion: %08X of %s: %s", o.mtnKey, library.nameOf(o.objectKey).c_str(), e.what());
        }
    }
}

void PlayerSession::loadNavigation(const std::vector<u32>& worldKeys) {
    const LyN::BigFile::Library& library = objects_.library();
    for (u32 w : worldKeys)
        for (auto& m : LyN::NavigationModifier::Modifier::loadWorld(library, w, navEditor_, true)) {
            navModifiers_.push_back(std::move(m));
            navWorlds_.push_back(w);
        }
}

std::optional<Gear::Mat4> PlayerSession::findStart(const LyN::BigFile::Library& library,
                                                   const std::vector<u32>& worldKeys, std::string_view name) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };

    const std::string want = lower(std::string(name)) + ".obj";
    for (u32 w : worldKeys) {
        try {
            const LyN::World::World world = LyN::World::parse(w, LyN::Resource::Resource(readFile(library, w)));
            for (u32 key : world.objectKeys) {
                if (lower(library.nameOf(key)) != want) continue;
                const LyN::Objects::Object o = LyN::Objects::parse(LyN::Resource::Resource(readFile(library, key)));
                Gear::Mat4 m = o.transform.matrix();
                if (o.fatherKey) {
                    // (a child's transform is relative to its father's: the scene's rule)
                    const LyN::Objects::Object f =
                        LyN::Objects::parse(LyN::Resource::Resource(readFile(library, o.fatherKey)));
                    m = f.transform.matrix() * m;
                }

                LOG_INFO("player start: %s in %s", library.nameOf(key).c_str(), library.nameOf(w).c_str());
                return m;
            }
        } catch (const std::exception& e) {
            LOG_WARN("player start: world %08X: %s", w, e.what());
        }
    }

    return std::nullopt;
}

void PlayerSession::debugKeysFrame(const LyN::Input::Input& input) {
    // Windows virtual keys (Platform/Sdl/Keyboard.cpp); the buttons are rabbids::DebugInput's
    enum Button : i32 { kUp, kDown, kLeft, kRight, kConfirm, kBack, kStart, kX, kY, kFlyCombo };
    const auto pressed = [&](u8 vk) { return input.vk[vk] && !debugKeysPrev_[vk]; };
    if (pressed(0x79) || pressed(0xDD)) {  // F10 or ]
        if (tools_->debugMenuActive())
            tools_->debugMenuKey(kStart);
        else
            tools_->debugMenuOpen();
    }

    // [ or F9 held stands for the pad's LB + RB together (the Fly cheat's combination): sent each frame it is held
    if (input.vk[0xDB] || input.vk[0x78]) tools_->debugMenuKey(kFlyCombo);
    if (tools_->debugMenuActive()) {
        static const struct {
            u8 vk;
            i32 button;
        } keys[] = {{0x26, kUp},    {'W', kUp},    {0x28, kDown},    {'S', kDown},     {0x25, kLeft}, {'A', kLeft},
                    {0x27, kRight}, {'D', kRight}, {0x0D, kConfirm}, {0x20, kConfirm}, {0x08, kBack}, {0x1B, kBack}};
        for (const auto& k : keys)
            if (pressed(k.vk)) tools_->debugMenuKey(k.button);
    }

    debugKeysPrev_ = input.vk;
}

void PlayerSession::frame(f32 dt, const LyN::Input::Input& input) {
    if (!created_) return;
    frameRun(dt, input);
}

void PlayerSession::frameRun(f32 dt, const LyN::Input::Input& input) {
    // [I] T31: finish NAV Attach once the selective host load has created NMOB actors.
    // The EXE does both in its world loading walk before the first play frame.
    // Not while an area change's commit is still initialising the new objects (the loader's 5 ms
    // slices, the live window's and ZD_ASYNC_LOADING's path): the NMOBs register their actors as
    // their objects initialise, and an actor-bound mesh attached before that is dropped for want of
    // its actor (NAV Attach, 0xB9F440's check), which took the Ravens Flat lift car's two meshes and
    // every link to them: the shaft zombies had no path to the car (docs/formats/nav.md 4, deviations T31 (3)).
    if (!pendingSwap_)
        for (auto& modifier : navModifiers_) modifier->attach();

    // Headless runs otherwise execute hundreds of frames before the OS schedules a file worker.
    // Keep the gamecode's operation/delay polls, but finish each worker before its next poll.
    if (deterministicSaveJobs_) saves_.waitForWorker();
    saves_.update();
    LyN::Time::frame(dt);
    projectors_.setClock(LyN::Time::TIME_Get());  // [I] the render's clock (+0x33C) taken as TIME's
    if (Gear::debugFeature(Gear::DebugFeature::Menu)) debugKeysFrame(input);
    LyN::Input::set(input);

    // The object pass (0x601010): first the AI universe (its game flow, loading and save managers:
    // 0x61DDA0, whatever the pause), the worlds' own modifiers (the AI manager), then, unless the
    // world is paused (WOR_PauseApply), the actor (PC_Actor.obj's copy, rank 10), its puppet (the
    // actor's + 1: its DYN, its AI, its action kit and the kit's after-apply callback), the kit's
    // managers (32: the views manager's views' focal), the camera (50), then the listeners of the
    // pass's end (the torch, 0x4632E0); then the old transforms (0x610BE0); the world's callbacks
    // of event 1 after the physics step (0x6056B0(1): the actor's AfterPhysics_CB, which follows
    // its puppet and plays the animation's sound signals); and before the frame renders
    // (0x63BC00) the visible objects' modifiers' vt+0x3C (0x63B910: the action kits drop the
    // signals that ended), the listeners of event 0x1000000 (0x463950: the views take their
    // cameras' matrices) and the objects' changes (0x610AE0: the torch's lights follow it). docs/player.md, Objects
    // and frame order. [I] The other events (2, 6, 3, 4: nothing hooks them) aren't run.
    // 0x1019DA00 requests WOR_Reinit at the end of session loading. The
    // direct-start state (0x11) enters that same loading branch.
    const i32 flowState = tools_->flowStateGet();
    const bool loadingSession = (flowState >= 0xD && flowState <= 0xF) || flowState == 0x11;
    {
        Gear::perf::Scope scope(Gear::perf::kObjectPass);
        objects_.pass(dt, loadingSession);
    }

    {
        Gear::perf::Scope scope(Gear::perf::kObjectEnd);
        objects_.endFrame();
    }

    // The physics (0x647E00(1)): MOTION's worlds step (Motion/physics.h) unless the world's pause
    // stopped them (+0x20 / +0x21), then the queries the gamecode queued in the asynchronous
    // context 1 (iface vt+0xFC(1): the zombies' obstacle avoidance rays, read on the next frame,
    // 0x1026FAE0). [I] What runs those in the exe (its worker, 0x87EA90) isn't traced
    {
        Gear::perf::Scope scope(Gear::perf::kMotion);
        if (!objects_.physicsPaused()) motion_.update(dt);
    }

    if (Gear::perf::enabled() && motion_.frame() % 240 == 0) {
        const auto& entities = motion_.world(0).library().entities();
        size_t bodies = 0;
        std::unordered_map<std::string, size_t> names;

        for (const LyN::MotionLibrary::Entity* e : entities) {
            bodies += e->bodies().size();
            names[e->name()]++;
        }

        std::fprintf(stderr, "ZD_CPU_PROFILE motion frame %u entities %zu bodies %zu\n", motion_.frame(),
                     entities.size(), bodies);
        static std::unordered_map<std::string, size_t> previous;
        if (motion_.frame() >= 1200)
            for (const auto& [name, count] : names) {
                const size_t old = previous.count(name) ? previous[name] : 0;
                if (count != old)
                    std::fprintf(stderr, "ZD_CPU_PROFILE motion entity %s %zu -> %zu\n", name.c_str(), old, count);
            }
        previous = std::move(names);
    }

    {
        Gear::perf::Scope scope(Gear::perf::kQueries);
        physics_.queriesRun(1);
    }

    callbacks_.run(LyN::World::WorldCallbacks::kAfterPhysics);
    objects_.prepare();

    // The STR entries' times counted down by the frame's dt (0x63BC00 -> 0x4AAF70, after the objects'
    // preparation): the menu pointer's, submitted afresh each frame with 1e-5 s, is drawn this frame
    // and gone at the next count
    LyN::Strings::system().tick(dt);

    // The view's render parameters (0x607270 -> 0x6A6940, in the render's set-up of view 0) at TIME's
    // clock (DAT_00D93A58)
    // with the view's camera for the volumes' weights (0x6ACED0: the render view's +0xB8)
    const auto cameraOf = [](u32 v) {
        const Gear::Mat4& m = LyN::Camera::view(v)->matrix;
        return Gear::Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    };

    renderParams_.viewUpdate(0, LyN::Time::TIME_Get(), cameraOf(0));

    // The later display entries' views (0x63C260 -> 0x607270 for each CAM view making one: without its
    // flag 0x80), the minimap's picture in picture's
    for (u32 v = 1; v < 4; v++)
        if (const LyN::Camera::View* view = LyN::Camera::view(v); view && !(view->flags & 0x80))
            renderParams_.viewUpdate(v, LyN::Time::TIME_Get(), cameraOf(v));
    objects_.flush();

    // [I] The render's update of the registered K3D items (the run-time particle systems' steps,
    // 0x538420): after the flush, with the frame's dt
    // 0x5431E0 takes the third column of the PC camera-world matrix. The game camera's
    // +Y axis is its look direction, so that column is the backward axis in our view.
    const Gear::Mat4& camera = LyN::Camera::view(0)->matrix;
    {
        Gear::perf::Scope scope(Gear::perf::kRenderUpdate);
        objects_.renderUpdate(dt, {-camera.m[4], -camera.m[5], -camera.m[6]});
    }

    {
        Gear::perf::Scope scope(Gear::perf::kAiSound);
        slibAi_.update();
    }

    // The render's HUD step (0x4C1050): FIRe's players advance by the frame's dt (0x62A9A0, the
    // dt in microseconds) before they draw (0x62A6D0, the renderer)
    {
        Gear::perf::Scope scope(Gear::perf::kFire);
        if (fire_) {
            // FIRe's own mouse feed (0x70EB90) and then the players' advance
            const LyN::Input::Input& in = LyN::Input::current();
            LyN::FIRe::Manager::PointerInput pointer;
            pointer.x = in.pointerX;
            pointer.y = in.pointerY;
            pointer.moved = in.mouseX != 0 || in.mouseY != 0;
            pointer.pressed = LyN::Input::IO_MouseButtonJustPressed(1) != 0;
            pointer.released = LyN::Input::IO_MouseButtonJustReleased(1) != 0;
            fire_->feedPointer(pointer);
            fire_->advance(dt);
        }
    }

    // The world's frame's end (0x603290): the deferred pauses, the reinit (WOR_Reinit); [I] the
    // loader's commit done
    objects_.worldFrameEnd();
    loading_.frameEnd();
}

int PlayerSession::spawnerPlace(const LyN::BigFile::Library& library, const std::string& name, Gear::Vec3 pos,
                                f32 yawDeg) {
    int moved = 0;
    const f32 yaw = yawDeg * 0.017453292f;
    const Gear::Vec3 sight{std::cos(yaw), std::sin(yaw), 0.0f}, banking{0.0f, 0.0f, 1.0f};

    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        z.spawner->posSet(&pos);
        z.spawner->sightBankingSet(&sight, &banking);

        // and its initial transform (+0x90), as if the level had placed it there: the session's
        // first world reinit puts every object back at it (0x632250 -> 0x62F470)
        LyN::Objects::GameObject::from(z.spawner)->initMatrix = LyN::Objects::GameObject::from(z.spawner)->matrix;
        moved++;
    }

    return moved;
}

int PlayerSession::spawnerApply(const LyN::BigFile::Library& library, const std::string& name) {
    int applied = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner) continue;
        LyN::Objects::GameObject* o = LyN::Objects::GameObject::from(z.spawner);
        if (library.nameOf(o->key()).find(name) == std::string::npos) continue;

        // Startup fixture, like spawnerPlace's initial matrix: a level-authored active
        // spawner must remain active through 0x632250's file-control restoration.
        o->control |= 4u | LyN::Objects::kControlRenderInit;
        o->controlApplySet(true);
        o->controlRenderSet(true);
        applied++;
    }

    return applied;
}

bool PlayerSession::customBitsSet(const LyN::BigFile::Library& library, const std::string& name, u32 set, u32 clear) {
    const u32 key = library.keyByName(name + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    if (!o) return false;
    o->customBits = (o->customBits | set) & ~clear;

    return true;
}

bool PlayerSession::mdfActive(const LyN::BigFile::Library& library, const std::string& object, i32 type, i32 rank,
                              bool on) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    LyN::Objects::Modifier* m = o && rank >= 0 ? o->modifier(u32(type), size_t(rank)) : nullptr;

    if (!m) return false;
    LyN::Objects::MDF_ControlApplySet(m->handle(), on ? 1 : 0);  // 0x752A30, including vt+0x9C
    return true;
}

std::string PlayerSession::zonePairs(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    std::string text;

    for (size_t rank = 0; o; rank++) {
        auto* zone = dynamic_cast<LyN::Zones::Modifier*>(o->modifier(LyN::Zones::kComponent, rank));
        if (!zone) break;
        OBJ* found[32];
        const size_t n = LyN::Zones::World::overlapObjects(*zone, found, 32);
        char line[480];
        Gear::Vec3 at{};

        if (zone->entity() && zone->entity()->inWorld()) at = zone->entity()->body(0).position();
        const LyN::Zones::Zone& z = zone->zone();
        const Gear::Mat4& m = o->matrix;
        std::snprintf(
            line, sizeof line,
            "%s[%zu] key %08X active %d layer %u shape %u center %.4f,%.4f,%.4f radius %.4f min %.4f,%.4f,%.4f max "
            "%.4f,%.4f,%.4f axes %.4f,%.4f,%.4f %.4f,%.4f,%.4f %.4f,%.4f,%.4f at %.4f,%.4f,%.4f",
            object.c_str(), rank, o->key(), zone->active() ? 1 : 0, z.layer, z.shape, z.center.x, z.center.y,
            z.center.z, z.radius, z.min.x, z.min.y, z.min.z, z.max.x, z.max.y, z.max.z, m.at(0, 0), m.at(1, 0),
            m.at(2, 0), m.at(0, 1), m.at(1, 1), m.at(2, 1), m.at(0, 2), m.at(1, 2), m.at(2, 2), m.at(0, 3), m.at(1, 3),
            m.at(2, 3));
        text += line;
        std::snprintf(line, sizeof line, " body %.4f,%.4f,%.4f pairs %zu:", at.x, at.y, at.z, n);
        text += line;
        for (size_t i = 0; i < n; i++) {
            std::snprintf(line, sizeof line, " %08X", static_cast<LyN::Objects::GameObject*>(found[i])->key());
            text += line;
        }

        text += "\n";
    }

    return text;
}

bool PlayerSession::lightMultiplierSet(const LyN::BigFile::Library& library, const std::string& object,
                                       f32 multiplier) {
    const bool hex = object.rfind("0x", 0) == 0;
    const u32 key = hex ? u32(std::strtoul(object.c_str(), nullptr, 16)) : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    LyN::Objects::Modifier* m = o ? o->modifier(9, 0) : nullptr;  // the light's component class, rank 0

    if (!m) return false;
    m->setf(1, multiplier);
    return true;
}

bool PlayerSession::objectApply(const LyN::BigFile::Library& library, const std::string& object, bool on,
                                bool initial) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    if (!found) return false;

    // --play-obj-apply is a startup fixture. Timed --obj-apply remains a runtime call.
    if (initial) found->control = on ? found->control | 4u : found->control & ~4u;
    LyN::Objects::OBJ_ControlApplySet(found, on);
    return true;
}

i32 PlayerSession::scriptMethodCall(const LyN::BigFile::Library& library, const std::string& object,
                                    const std::string& className, i32 rank, const std::string& method, u32 argument,
                                    u32 argument1, const std::string& stockObject) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    if (!found) return -4;
    LyN::Objects::GameObject* named = nullptr;
    if (!stockObject.empty()) {
        const u32 k = stockObject.rfind("0x", 0) == 0 ? u32(std::strtoul(stockObject.c_str(), nullptr, 16))
                                                      : library.keyByName(stockObject + ".obj");
        named = k ? objects_.levelObject(k, false) : nullptr;
        if (!named) return -4;
    }

    return tools_->scriptMethodCall(found, className.c_str(), rank, method.c_str(), argument, argument1, named);
}

i32 PlayerSession::sequencerTriggersRun(const LyN::BigFile::Library& library, const std::string& object, i32 sequence,
                                        bool execution) {
    const u32 key = object.rfind("0x", 0) == 0 ? u32(std::strtoul(object.c_str(), nullptr, 16))
                                               : library.keyByName(object + ".obj");
    LyN::Objects::GameObject* found = key ? objects_.levelObject(key, false) : nullptr;

    return found ? tools_->sequencerTriggersRun(found, sequence, execution) : -2;
}

int PlayerSession::spawnerEvolved(const LyN::BigFile::Library& library, const std::string& name) {
    int changed = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        if (tools_->zombieSpawnerEvolvedSet(z.spawner)) changed++;
    }

    return changed;
}

int PlayerSession::spawnerRoamingRadius(const LyN::BigFile::Library& library, const std::string& name, f32 radius) {
    int changed = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        if (tools_->zombieSpawnerRoamingRadiusSet(z.spawner, radius)) changed++;
    }

    return changed;
}

int PlayerSession::spawnerItem(const LyN::BigFile::Library& library, const std::string& name, i32 type, i32 count) {
    int changed = 0;
    for (const ZombieState& z : zombies()) {
        if (!z.spawner ||
            library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(name) == std::string::npos)
            continue;
        if (tools_->zombieSpawnerItemAdd(z.spawner, type, count)) changed++;
    }

    return changed;
}

bool PlayerSession::weaponGive(const LyN::BigFile::Library& library, const std::string& spec) {
    const size_t comma = spec.find(',');
    const std::string name = spec.substr(0, comma);
    int clip = -1, reserve = 0;

    if (comma != std::string::npos) std::sscanf(spec.c_str() + comma + 1, "%d,%d", &clip, &reserve);
    const u32 key = library.keyByName(name + ".obj");
    return key && tools_->playerWeaponGive(key, clip, reserve);
}

bool PlayerSession::inventoryProfile(const LyN::BigFile::Library& library, const std::string& name) {
    // A direct-start test override, applied to the universe's SaveManager before restore.
    (void)library;
    if (name != "rebirth" && name != "new") return false;
    return tools_->profileSelect(name == "rebirth");
}

void PlayerSession::openingDone() {
    constexpr i32 kSafeHouseMap = 1;       // the M01/M02 Safe House states' map id
    constexpr u32 kCineRebirthSequence = 16;
    const LyN::BigFile::Library& library = objects_.library();

    tools_->testSequenceDone(kSafeHouseMap, requireKey(library, "LD_MissionObj_SEQ_M01.obj"), kCineRebirthSequence);
    tools_->testActivatorDone(kSafeHouseMap, requireKey(library, "CineEVT_RTC_SafeHouse_M01_BOB.obj"));
    if (generatorDone_) tools_->testActivatorDone(kSafeHouseMap, requireKey(library, "CineEVT_M01_GenOn.obj"));
    for (const auto& [map, name, sequence] : sequencersDone_)
        tools_->testSequenceDone(map, requireKey(library, name.c_str()), sequence);
}

void PlayerSession::setSound(LyN::Sound::System* system) {
    slibAi_.setSystem(system);
    snk_.setSystem(system);
    objects_.setEventSound(system);

    // The world's pause reaches the sound system (0x601720 / 0x6021F0 / 0x601880 -> DAT_00D9CCAC),
    // and its reinit the level's sound kits and fields (0x601CF0's modifiers' vt+0x1C)
    if (system)
        objects_.setSoundPause([system](u32 code) { system->worldPause(code); }, [system] { system->worldReinit(); },
                               [] {
                                   if (LyN::Sound::SoundWorld* w = LyN::Sound::SoundWorld::active()) w->reinit();
                               });
    else
        objects_.setSoundPause({}, {}, {});
}

const LyN::Sound::SnlModifier* PlayerSession::music() const {
    const u32 key = objects_.library().keyByName("Mng_Music.obj");
    const LyN::Objects::GameObject* o = key ? objects_.kitObject(key) : nullptr;
    return o ? dynamic_cast<const LyN::Sound::SnlModifier*>(o->modifier(LyN::Sound::kComponentMusic, 0)) : nullptr;
}

const std::vector<LyN::K3D::LightItem>& PlayerSession::lightItems() const { return objects_.lightItems(); }
const std::vector<LyN::K3D::VisualItem>& PlayerSession::visualItems() const { return objects_.visualItems(); }
const std::vector<LyN::K3D::VisualItem>& PlayerSession::visualItems(u32 required, u32 excluded) const {
    return objects_.visualItems(required, excluded);
}

const std::vector<LyN::Particles::ParticleItem>& PlayerSession::particleItems() const {
    return objects_.particleItems();
}
const std::vector<LyN::K3D::TrailItem>& PlayerSession::trailItems() const { return objects_.trailItems(); }
const std::vector<const LyN::K3D::EffectModifier*>& PlayerSession::effectItems() const {
    return objects_.effectItems();
}
const std::vector<LyN::Events::EventVideoFrame>& PlayerSession::eventVideoFrames() const {
    return objects_.eventVideoFrames();
}

bool PlayerSession::eventPlay(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    if (!o) return false;
    auto* event = dynamic_cast<LyN::Events::EventModifier*>(o->modifier(LyN::Objects::kComponentEvents, 0));
    if (!event) return false;
    o->controlApplySet(true);
    event->playAll();

    return true;
}

bool PlayerSession::eventActivate(const LyN::BigFile::Library& library, const std::string& object) {
    const u32 key = library.keyByName(object + ".obj");
    LyN::Objects::GameObject* o = key ? objects_.levelObject(key, false) : nullptr;
    if (!o || !o->modifier(LyN::Objects::kComponentEvents, 0)) return false;
    o->controlApplySet(true);

    return true;
}

const Gear::Mat4& PlayerSession::viewMatrix() const { return LyN::Camera::view(0)->matrix; }
f32 PlayerSession::fovY() const { return LyN::Camera::view(0)->focal; }

const Gear::Mat4& PlayerSession::puppetMatrix() const { return gameObject(tools_->playerObjectsGet().puppet)->matrix; }

LyN::Objects::GameObject* PlayerSession::puppetObject() const {
    OBJ* p = tools_->playerObjectsGet().puppet;
    return p ? LyN::Objects::GameObject::from(p) : nullptr;
}

const LyN::Dynamics::Dyn& PlayerSession::puppetDyn() const {
    const LyN::Objects::GameObject* puppet = gameObject(tools_->playerObjectsGet().puppet);
    return static_cast<const LyN::Dynamics::Modifier*>(puppet->modifier(LyN::Dynamics::kComponent, 0))->dyn;
}

}  // namespace Host::Tools
