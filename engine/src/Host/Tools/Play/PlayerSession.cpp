// PlayerSession (the session's setup, frames and accessors): what the play tool's library and the
// viewer run the game with. The constructor makes the interface registry the gamecode asks the
// engine for (the AI function table's interfaces) and loads FIRe's manager; startSession and
// startFrontEnd make the AI universe and take in the kit; runToPlay runs the session's loading
// frames until the player exists; frame / frameRun is the object pass, MOTION's step, the queries
// and the render's updates, in the order of the exe's frame (0x601010 ... 0x603290). The kit
// banks, the kit worlds' objects, the level's MOTION bodies and the navigation are
// PlayerSessionKits.cpp; the level swap is PlayerSessionLevel.cpp; the test switches are
// PlayerSessionTestSwitches.cpp. Specs: docs/player.md (Objects and frame order),
// docs/engine.md (Direct starts), docs/deviations.md (T10, T31).
//
// Was: player_session.cpp

#include "Tools/Play/PlayerSession.h"
#include "Tools/Play/PlayerSessionFiles.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "App/ExeOptions.h"
#include "Network/CoopSession.h"
#include "Tools/Play/CoopLobby.h"
#include "Tools/Play/CoopWorld.h"
#include "Camera/View.h"
#include "CollisionObject/COB.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Perf.h"
#include "MotionLibrary/RigidBody.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/PhysicsWorld.h"
#include "AiNative/AiNativeModifier.h"
#include "Dynamics/DynamicsModifier.h"
#include "FIRe/Manager.h"
#include "Input/Input.h"
#include "FIRe/FIRePlayer.h"
#include "Math/Matrices.h"
#include "NavigationModifier/NavModifier.h"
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
#include "Zones/Zone.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Host::Tools {

namespace {

// How long the direct start waits for the save service to activate (it must be ready before any level object's restore
// callback), and the pause between its polls
constexpr auto kSaveInitTimeout = std::chrono::seconds(10);
constexpr auto kSaveInitPollInterval = std::chrono::milliseconds(1);

// The most session frames runToPlay runs before it gives up on the game flow making a player
constexpr u32 kMaxStartFrames = 600;
constexpr u32 kCoopStartFrames =
    8000;  // (ours, co-op: the frames a session's kit step may wait for the other players' survivors)

// The game flow's states the host looks at (the flow's machine, docs/player.md):
//   0xD .. 0xF and 0x11 (the direct-start state) take the session's loading branch: 0x1019DA00 requests WOR_Reinit at
//   the end of the session loading; 0x14 is play
constexpr i32 kFlowStateLoadingFirst = 0xD;
constexpr i32 kFlowStateLoadingLast = 0xF;
constexpr i32 kFlowStateDirectStart = 0x11;
constexpr i32 kFlowStatePlay = 0x14;

// The windows virtual keys of the debug menu's keys (Platform/Sdl/Keyboard.cpp)
constexpr u8 kVkF10 = 0x79;           // opens and closes the menu
constexpr u8 kVkCloseBracket = 0xDD;  // ]: the same
constexpr u8 kVkOpenBracket = 0xDB;   // [: the pad's LB + RB together (with F9)
constexpr u8 kVkF9 = 0x78;            // F9: the same
constexpr u8 kVkUp = 0x26;
constexpr u8 kVkDown = 0x28;
constexpr u8 kVkLeft = 0x25;
constexpr u8 kVkRight = 0x27;
constexpr u8 kVkReturn = 0x0D;
constexpr u8 kVkSpace = 0x20;
constexpr u8 kVkBackspace = 0x08;
constexpr u8 kVkEscape = 0x1B;

// ZD_CPU_PROFILE's MOTION census: every this many MOTION frames, and the frame from which it lists the entity counts
// that changed
constexpr u32 kMotionProfileInterval = 240;
constexpr u32 kMotionProfileChangesFrom = 1200;

// The number of CAM views (the display entries' views, 0x63C260), and the view flag that keeps one out of the render's
// parameters' update (0x607270)
constexpr u32 kViewCount = 4;
constexpr u32 kViewNoRenderParameters = 0x80;

// The mouse's button 1 (the left one), which FIRe's own mouse feed reads (0x70EB90)
constexpr i64 kFireMouseButton = 1;

}  // namespace

void PlayerSession::setDeterministicRun(bool on) {
    deterministicSaveJobs_ = on;
    LyN::NavigationModifier::nmobClockStepped(on);
}

void PlayerSession::setSoundWorld(LyN::Sound::SoundWorld* world) {
    snf_.setWorld(world);
    if (world) world->setObjects(&objects_);
}

namespace {
// The co-op session of this run, when there is one (PlayerSession::coopSessionSet)
Host::Network::CoopSession* g_coopSession = nullptr;
}  // namespace

// A joining or disconnected guest still needs the lobby pump, but has no world to replicate.
void PlayerSession::coopWorldUpdate() {
    auto* live = g_coopSession && g_coopSession->active() ? g_coopSession : nullptr;
    if (live == coopWorldSession_) return;
    coopWorld_.reset();
    coopWorldSession_ = live;
    if (live) coopWorld_ = std::make_unique<CoopWorld>(objects_, *live);
}

void PlayerSession::coopSessionSet(Host::Network::CoopSession* session) { g_coopSession = session; }

const coop::Session* PlayerSession::coopSession() { return g_coopSession; }

Host::Network::CoopSession* PlayerSession::coopSessionLive() { return g_coopSession; }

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
        prefetchRequested(state);
    });

    // headless loader check; live viewer enables it directly
    if (Gear::switchGet("ZD_ASYNC_LOADING")) enableAsyncLoading();

    // The interfaces the gamecode asks the engine for, by the exe's names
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

    // The exe's launch options the engine and the gamecode read (0x5FEA10, Host/App/ExeOptions.h): 0x607F40 hands the
    // territory of /Region: to the boot environment when one was given (vt+0x14), and /RagdollMaxCount is the physics
    // manager's cap (DAT_00D32700, which physics vt+0x10C answers, 0x645530; a bare option makes it 0)
    const Host::App::ExeOptions& exeOptions = Host::App::exeOptions();
    if (exeOptions.region != -1) bootEnvironment_.territorySet(exeOptions.region);
    if (exeOptions.ragdollMaxCount) motion_.ragdollMaxCount = u32(std::max(*exeOptions.ragdollMaxCount, 0));
    registry_.add("msvcr110::Interface", static_cast<msvcr110::Interface*>(&msvcr110_));  // [I] T335
    // Ours (co-op): the session a --coop-host / --coop-join run made, else the menu's lobby, which stands for the session
    // it makes later (none until then); the lobby itself for the menu's co-op pages
    coopLobby_ = std::make_unique<CoopLobby>();
    registry_.add(coop::kSessionInterface, g_coopSession ? static_cast<coop::Session*>(g_coopSession)
                                                         : static_cast<coop::Session*>(coopLobby_.get()));
    registry_.add(coop::kLobbyInterface, static_cast<coop::Lobby*>(coopLobby_.get()));
    coopWorldUpdate();
    LyN::World::nativesSet(&objects_);  // PTR_DAT_00D32724: the WOR_* natives' world
    objects_.setRenderParams(&renderParams_);
    objects_.setNavigationEditor(&navEditor_);

    // The texture projectors' manager, registered under the name "Interface" (0x609110)
    registry_.add("Interface", static_cast<K3D_TextureProjectorManager*>(&projectors_));

    // FIRe's manager from the kit world _kit_fixe's FireGlobalMng.obj, whose FIR modifier holds
    // FireGlobalMng.fir ([I] by name: the FIR modifier's load isn't traced, docs/deviations.md
    // T35), and its interface (0x607F40 registers it as "FIRe::FIRe_Interface")
    try {
        const u32 firKey = library.keyByName("FireGlobalMng.fir");
        if (!firKey) throw Gear::LoadError("no FireGlobalMng.fir in the archives");
        fire_ = std::make_unique<LyN::FIRe::Manager>(
            library, LyN::FIRe::parseManager(LyN::Resource::Resource(readFile(library, firKey))), "English",
            fireEngineClock);
        fireInterface_ = std::make_unique<LyN::FIRe::Interface>(*fire_);
        registry_.add("FIRe::FIRe_Interface", static_cast<FIRe::FIRe_Interface*>(fireInterface_.get()));
    } catch (const std::exception& error) {
        LOG_WARN("player: no FIRe: %s", error.what());
    }

    LyN::Sound::nativesSet(&slibAi_, &snk_);
    library_ = std::make_unique<LyN::AiNative::Library>(GAMECODE_LIBRARY_FILE, registry_);
    const auto toolsGet = reinterpret_cast<RabbidsToolsGetFn>(library_->symbol(kRabbidsToolsGet));
    tools_ = toolsGet ? toolsGet() : nullptr;
    if (!tools_) throw Gear::LoadError(GAMECODE_LIBRARY_FILE ": no tools interface");

    // The FIR modifier's localizer with the gamecode's FireLocalizer (0x710380), once its classes are
    // registered
    if (fire_) {
        fireLocalizer_.create(classes_, library);
        fire_->setLocalizeHandler(
            [this](const std::vector<std::string>& args) { return fireLocalizer_.localize(args); });
    }

    tools_->localSecondSet(0);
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
        const auto deadline = std::chrono::steady_clock::now() + kSaveInitTimeout;
        while (!tools_->saveServiceReady()) {
            saves_.update();
            tools_->saveServiceStep();
            if (std::chrono::steady_clock::now() >= deadline)
                throw Gear::LoadError("save initialization did not finish");
            std::this_thread::sleep_for(kSaveInitPollInterval);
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
    frameRun(dt, input, true);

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
    if (asyncLoading_ && !kitLoaded_ && !sessionStateAsked_) prepareKitIndex();
    if (!kitLoaded_ && sessionStateAsked_) {
        const auto start = std::chrono::steady_clock::now();
        kitLoad(false);
        LOG_INFO("loading: session kit %.1f ms",
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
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
    const LyN::Input::Input noInput;
    for (startFrames_ = 0; startFrames_ < kMaxStartFrames + (g_coopSession ? kCoopStartFrames : 0) &&
                           !(tools_->flowStateGet() == kFlowStatePlay && spawned());) {
        frameRun(dt, noInput);
        startFrames_++;
        if (onFrame) onFrame(startFrames_);
    }

    if (!spawned())
        throw Gear::LoadError(Gear::format("the game flow made no player (state %#x after %u frames)",
                                           u32(tools_->flowStateGet()), startFrames_));

    // A direct Tower Beach co-op start skips the Swamp mission handoff.
    // Arm the normal M10 sequencer. The catacombs encounter still gates flight.
    if (g_coopSession && !continueOk_ && state_ == library.keyByName("M10_TowerBeachtoTowerSAS1.wog"))
        tools_->missionAct(0, 10, 1);

    // What the player is made of (the actor, the camera, the puppet's fixed part and DYN, the
    // survivor's skeleton)
    const PlayerObjects player = tools_->playerObjectsGet();
    const LyN::Objects::GameObject* actor = gameObject(player.actor);
    const LyN::Objects::GameObject* camera = gameObject(player.camera);
    const LyN::Objects::GameObject* puppet = gameObject(player.puppet);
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
    for (auto& staleLevelPrep : staleLevelPreps_) staleLevelPrep.wait();

    // The objects (and the gamecode's instances on them) go first: their destructors release what
    // they hold of the interfaces declared after them (the paths, the rays); the universe's instance
    // before the library that made it
    // 0x610FD0 / 0x6014C0: unload the level's objects while the persistent
    // kit objects still exist. An active ActivatorEvent's destructor runs its
    // stop triggers (0x1014E330); their target is commonly a kit object.
    if (!levelWorlds_.empty()) {
        objects_.worldsDrop(std::unordered_set<u32>(levelWorlds_.begin(), levelWorlds_.end()));
        objects_.deleteDestroyed();
    }

    objects_.clear();
    objects_.setUniverse(nullptr);
    universe_.reset();
    LyN::Sound::nativesSet(nullptr, nullptr);
    LyN::World::nativesSet(nullptr);
}

void PlayerSession::debugKeysFrame(const LyN::Input::Input& input) {
    // Windows virtual keys (Platform/Sdl/Keyboard.cpp); the buttons are rabbids::DebugInput's
    enum Button : i32 { kUp, kDown, kLeft, kRight, kConfirm, kBack, kStart, kX, kY, kFlyCombo };
    const auto pressed = [&](u8 vk) { return input.vk[vk] && !debugKeysPrev_[vk]; };

    if (pressed(kVkF10) || pressed(kVkCloseBracket)) {  // F10 or ]
        if (tools_->debugMenuActive())
            tools_->debugMenuKey(kStart);
        else
            tools_->debugMenuOpen();
    }

    // [ or F9 held stands for the pad's LB + RB together (the Fly cheat's combination): sent each frame it is held
    if (input.vk[kVkOpenBracket] || input.vk[kVkF9]) tools_->debugMenuKey(kFlyCombo);

    if (tools_->debugMenuActive()) {
        // The keys that move the menu's cursor and confirm or leave it: the arrows and WASD, return and space,
        // backspace and escape
        static const struct {
            u8 vk;
            i32 button;
        } keys[] = {{kVkUp, kUp},          {'W', kUp},           {kVkDown, kDown},      {'S', kDown},
                    {kVkLeft, kLeft},      {'A', kLeft},         {kVkRight, kRight},    {'D', kRight},
                    {kVkReturn, kConfirm}, {kVkSpace, kConfirm}, {kVkBackspace, kBack}, {kVkEscape, kBack}};
        for (const auto& key : keys)
            if (pressed(key.vk)) tools_->debugMenuKey(key.button);
    }

    debugKeysPrev_ = input.vk;
}

void PlayerSession::frame(f32 dt, const LyN::Input::Input& input) {
    if (!created_) return;
    frameRun(dt, input, true);
}

// One frame, in the order of the exe's frame with the draw in line (0x603290 with the K3D device's thread flag +0x3D8 = 0,
// docs/after-finishing/render-thread.md 1.9): TIME's step, the object pass and the rest of the update, the preparation,
// the render's submit rows and the frame's tail. With the hand-over hooks set (frameHooksSet) it is the order of the exe's
// frame with the render thread on (1.2): TIME's step, the hand-over of the last frame's data (the submit rows and the
// hook), the update, the wait for the draw, the tail. The parts are frameStart, frameUpdate, frameSubmit and frameEnd.
// `hooked`: the host's frames (frame, frontEndFrame) take the hooks' order; the session's loading frames (runToPlay) never.
void PlayerSession::frameRun(f32 dt, const LyN::Input::Input& input, bool hooked) {
    frameStart(dt, input);
    if (!hooked || !hooks_.handOver) {
        frameUpdate(dt, false);
        frameSubmit(dt);
        frameEnd();
        return;
    }

    // 0x603290: the first frame hands nothing over (DAT_00D32714); frame 2's start hands frame 1's data over
    LyN::Camera::viewsSubmit();
    if (submitPending_) {
        frameSubmit(dt);
        hooks_.handOver(dt);
    }

    const auto updating = std::chrono::steady_clock::now();
    frameUpdate(dt, true);
    const auto waiting = std::chrono::steady_clock::now();

    // 0x480BE0: the wait for the draw, before the world's tail (0x6014C0 and the loader run with the thread idle)
    if (hooks_.waitFinished) hooks_.waitFinished();
    const auto finishing = std::chrono::steady_clock::now();
    submitPending_ = true;
    frameEnd();
    const auto end = std::chrono::steady_clock::now();
    if (end - updating >= std::chrono::milliseconds(250)) {
        using Milliseconds = std::chrono::duration<double, std::milli>;
        LOG_INFO("slow session frame: update %.1f ms, render wait %.1f ms, world and loader %.1f ms",
                 Milliseconds(waiting - updating).count(), Milliseconds(finishing - waiting).count(),
                 Milliseconds(end - finishing).count());
    }
}

void PlayerSession::submitNow() {
    LyN::Camera::viewsSubmit();
    frameSubmit(0.0f);
}

// TIME's step and what the frame starts with: the NAV attach, the save worker's poll, TIME (0x469930), the input
void PlayerSession::frameStart(f32 dt, const LyN::Input::Input& input) {
    // [I] T31: finish NAV Attach once the selective host load has created NMOB actors.
    // The EXE does both in its world loading walk before the first play frame.
    // Not while an area change's commit is still initialising the new objects (the loader's 5 ms
    // slices, the live window's and ZD_ASYNC_LOADING's path): the NMOBs register their actors as
    // their objects initialise, and an actor-bound mesh attached before that is dropped for want of
    // its actor (NAV Attach, 0xB9F440's check), which took the Ravens Flat lift car's two meshes and
    // every link to them: the shaft zombies had no path to the car (docs/formats/nav.md 4, deviations T31 (3)).
    if (!pendingSwap_) {
        for (auto& modifier : navModifiers_) modifier->attach();
    }

    // Headless runs otherwise execute hundreds of frames before the OS schedules a file worker.
    // Keep the gamecode's operation/delay polls, but finish each worker before its next poll.
    if (deterministicSaveJobs_) saves_.waitForWorker();
    saves_.update();
    if (g_coopSession) {  // ours: the co-op session read, before the frame
        g_coopSession->update(double(dt) * 1000.0);
        for (const std::string& line : g_coopSession->notices()) {
            Gear::trace(Gear::Channel::CoopEvent, "coop %s\n", line.c_str());
            coopLobby_->notice(line);
        }
        g_coopSession->clearNotices();
    }

    // Ours (co-op): the lobby's frame (its messages; a line being typed takes the keys), then the world's link for the
    // session the lobby made or dropped
    LyN::Input::Input frameInput = input;
    coopLobby_->frame(frameInput);
    coopWorldUpdate();

    LyN::Time::frame(dt);
    projectors_.setClock(LyN::Time::TIME_Get());  // [I] the render's clock (+0x33C) taken as TIME's
    if (Gear::debugFeature(Gear::DebugFeature::Menu)) debugKeysFrame(frameInput);
    LyN::Input::set(frameInput);
}

// The update: the object pass, MOTION's step, the queries, the callbacks of the physics' end and the objects' preparation
// (0x63B910). `viewsSubmitted`: the hand-over took the views' copy already (frameRun)
void PlayerSession::frameUpdate(f32 dt, bool viewsSubmitted) {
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
    const bool loadingSession = (flowState >= kFlowStateLoadingFirst && flowState <= kFlowStateLoadingLast) ||
                                flowState == kFlowStateDirectStart;

    // The frame's start (0x603290: 0x63BC00(0, 1) hands the last prepared frame to the K3D_Render thread): the views
    // as they stand are what the later display entries are drawn from, while this pass projects the HUD's icons
    // through them (docs/deviations.md T363)
    if (!viewsSubmitted) LyN::Camera::viewsSubmit();

    {
        Gear::perf::Scope scope(Gear::perf::kObjectPass);
        objects_.pass(dt, loadingSession);
    }

    {
        Gear::perf::Scope scope(Gear::perf::kObjectEnd);
        objects_.endFrame();
    }

    // The physics (0x647E00(1)): MOTION's worlds step (Motion/PhysicsWorld.h) unless the world's pause
    // stopped them (+0x20 / +0x21), then the queries the gamecode queued in the asynchronous
    // context 1 (iface vt+0xFC(1): the zombies' obstacle avoidance rays, read on the next frame,
    // 0x1026FAE0). [I] What runs those in the exe (its worker, 0x87EA90) isn't traced
    {
        Gear::perf::Scope scope(Gear::perf::kMotion);
        if (!objects_.physicsPaused()) motion_.update(dt);
    }

    if (Gear::perf::enabled() && motion_.frame() % kMotionProfileInterval == 0) {
        const auto& entities = motion_.world(0).library().entities();
        size_t bodies = 0;
        std::unordered_map<std::string, size_t> names;

        for (const LyN::MotionLibrary::Entity* entity : entities) {
            bodies += entity->bodies().size();
            names[entity->name()]++;
        }

        Gear::trace(Gear::Channel::Profile, "ZD_CPU_PROFILE motion frame %u entities %zu bodies %zu\n", motion_.frame(),
                    entities.size(), bodies);
        static std::unordered_map<std::string, size_t> previous;
        if (motion_.frame() >= kMotionProfileChangesFrom) {
            for (const auto& [name, count] : names) {
                const size_t old = previous.count(name) ? previous[name] : 0;
                if (count != old)
                    Gear::trace(Gear::Channel::Profile, "ZD_CPU_PROFILE motion entity %s %zu -> %zu\n", name.c_str(),
                                old, count);
            }
        }

        previous = std::move(names);
    }

    {
        Gear::perf::Scope scope(Gear::perf::kQueries);
        physics_.queriesRun(1);
    }

    callbacks_.run(LyN::World::WorldCallbacks::kAfterPhysics);
    objects_.prepare();
}

// The submit rows of the frame (0x63BC00 and the render's step): the STR entries' count, the render parameters of the views,
// the objects' changes, the K3D items' step, SLib's AI and FIRe's players' advance
void PlayerSession::frameSubmit(f32 dt) {
    // The STR entries' times counted down by the frame's dt (0x63BC00 -> 0x4AAF70, after the objects'
    // preparation): the menu pointer's, submitted afresh each frame with 1e-5 s, is drawn this frame
    // and gone at the next count
    LyN::Strings::system().tick(dt);

    // The view's render parameters (0x607270 -> 0x6A6940, in the render's set-up of view 0) at TIME's
    // clock (DAT_00D93A58)
    // with the view's camera for the volumes' weights (0x6ACED0: the render view's +0xB8)
    const auto cameraOf = [](u32 viewIndex) {
        const Gear::Mat4& matrix = LyN::Camera::view(viewIndex)->matrix;
        return Gear::Vec3{matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    };

    renderParams_.viewUpdate(0, LyN::Time::TIME_Get(), cameraOf(0));

    // The later display entries' views (0x63C260 -> 0x607270 for each CAM view making one: without its
    // flag 0x80), the minimap's picture in picture's
    for (u32 viewIndex = 1; viewIndex < kViewCount; viewIndex++) {
        const LyN::Camera::View* view = LyN::Camera::view(viewIndex);
        if (view && !(view->flags & kViewNoRenderParameters))
            renderParams_.viewUpdate(viewIndex, LyN::Time::TIME_Get(), cameraOf(viewIndex));
    }

    // Ours (co-op): a guest sets the host's places on the level's objects after its own pass; the host sends what moved
    // (the link goes on when the pass left the player manager out: a pause, a hold; not while a level is being swapped)
    if (g_coopSession && !pendingSwap_) {
        const i32 flowNow = tools_->flowStateGet();
        const bool loadingNow =
            (flowNow >= kFlowStateLoadingFirst && flowNow <= kFlowStateLoadingLast) || flowNow == kFlowStateDirectStart;
        if (!loadingNow) tools_->coopFrame(dt);
    }
    coopWorldUpdate();  // A quit to the menu can drop the session during the gamecode update.
    if (coopWorld_ && !coopWorldSession_->isHost()) coopWorld_->guestFrame();
    objects_.flush();
    if (coopWorld_ && coopWorldSession_->isHost()) coopWorld_->hostFrame(double(dt) * 1000.0);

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
            const LyN::Input::Input& current = LyN::Input::current();
            LyN::FIRe::Manager::PointerInput pointer;
            pointer.x = current.pointerX;
            pointer.y = current.pointerY;
            pointer.moved = current.mouseX != 0 || current.mouseY != 0;
            pointer.pressed = LyN::Input::IO_MouseButtonJustPressed(kFireMouseButton) != 0;
            pointer.released = LyN::Input::IO_MouseButtonJustReleased(kFireMouseButton) != 0;
            fire_->feedPointer(pointer);
            fire_->advance(dt);
            if (auto* menu = fire_->player(8); menu && menu->player) coopLobby_->updateCampaignIntro(*menu->player);
        }
    }
}

// The world's frame's tail
void PlayerSession::frameEnd() {
    // The world's frame's tail (0x603290), after the draw's wait: the deletion queue (0x6014C0: an object destroyed
    // in a frame is deleted at the end of the next one), then the deferred pauses and the reinit (WOR_Reinit);
    // [I] the loader's commit done
    objects_.deletionRun();
    objects_.worldFrameEnd();
    loading_.frameEnd();
    if (g_coopSession) g_coopSession->flush();  // ours: what the frame sent goes out now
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
                                   if (LyN::Sound::SoundWorld* soundWorld = LyN::Sound::SoundWorld::active())
                                       soundWorld->reinit();
                               });
    else
        objects_.setSoundPause({}, {}, {});
}

const LyN::Sound::SnlModifier* PlayerSession::music() const {
    const u32 key = objects_.library().keyByName("Mng_Music.obj");
    const LyN::Objects::GameObject* object = key ? objects_.kitObject(key) : nullptr;
    return object ? dynamic_cast<const LyN::Sound::SnlModifier*>(object->modifier(LyN::Sound::kComponentMusic, 0))
                  : nullptr;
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

const Gear::Mat4& PlayerSession::viewMatrix() const { return LyN::Camera::view(0)->matrix; }

f32 PlayerSession::fovY() const { return LyN::Camera::view(0)->focal; }

const Gear::Mat4& PlayerSession::puppetMatrix() const { return gameObject(tools_->playerObjectsGet().puppet)->matrix; }

LyN::Objects::GameObject* PlayerSession::puppetObject() const {
    OBJ* puppet = tools_->playerObjectsGet().puppet;
    return puppet ? LyN::Objects::GameObject::from(puppet) : nullptr;
}

const LyN::Dynamics::Dyn& PlayerSession::puppetDyn() const {
    const LyN::Objects::GameObject* puppet = gameObject(tools_->playerObjectsGet().puppet);
    return static_cast<const LyN::Dynamics::Modifier*>(puppet->modifier(LyN::Dynamics::kComponent, 0))->dyn;
}

}  // namespace Host::Tools
