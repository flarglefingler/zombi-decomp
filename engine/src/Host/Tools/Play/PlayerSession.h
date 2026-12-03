#pragma once

#include "Abi/Coop.h"
#include <array>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

#include "Abi/Inspection.h"
#include "BootEnvironment/BootEnvironment.h"
#include "AiNative/Engine.h"
#include "AiNative/LibraryLoading.h"
#include "CRuntime/Msvcr110.h"
#include "AiNative/UniverseConfig.h"
#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "FIRe/Interface.h"
#include "FIRe/Manager.h"
#include "Input/Input.h"
#include "K3D/Scene.h"
#include "K3D/EffectModifier.h"
#include "K3D/RenderParamsManager.h"
#include "K3D/Textures.h"
#include "Camera/View.h"
#include "UserManager/UserManager.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsWorld.h"
#include "NavigationModifier/NavModifier.h"
#include "Navigation/Implementation.h"
#include "Physics/Queries.h"
#include "Sound/SLib/SlibAI.h"
#include "Sound/Snf/Field.h"
#include "Sound/SnkKitModifier.h"
#include "Sound/SnlModifier.h"
#include "Texts/DialogSDK.h"
#include "World/Prefetch.h"
#include "Particles/ParticleModifier.h"
#include "World/WorldGroup.h"
#include "SaveGame/SaveImplementation.h"
#include "Reflection/IdentifiableServices.h"
#include "World/Objects.h"
#include "World/World.h"

namespace LyN::CollisionObject {
class World;
}
namespace LyN::Dynamics {
class Dyn;
}

// The game session as ZOMBI's headless mode and window run it. At start-up it sets up the engine's side (the
// world's objects, the interfaces, the loader) and loads and starts the gamecode library
// (librabbids.dylib, in ZOMBI.app's Contents/Frameworks). The session's start makes the AI universe
// (AiNative/UniverseConfig.h), loads the kit's managers (Mng_Player.obj, MNG_CharactersCycling.obj... [I] by name,
// for the kit worlds _kit_fixe and _kit_interne: docs/deviations.md T10), the level's objects and the
// worlds' own modifiers, as the boot's load of a level state does; their init starts the game flow's
// session (the direct start: docs/gameplay/flow/campaign.md 2), which then runs in the frames:
// loading, the set-up that makes the player, the start that places it, play. The session's start
// runs those frames without input until play. It runs frames through the engine: TIME's dt, the IO
// input, the object pass (the universe first), the old-transform pass, the physics, the world's
// frame end. The view is viewport 0's, as the gamecode's camera sets it.
namespace Host::Network {
class CoopSession;
}

namespace Host::Tools {
class CoopWorld;
class CoopLobby;
}  // namespace Host::Tools

namespace Host::Tools {

class PlayerSession {
    // How many rows of each list the tools ask the gamecode's inspection functions for (Abi/Inspection.h): the size of
    // the buffer, which the call fills as far as it has rows
    static constexpr size_t kFlowEventsMax = 8192;
    static constexpr size_t kDoorsMax = 256;
    static constexpr size_t kLootsMax = 4096;
    static constexpr size_t kPickupsMax = 4096;
    static constexpr size_t kCommodesMax = 64;
    static constexpr size_t kZombiesMax = 2048;
    static constexpr size_t kPlayerZombiesMax = 16;
    static constexpr size_t kLootCallbacksMax = 64;
    static constexpr size_t kGoreEventsMax = 4096;
    static constexpr size_t kStimuliMax = 64;
    static constexpr size_t kShotsMax = 64;
    static constexpr size_t kBulletsMax = 64;
    static constexpr size_t kPafsMax = 256;
    static constexpr size_t kRessourceEntriesMax = 4096;
    static constexpr size_t kRessourceAreasMax = 256;

    // The inventory's looting list: the entries shown (a row each) and the numbers of a row (loot, count, ...)
    static constexpr size_t kLootEntryRows = 8;
    static constexpr size_t kLootEntryColumns = 3;

    // How many FIRe players the tools' mask --fire-players covers (bit n for player n)
    static constexpr u32 kFirePlayerSlots = 10;

    // sequencerDoneSet's default `sequence`: the whole sequencer, not one of its sequences
    static constexpr u32 kWholeSequencer = 0xFFFFFFFFu;

public:
    // collision: the level's collision objects, which the DYN walks on and the ground snap's ray
    // hits (null for none). Throws core::LoadError.
    // fireEngineClock: FIRe's getTimer from the engine's clock from the movies' first frames, which
    // the manager runs as it is made (fireUseEngineClock afterwards is too late for them: T33).
    PlayerSession(const LyN::BigFile::Library& library, LyN::CollisionObject::World* collision,
                  bool fireEngineClock = false);
    ~PlayerSession();

    // Ours (co-op, docs/after-finishing/coop.md 5.6): the session the gamecode gets from the interface registry as
    // "coop::Session" (Abi/Coop.h). Set before the session is made, read when it is; its frame is read at each
    // frame's start and flushed at its end. None (the default) is a single player's run.
    static void coopSessionSet(Host::Network::CoopSession* session);
    // ... and what the window's overlay reads of it (the name tags), null without one
    static const coop::Session* coopSession();
    static Host::Network::CoopSession* coopSessionLive();  // (the same, to send and read: the co-op lobby's chat)
    // ... and the menu's co-op lobby (docs/after-finishing/coop.md 12.25): the gamecode's "coop::Lobby", and its
    // "coop::Session" when no session was set before the player session was made
    CoopLobby& coopLobby() { return *coopLobby_; }

    // Test-only (headless and offscreen runs; docs/engine.md, Headless determinism): what a frame
    // decides doesn't ride on the machine's timing. Each save-file job finishes before the frame
    // that polls it (the worker's thread otherwise finishes it on some later frame), and the NMOB's
    // delayed placement reads the game clock rather than the wall clock (0x462670). The window,
    // which has neither of these, keeps the original's: the worker's pace and the wall clock.
    void setDeterministicRun(bool on);

    // The level state the boot loaded (the loader's current state: the --wog's key, or a world list's
    // first world [I]) and its worlds, whose own modifiers the session's start loads (in this order);
    // the objects its load leaves in the loader's table, which a lookup by key finds
    // (wor::loadedObjects; not known for a world list's)
    void setLevelState(u32 state, const std::vector<u32>& worlds);

    // The worlds the host built the level from (the scene, the collision, the navigation: the state's
    // slot 0, or more with ZOMBI --all-slots or a world list), which an area change keeps or drops;
    // the state's worlds by default
    void setLevelWorlds(const std::vector<u32>& worlds) { levelWorlds_ = worlds; }

    // The area change (docs/gameplay/flow/streaming.md 4): the loader's commit of another level state
    // (wor::Loading, Abi/Loading.h) swaps the level here (PlayerSessionLevel.cpp): the worlds the new
    // state doesn't name in any slot dropped with their objects, own modifiers and navigation, the
    // scene, collision and sectors built again for the kept and the new slot-0 worlds, the new worlds'
    // objects, own modifiers and navigation loaded. [I] A whole rebuild of the host's level
    // (docs/deviations.md T80). `changed`: the host's views of the new scene (its
    // renderer, its sound world), after the swap; the previous scenes and collisions are kept for the
    // session's life (the host's views and the destroyed objects' links point into them until the
    // frame's end)
    void setLevelChanged(std::function<void(const LyN::K3D::Scene&, LyN::CollisionObject::World&)> changed) {
        levelChanged_ = std::move(changed);
    }

    // Live renderer cache preparation while the loading screen is still active. Return true when
    // all assets are ready; headless tools leave this unset.
    void setLevelPrepared(std::function<bool(const LyN::K3D::Scene&, u64)> prepare) {
        levelPrepared_ = std::move(prepare);
    }

    // The live viewer's loader worker prepares scene/collision while the old world and loading
    // screen keep updating, and the idle loader walks the later slots ahead (the prefetch, wor::Prefetch; ZD_PREFETCH=0
    // off). Deterministic headless tools use the original synchronous host path.
    void enableAsyncLoading();

    // A test hook (--play-load): the request and commit the gamecode's loading manager makes for a level
    // state (wor::Loading, Abi/Loading.h), at once, for the synchronous host path. False when the
    // loader didn't commit it (the worker's loads need the loader's frames).
    bool levelRequest(u32 state);

    // The level state loaded now (the boot's, then an area change's)
    u32 levelState() const { return state_; }
    const std::vector<u32>& levelWorlds() const { return levelWorlds_; }

    // The session's start, once, in two steps: the load (the universe, the kit's managers, the level's
    // objects, the worlds' modifiers' instances; `start`: playerStartSet's test switch,
    // Abi/Inspection.h, null the game's), then the run to play (the worlds' modifiers' init, then frames of
    // `dt` without input until the game flow is in play, state 0x14, at most 600). The tools' test
    // switches that act before the first frame (ZOMBI --headless --zplace, --zapply) go between the two.
    // The run logs what the player is made of. Throws core::LoadError (no universe, no player).
    // `onFrame` (tools' logs): after the worlds' modifiers' init (0) and after each frame (1...)
    void startSession(const Gear::Mat4* start = nullptr);

    // Retail's no-state boot: make the universe without taking in a level
    // state. Its flow requests m_OutgameWog on entering state 8.
    void startFrontEnd();
    void frontEndFrame(f32 dt, const LyN::Input::Input& input);

    // The BootSequence (the retail boot's logos) the gamecode's user wait asks about (0xB95950)
    void bootSequenceSet(const LyN::BootEnvironment::BootSequence* sequence) { bootEnvironment_.sequenceSet(sequence); }
    void runToPlay(f32 dt, const std::function<void(u32)>& onFrame = {});

    // How many frames the start ran
    u32 startFrames() const { return startFrames_; }
    void setPadRumbleOutput(std::function<void(i32, u16, u16, u32)> output) {
        pads_.rumbleOutputSet(std::move(output));
    }

    // The gamecode put the cursor at the window's centre (the player controller's 0x10004500, while
    // the keyboard input's +0x428 holds the mouse) since the last call
    bool cursorCentredTake() { return pads_.cursorCentredTake(); }

    // The local time's second the gamecode reads (Abi/Inspection.h): fixed (the default: 0, so a run is
    // reproducible) or -1 for the clock's. Before startSession.
    void setLocalSecond(i32 second) { tools_->localSecondSet(second); }
    bool sessionStarted() const { return created_; }

    // The game flow's current state (-1 without the universe) and its events since the last call
    // (Abi/Inspection.h)
    i32 flowState() const { return tools_->flowStateGet(); }

    // The developer features (ZD_DEBUG, Host/DebugFeatures): the developer pause opened, a menu key
    // pressed, whether a menu holds the screen and the last frame's text
    bool debugMenuOpen() { return tools_->debugMenuOpen(); }

    // The keys of the developer menus (ZD_DEBUG=menu) read off a frame's input: F10 or ] opens the
    // developer pause (and leaves it), the arrows and W A S D, Return or Space, Backspace or Esc press the
    // pad buttons the DLL's pages read ([I], docs/deviations.md T346)
    void debugKeysFrame(const LyN::Input::Input& input);
    void debugMenuKey(i32 button) { tools_->debugMenuKey(button); }
    bool debugMenuActive() { return tools_->debugMenuActive(); }
    i32 debugTextGet(DebugTextLineReport* out, i32 max) { return tools_->debugTextGet(out, max); }

    // The developer menus' rows by name (the host's console, ZD_CONSOLE, Host/Console): the list, and a press as
    // the page's confirm runs it (Abi/Inspection.h, Rabbids/UserInterface/Menus/DeveloperRows.h)
    i32 developerRowsGet(DeveloperRowReport* out, i32 max) { return tools_->developerRowsGet(out, max); }
    bool developerRowPress(const char* group, const char* word, const char* value, char* answer, i32 answerSize) {
        return tools_->developerRowPress(group, word, value, answer, answerSize);
    }
    void saveContinueSet(u32 slot) { pendingContinue_ = slot; }
    void testSurvivalSet(bool on) { tools_->testSurvivalSet(on); }
    void testChickenSet(bool on) { tools_->testChickenSet(on); }

    // The direct-start fixture (docs/engine.md, Direct starts): the new profile begins past the M01
    // opening as a save made after it holds it, LD_MissionObj_SEQ_M01's sequence 16 ('cine
    // rebirth': Test_AlwaysTrue, then the player start moved and CineEVT_RTC_Rebirth_FirstSurvival
    // switched on) done in the Safe House map's (1) world record; and past John Doe's handover, the
    // only way M01 gives the Browning the tools hand out: CineEVT_RTC_SafeHouse_M01_BOB (m_Save,
    // start test Test_IsItemInInventory item 1) done. openingDoneSet before
    // startSession applies it where a continue's slot is read, before the level's objects read
    // their records; openingDone applies it again (after a profile fixture, which makes the new
    // profile again).
    void openingDoneSet() { pendingOpening_ = true; }
    void openingDone();

    // ... and past M01's generator (ZOMBI --headless --generator, ZOMBI --play-generator): the record a
    // save made after it holds for the lighting, CineEVT_M01_GenOn's (m_Save) done. The generator
    // (rabbids::InteractiveObjects) and CineEVT_M01_LumOff (no m_Save) have none, so the load runs
    // as a continue's does: GenOn's init takes the bypass (0x1014E500 -> 0x1024E330), switching
    // CineEVT_M01_GenOnNoBlink on, which lights the room. Set before startSession; openingDone
    // writes it with the opening's records.
    void generatorDoneSet() { generatorDone_ = true; }

    // ... and a sequencer (a level object by name) of a map's record complete, as a save made after
    // it ran holds it (--seq-done MAP,NAME): its init replays the whole-sequencer bypass
    // (0x10248CA0 -> 0x1024E330). With a sequence (--seq-done MAP,NAME,SEQUENCE) only that sequence's saved
    // bit is set, and the init replays that sequence's own m_Skip. Applied by openingDone with the opening's records
    void sequencerDoneSet(i32 map, std::string name, u32 sequence = kWholeSequencer) {
        sequencersDone_.emplace_back(map, std::move(name), sequence);
    }

    bool saveContinueSucceeded() const { return continueOk_; }

    // The save's difficulty (ZOMBI --headless prints it when it isn't Normal)
    bool difficultyGet(bool* easy, bool* survivor) const { return tools_->saveDifficultyGet(easy, survivor); }
    bool bedUse(u32 objectKey) { return tools_->bedUse(objectKey); }
    i32 playerZombieLootTake() { return tools_->playerZombieLootTake(); }
    SurvivorLook survivorLook() const { return tools_->survivorLookGet(); }
    void torchFull() { tools_->torchFull(); }
    std::vector<FlowEvent> flowEvents() const {
        std::vector<FlowEvent> out(kFlowEventsMax);
        out.resize(size_t(tools_->flowEventsGet(out.data(), i32(out.size()))));
        return out;
    }

    // Tools: the music, _kit_interne's Mng_Music.obj's SNL modifier (Sound/SnlModifier.h); null
    // before the kit is in
    const LyN::Sound::SnlModifier* music() const;

    // The spawn's place: the object named `name` among the worlds' objects (Player_Start_LD for
    // the Safe House room; docs/player.md, Spawn). Its world matrix, or nullopt.
    static std::optional<Gear::Mat4> findStart(const LyN::BigFile::Library& library, const std::vector<u32>& worldKeys,
                                               std::string_view name);

    // The viewer's teleport (the player placed with its feet at the matrix, facing its sight, its DYN
    // stopped).
    void teleport(const Gear::Mat4& to) { tools_->playerTeleport(&to); }

    // The game flow may still report its previous spawn during 0x601BC0's
    // actor-copy sweep. Host UI commands need a live puppet before reading it.
    // [I, T103] The host query is stricter than the gamecode's internal flag.
    bool spawned() const { return tools_->playerSpawned() && puppetObject() != nullptr; }

    // One frame with TIME's dt (the caller clamps it) and this frame's input; nothing before the
    // session's start.
    void frame(f32 dt, const LyN::Input::Input& input);

    // The order of the exe's frame with the render thread on (docs/after-finishing/render-thread.md 1.2): with `handOver`
    // set, frame and frontEndFrame run TIME's step, then the hand-over of the last frame's data (the submit rows, then this
    // hook, which gives the host's items to the renderer and hands the frame over), then the update, then `waitFinished`
    // (the wait for the draw), then the frame's tail. The first frame hands nothing over. Without hooks (the default) the
    // frame is the exe's order with the draw in line: update, submit rows, tail, and the host draws afterwards.
    struct FrameHooks {
        std::function<void(f32 dt)> handOver;
        std::function<void()> waitFinished;
    };

    void frameHooksSet(FrameHooks hooks) {
        hooks_ = std::move(hooks);
        submitPending_ = false;
    }

    // The exe's "render now" (0x6208B0): the data of the frame last run handed over at once, with no time passing (the
    // submit rows with dt 0), for the last frame's draw and a loading screen's
    void submitNow();

    // A frame the host did not run through the hooks (the logos, the free camera) leaves no data to hand over at the next one
    void submitDiscard() { submitPending_ = false; }

    // The view (viewport 0): the camera object's matrix (X right, Y the view, Z up; the eye) and
    // the vertical field of view (rad).
    const Gear::Mat4& viewMatrix() const;
    f32 fovY() const;

    // The puppet's object: its matrix (the feet; X right, Y the sight, Z up) and its DYN.
    const Gear::Mat4& puppetMatrix() const;

    // The player's actor object (another one after a rebirth's set-up), null before the spawn
    void aimSnapVector(const AimSnapCase& snapCase, f32 out[2]) { tools_->aimSnapVector(snapCase, out); }
    const void* playerActor() const { return tools_->playerObjectsGet().actor; }
    const LyN::Dynamics::Dyn& puppetDyn() const;

    // The puppet's object, whose action kit and skeleton the headless mode's --anim reads.
    LyN::Objects::GameObject* puppetObject() const;

    // The scanner's pad model (GPE_DRC.obj, the scanner application's m_scannerObject), null when
    // it wasn't loaded; the headless mode's --view reads where it is in the view
    const LyN::Objects::GameObject* scannerPad() const { return scannerPad_; }

    // The light items the objects registered (the torch's), for the renderer
    // (render::Renderer::setLightItems), as they are after the last frame.
    const std::vector<LyN::K3D::LightItem>& lightItems() const;

    // The visual items the objects registered (the first-person body's parts), for the renderer
    // (render::Renderer::setVisualItems), as they are after the last frame.
    const std::vector<LyN::K3D::VisualItem>& visualItems() const;

    // Those whose viewport bits a view with these masks takes (wor::Objects::visualItems)
    const std::vector<LyN::K3D::VisualItem>& visualItems(u32 required, u32 excluded) const;

    // The particle systems the objects registered (the effects the gamecode duplicated), for the
    // renderer (render::Renderer::setRuntimeParticles), as they are after the last frame.
    const std::vector<LyN::Particles::ParticleItem>& particleItems() const;
    const std::vector<LyN::K3D::TrailItem>& trailItems() const;
    const std::vector<const LyN::K3D::EffectModifier*>& effectItems() const;

    // The world's GPU sprite packs (the shape sprite generators' splashes), for the renderer
    // (render::Renderer::setSpritePacks), which drops a drawn pack's expired sprites
    LyN::K3D::SpritePackManager* spritePacks() { return &objects_.spritePacks(); }
    const std::vector<LyN::Events::EventVideoFrame>& eventVideoFrames() const;

    // Inspection: EVE_PlayAll (0x772760) on a placed event object's class-13
    // modifier. The real campaign starts these through ActivatorEvent.
    bool eventPlay(const LyN::BigFile::Library& library, const std::string& object);

    // Inspection: apply a placed rabbids::ActivatorEvent object, letting its
    // gamecode state machine start the EVE modifier on the next frame.
    bool eventActivate(const LyN::BigFile::Library& library, const std::string& object);

    // The level objects the world runs (the doors), for the renderer
    // (render::Renderer::setObjectPlacements), as they are after the last frame.
    const std::vector<LyN::K3D::ObjectPlacement>& placements() const { return objects_.placements(); }

    // The object pass's sector gate (0x602FE0) for the preparation of the scene's particle systems, which the world
    // doesn't run as objects (vfx::ParticleWorld::prepare): the sectors the player has raised
    LyN::Particles::ParticleWorld::SectorGate sectorGate() const {
        return [this](const LyN::K3D::SectorList& sectors, u32 control) {
            return objects_.sectorsActive(sectors, control);
        };
    }

    // The engine's world (tools: ZOMBI --headless --doors reads the doors' objects).
    const LyN::World::Objects& objects() const { return objects_; }

    // The engine's physics::Interface (tools: ZOMBI --headless --ray casts its probes through it).
    physics::Interface& physics() { return physics_; }

    // The loaded sectors, which the objects are placed in (wor::Objects::setSectors).
    void setSectors(const LyN::K3D::SectorSystem* sectors) {
        objects_.setSectors(sectors);
        projectors_.setSectors(sectors);
    }

    // The first level's render-parameter volumes (the scene's; the later levels' come with their commit,
    // levelSwap), which the render parameters' update weights at each view's camera for the composite
    void setLevelRenderParams(const std::vector<LyN::K3D::SceneRenderParams>& renderParams) {
        renderParams_.setVolumes(renderParams);
    }

    // The texture projectors the gamecode made (the effects' decals; K3D/Textures.h),
    // for the renderer (render::Renderer::setTextureProjectors), as they are after the last frame.
    std::vector<LyN::K3D::TextureProjector> textureProjectors() const { return projectors_.projectors(); }

    // The render parameters' view 0 (the TV's) after the last frame's update (K3D/RenderParamsManager.h):
    // each parameter group's block and cross-fade, for the renderer (render::Renderer::setRenderParams)
    const LyN::K3D::RenderParamsManager::View& renderParams() const { return renderParams_.view(0); }

    // The render parameters' volumes in the list (the objects' blocks, K3D/RenderParamsManager.h) and the level's in all
    size_t activeRenderVolumes() const { return renderParams_.activeVolumeCount(); }
    size_t renderVolumes() const { return renderParams_.volumeCount(); }

    // A later display entry's (views 1 to 3, updated each frame for the views that make one: without
    // the CAM view's flag 0x80)
    const LyN::K3D::RenderParamsManager::View& renderParams(u32 index) const { return renderParams_.view(index); }

    // The level's objects with a gamecode instance (k3d::Scene::aiObjects): startSession loads those
    // whose class the gamecode implements into the world, after the kit's managers
    // (wor::Objects::loadLevel; the crouch areas and obstacles). `placed`: every object the level
    // placed (k3d::Scene::placedObjects), which the world takes in when the gamecode names one
    // (wor::Objects::levelObject: a door lock's commode). `zones`: the level's objects with a zone
    // and no gamecode instance (k3d::Scene::zoneObjects), which startSession takes in after them
    // (wor::Objects::loadLevelZones: the zombies' crawl zones).
    void setLevelObjects(const std::vector<LyN::K3D::SceneAiObject>* objects,
                         const std::vector<LyN::K3D::SceneAiObject>* placed = nullptr,
                         const std::vector<LyN::K3D::SceneAiObject>* zones = nullptr,
                         const std::vector<LyN::K3D::SceneAiObject>* events = nullptr) {
        levelObjects_ = objects;
        levelZones_ = zones;
        levelEvents_ = events;
        levelPlaced_ = placed;
        objects_.setPlaced(placed);
    }

    // The level state's navigation: its worlds' .nav world modifiers, loaded in the worlds' order
    // as the world load does (NavigationModifier/NavModifier.h), whose master navmeshes navigation::Interface (in the
    // registry since the start) paths over.
    void loadNavigation(const std::vector<u32>& worldKeys);
    LyN::Navigation::Implementation& navigation() { return navigation_; }
    const LyN::Navigation::Implementation& navigation() const { return navigation_; }

    // MOTION's manager, its worlds and the run-time objects' entities in them (tools)
    const LyN::Motion::Physics& motion() const { return motion_; }

    // [I] The level's MOTION components whose objects the engine's world doesn't run (the scene's,
    // docs/deviations.md T22, T51 (1)): those whose bodies are all static and whose object has no
    // gamecode instance become entities in world 0 now, so the bodies (a ragdoll's, a prop's) have
    // the level to land on (the run-time objects make their own); the others without a gamecode
    // instance (the props, a body of theirs moving or keyframed) are kept for startSession, which
    // takes their objects into the world after the zones (wor::Objects::loadLevelBodies), so their
    // write-back moves them and the scene's draws follow
    void setLevelMotion(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneMotionObject>& objects,
                        const std::set<u32>* runOverride = nullptr);

    // The sound system the gamecode's sounds play in (slib::ai, snk::Interface and the SND_*
    // natives); null: none play. The caller updates it (with the listener) after each frame.
    void setSound(LyN::Sound::System* system);

    // The sound world whose fields the gamecode's doors open and close (snf::Interface); null: no
    // field (the doors find no bind). The caller updates it after each frame.
    void setSoundWorld(LyN::Sound::SoundWorld* world);

    // Tools: the sound instances the gamecode started since the last call.
    std::vector<LyN::Sound::System::InstanceId> takeStartedSounds() { return slibAi_.takeStarted(); }

    // The gamecode's state, and an action held in the last frame (Abi/Inspection.h).
    PlayerState state() const { return tools_->playerStateGet(); }

    // The doors the gamecode runs (in its doors list once they updated), for ZOMBI --headless --doors.
    std::vector<DoorState> doors() const {
        std::vector<DoorState> out(kDoorsMax);
        out.resize(size_t(tools_->doorsGet(out.data(), i32(out.size()))));
        return out;
    }

    // The loot containers and the inventory's looting, for ZOMBI --headless --loot.
    struct LootRows {
        std::vector<LootState> loots;
        bool looting = false;
        i32 count = 0;
        i32 entries[kLootEntryRows][kLootEntryColumns] = {};
    };

    LootRows loots() const {
        LootRows rows;
        rows.loots.resize(kLootsMax);
        rows.loots.resize(size_t(
            tools_->lootsGet(rows.loots.data(), i32(rows.loots.size()), &rows.looting, &rows.count, rows.entries)));

        return rows;
    }

    // The pickups, for ZOMBI --headless --pickups.
    std::vector<PickupState> pickups() const {
        std::vector<PickupState> out(kPickupsMax);
        out.resize(size_t(tools_->pickupsGet(out.data(), i32(out.size()))));
        return out;
    }

    // The doors' commodes, for ZOMBI --headless --commodes.
    std::vector<CommodeState> commodes() const {
        std::vector<CommodeState> out(kCommodesMax);
        out.resize(size_t(tools_->commodesGet(out.data(), i32(out.size()))));
        return out;
    }

    // The zombie spawners and their zombies, for ZOMBI --headless --zombies.
    std::vector<ZombieState> zombies() const {
        std::vector<ZombieState> out(kZombiesMax);
        out.resize(size_t(tools_->zombiesGet(out.data(), i32(out.size()))));
        return out;
    }

    // Every zombie actor the world holds, alive or dead, held by a spawner or not (--ragdoll-slots).
    std::vector<ZombieState> actors() const {
        std::vector<ZombieState> out;
        for (const auto& object : objects_.all()) {
            if (object->destroyed) continue;
            ZombieState state;
            if (tools_->zombieInspect(object.get(), &state)) out.push_back(state);
        }

        return out;
    }

    // Include corpses no longer held by their spawners, using the world's live objects.
    std::vector<ZombieState> corpses() const {
        std::vector<ZombieState> out;
        for (const auto& object : objects_.all()) {
            if (object->destroyed) continue;
            ZombieState state;
            if (tools_->zombieInspect(object.get(), &state) && state.health <= 0) out.push_back(state);
        }

        return out;
    }

    std::vector<ZombieState> playerZombies() const {
        std::vector<ZombieState> out(kPlayerZombiesMax);
        out.resize(size_t(tools_->playerZombiesGet(out.data(), i32(out.size()))));
        return out;
    }

    bool held(u32 action) const { return tools_->actionHeld(action); }

    // ZOMBI --headless --paf: a paf sent to the player (Abi/Inspection.h)
    void playerPaf(u32 type, f32 damage, i32 f2C = 0, f32 fromDegrees = NAN) {
        tools_->playerPafSend(type, damage, f2C, fromDegrees);
    }

    // ZOMBI --headless --zpaf: a paf from the player to the nearest zombie (Abi/Inspection.h)
    bool zombiePaf(u32 type, f32 damage, i32 weaponType, i32 part) {
        return tools_->zombiePafSend(type, damage, weaponType, part);
    }

    // ZOMBI --headless --zreset: the nearest zombie's reset, its special flags before and after in `text`
    // (Abi/Inspection.h)
    bool zombieReset(char* text, i32 size) { return tools_->zombieReset(text, size); }

    // ZOMBI --headless --loot-callbacks / --gamertag (Abi/Inspection.h)
    std::vector<LootCallbackState> lootCallbacks() const {
        std::vector<LootCallbackState> out(kLootCallbacksMax);
        out.resize(size_t(tools_->lootCallbacksGet(out.data(), i32(out.size()))));
        return out;
    }

    bool gamerTag(char* text, i32 size) { return tools_->gamerTagGet(text, size); }
    bool objectPaf(OBJ* object, u32 type, f32 damage, i32 weaponType, i32 part = -1) {
        return tools_->objectPafSend(object, type, damage, weaponType, part);
    }

    // ZOMBI --headless --zplace, ZOMBI --play-zplace: the zombie spawners whose object's name contains
    // `name` moved to `pos`, facing `yawDeg` (degrees from +X, up Z), before they spawn: the
    // spawner reads its object's position and sight when it spawns (0x1023D390). A test switch
    // (docs/deviations.md 7); how many were moved.
    int spawnerPlace(const LyN::BigFile::Library& library, const std::string& name, Gear::Vec3 pos, f32 yawDeg);

    // ZOMBI --headless --zapply, ZOMBI --play-zapply: the zombie spawners whose object's name contains
    // `name` applied and rendered, as a script starts one (a sequencer's Exec_GaoControlFlagSet with
    // mode 1, docs/gameplay/zombies.md 3.1), so a spawner that waits for its script spawns. A test
    // switch (docs/deviations.md 7); how many were applied.
    int spawnerApply(const LyN::BigFile::Library& library, const std::string& name);

    // ZOMBI --headless --mission: a mission exec (Abi/Inspection.h missionAct, a test switch)
    bool missionAct(i32 action, i32 mission, i32 objective) { return tools_->missionAct(action, mission, objective); }

    bool mountedWeapon(OBJ* object, MountedWeaponState* out) const { return tools_->mountedWeaponGet(object, out); }

    bool testAreaChange(u32 state, i32 map) { return tools_->testAreaChange(state, map); }
    bool ladder(OBJ* object, LadderState* out) const { return tools_->ladderGet(object, out); }
    bool c4(OBJ* object, C4State* out) const { return tools_->c4Get(object, out); }
    bool mine(OBJ* object, MineState* out) const { return tools_->mineGet(object, out); }
    bool destructible(OBJ* object, DestructibleState* out) const { return tools_->destructibleGet(object, out); }

    bool explosion(OBJ* object, ExplosionState* out) const { return tools_->explosionGet(object, out); }
    WeatherInfo weather() const { return tools_->weatherGet(); }
    bool weatherSet(i32 target) { return tools_->weatherSet(target); }

    // The resources manager's lists and scanned areas (empty, false without the manager)
    bool ressources(std::vector<RessourceState>& entries, std::vector<i32>& areas, bool& dealt, i32& place) const {
        entries.resize(kRessourceEntriesMax);
        areas.resize(kRessourceAreasMax);
        i32 scanned = 0;
        const i32 entryCount = tools_->ressourcesGet(entries.data(), i32(entries.size()), areas.data(),
                                                     i32(areas.size()), &scanned, &dealt, &place);

        entries.resize(size_t(entryCount < 0 ? 0 : entryCount));
        areas.resize(size_t(scanned));
        return entryCount >= 0;
    }

    // ZOMBI --headless --subtitles: the dialogues' subtitles shown (Abi/Inspection.h subtitlesShow, a test switch)
    bool subtitlesShow(bool show) { return tools_->subtitlesShow(show); }

    // ZOMBI --headless --custom-bits: the level object `name`'s custom bits |= set, then &= ~clear, as
    // OBJ_CustomBitsSet does (a test switch for what its interaction does, docs/deviations.md 7);
    // false without the object
    bool customBitsSet(const LyN::BigFile::Library& library, const std::string& name, u32 set, u32 clear);

    // ZOMBI --headless --mdf-active: the level object `object`'s (a name, or a hex key: several objects share a
    // name) modifier of component class `type` and rank `rank` (OBJ_MDFGet's) switched on or off, as
    // MDF_ControlApplySet does (Exec_MdfActive: a test switch for a cinematic's stop exec,
    // docs/deviations.md 7); false without the object or the modifier
    bool mdfActive(const LyN::BigFile::Library& library, const std::string& object, i32 type, i32 rank, bool on);

    // ZOMBI --headless --zone-pairs: the level object `object`'s zones (component class 0x13, every rank) as
    // the gamecode's queries see them (zde::World::overlapObjects, at most 32): one line each, the zone's
    // body position in the Zde world and the keys of the objects its pairs hold; empty without the object
    std::string zonePairs(const LyN::BigFile::Library& library, const std::string& object);
    bool objectApply(const LyN::BigFile::Library& library, const std::string& object, bool on, bool initial = false);

    // ZOMBI --headless --call: a script method called by hand (Abi/Inspection.h scriptMethodCall) on the level object
    // `object` (a name, or a hex key); its result, -2 without the AI instance, -3 without the method, -4 without
    // the object. `argument1` is the stock's second word, `stockObject` the level object named at +0x28
    i32 scriptMethodCall(const LyN::BigFile::Library& library, const std::string& object, const std::string& className,
                         i32 rank, const std::string& method, u32 argument, u32 argument1 = 0,
                         const std::string& stockObject = {});

    // --play-light: the level object `object`'s light modifier's multiplier set (MDF_Setf 1, 0x7E8750), as the gamecode
    // sets a lamp's; a test switch for a light that loads at 0 and is raised (docs/deviations.md T167); false without
    // the object or its light
    bool lightMultiplierSet(const LyN::BigFile::Library& library, const std::string& object, f32 multiplier);

    // ZOMBI --headless --omniscient: a spawner's zombie made omniscient (Abi/Inspection.h)
    bool zombieOmniscient(OBJ* spawner) { return tools_->zombieOmniscientSet(spawner); }

    // --eval-triggers: the activation triggers of the named sequencer run once (-2: no such object)
    i32 sequencerTriggersRun(const LyN::BigFile::Library& library, const std::string& object, i32 sequence,
                             bool execution);
    int spawnerEvolved(const LyN::BigFile::Library& library, const std::string& name);

    // --zroam: the matching spawners' next zombie takes this m_RoamingRadius (a test switch)
    int spawnerRoamingRadius(const LyN::BigFile::Library& library, const std::string& name, f32 radius);

    // --zitem: the matching spawners' next zombie carries this item in its loot (a test switch)
    int spawnerItem(const LyN::BigFile::Library& library, const std::string& name, i32 type, i32 count);
    void criticalRollForce(bool on) { tools_->criticalRollForce(on); }

    // ZOMBI --headless --give / ZOMBI --play-give NAME[,clip[,reserve]]: the weapon entity NAME given
    // to the player through the inventory, its clip (full when left out) and its ammunition's
    // reserve in the slots after it (none when left out; Abi/Inspection.h, docs/deviations.md 7). False
    // when NAME isn't a weapon entity.
    bool weaponGive(const LyN::BigFile::Library& library, const std::string& spec);

    // ZOMBI --headless --profile / ZOMBI --play-profile: the save's player state the actor's first spawn
    // loads into the inventory (docs/gameplay/inventory.md 3.3), read from rabbids_Universe.reflx's
    // save manager: "rebirth" its m_RebirthState, "new" its m_DefaultProfile's player's state. Before
    // the spawn. False for another name or missing template.
    bool inventoryProfile(const LyN::BigFile::Library& library, const std::string& name);

    // The console's give_item, ZOMBI --headless --give-item: an item given as a script's
    // Exec_InventoryAddItem gives it (Abi/Inspection.h)
    bool inventoryItemGive(i32 type, i32 count, i32 countMax = -1) {
        return tools_->inventoryItemGive(type, count, countMax);
    }

    bool drcLevelSet(i32 level) { return tools_->drcLevelSet(level); }
    InventoryInfo inventory() const { return tools_->inventoryGet(); }
    DrcInfo drc() const { return tools_->drcGet(); }
    PlayerScore score() const { return tools_->playerScoreGet(); }

    // ZOMBI --headless --macro-map, --shortcut (Abi/Inspection.h)
    MacroMapInfo macroMap() const { return tools_->macroMapGet(); }
    CctvInfo cctv() const { return tools_->cctvGet(); }
    WorkbenchInfo workbench(u32 benchKey) const { return tools_->workbenchGet(benchKey); }
    bool shortcutDiscover(i32 id) { return tools_->shortcutDiscover(id); }

    // ZOMBI --headless --matanim, ZOMBI --play-matanim: a material animation channel switched on a
    // target's visuals (0 the nearest zombie, 1 the weapon in use; Abi/Inspection.h), and the clock,
    // threshold and opacity of its first level that's on. A test switch (docs/deviations.md 7).
    i32 matAnimChannelSet(i32 target, i32 channel, bool on) { return tools_->matAnimChannelSet(target, channel, on); }

    bool matAnimChannelGet(f32 out[3]) const { return tools_->matAnimChannelGet(out); }

    // The effects' events since the last call (ZOMBI --headless --gore)
    std::vector<GoreEvent> goreEvents() const {
        std::vector<GoreEvent> out(kGoreEventsMax);
        out.resize(size_t(tools_->goreEventsGet(out.data(), i32(out.size()))));
        return out;
    }

    // The game material under the player and the radius of its noise (ZOMBI --headless --surface)
    void surface(i32* material, f32* noiseRadius) const { tools_->playerSurfaceGet(material, noiseRadius); }

    // The stimuli the weapons' shots emitted since the last call
    std::vector<StimulusInfo> stimuli() const {
        std::vector<StimulusInfo> out(kStimuliMax);
        out.resize(size_t(tools_->stimuliGet(out.data(), i32(out.size()))));
        return out;
    }

    // The fire-arms' presses and shots since the last call (ZOMBI --headless --melee)
    std::vector<ShotInfo> shots() const {
        std::vector<ShotInfo> out(kShotsMax);
        out.resize(size_t(tools_->shotsGet(out.data(), i32(out.size()))));
        return out;
    }

    // The bullets' launches, impacts and SFX requests since the last call (ZOMBI --headless --melee)
    std::vector<BulletInfo> bullets() const {
        std::vector<BulletInfo> out(kBulletsMax);
        out.resize(size_t(tools_->bulletsGet(out.data(), i32(out.size()))));
        return out;
    }

    // The pafs the gamecode sent since the last call (ZOMBI --headless --melee)
    std::vector<PafInfo> pafs() const {
        std::vector<PafInfo> out(kPafsMax);
        out.resize(size_t(tools_->pafsGet(out.data(), i32(out.size()))));
        return out;
    }

    // FIRe (docs/formats/fire.md 8): the manager of the .fir's players, which the gamecode drives
    // through FIRe::FIRe_Interface (in the registry since the start); the frame advances them
    // (the render's step, 0x4C1050 -> 0x62A9A0), the renderer draws fireDrawn(0)'s (0x62A6D0).
    // Null when FireGlobalMng.fir can't be loaded.
    LyN::FIRe::Manager* fire() { return fire_.get(); }
    std::vector<LyN::FIRe::Player*> fireDrawn(i16 display) {
        return fire_ ? fire_->drawn(display) : std::vector<LyN::FIRe::Player*>{};
    }

    bool quitRequested() const { return displays_.quitRequested(); }
    void displayModesSet(std::vector<std::pair<u32, u32>> modes) { displays_.modesSet(std::move(modes)); }
    bool displayPresentationTake(u32& width, u32& height, bool& fullscreen, bool& vsync) {
        return displays_.presentationTake(width, height, fullscreen, vsync);
    }

    f32 displayGamma() const { return displays_.gamma(); }

    // Tools: FIRe's players drawn, bit n player n (ZOMBI --headless --fire-players)
    u32 fireDrawnMask() {
        u32 mask = 0;
        for (u32 i = 0; fireInterface_ && i < kFirePlayerSlots; i++)
            if (fireInterface_->playerDrawnGet(i)) mask |= 1u << i;
        return mask;
    }

    // Tools: every event call the gamecode makes (ZOMBI --headless --hud)
    void setFireEventLog(LyN::FIRe::Interface::EventLog log) {
        if (fireInterface_) fireInterface_->setEventLog(std::move(log));
    }

    // Tools: every movie element property the gamecode sets (ZOMBI --headless --hud)
    void setFireElementLog(LyN::FIRe::Interface::ElementLog log) {
        if (fireInterface_) fireInterface_->setElementLog(std::move(log));
    }

    // getTimer from the engine's clock, so an offline run repeats (docs/deviations.md T33)
    void fireUseEngineClock(bool on) {
        if (fire_) fire_->useEngineClock(on);
    }

private:
    // First, so they outlive the objects (the gamecode's FireManager leaves the interface's
    // listeners when its object goes)
    std::unique_ptr<LyN::FIRe::Manager> fire_;
    std::unique_ptr<LyN::FIRe::Interface> fireInterface_;

    // MOTION's manager (Motion/PhysicsWorld.h): before the objects, whose MOTION modifiers' entities
    // are in its worlds
    LyN::Motion::Physics motion_;
    std::vector<std::unique_ptr<LyN::Motion::Modifier>> levelMotion_;  // setLevelMotion's
    std::vector<u32> levelMotionWorlds_;  // each one's world
    LyN::AiNative::ClassRegistrator classes_;
    LyN::Reflection::IdentifiableServices identifiableServices_{classes_};
    LyN::BootEnvironment::Implementation bootEnvironment_;
    LyN::AiNative::Msvcr110 msvcr110_;  // the C runtime's rand() the gamecode shares with the engine (T335)
    LyN::UserManager::UserManager users_;
    LyN::Camera::DisplayInterface displays_;  // lynutils::DisplayInterface: the views' displays

    // K3D's render parameters: before the objects, whose worlds' blocks register with it
    LyN::K3D::RenderParamsManager renderParams_;
    LyN::World::Objects objects_;
    LyN::World::Loading loading_;  // loading::Interface
    bool deterministicSaveJobs_ = false;
    LyN::SaveGame::SaveImplementation saves_;  // savegame::SaveInterface, outside the repository
    std::unique_ptr<LyN::AiNative::Universe> universe_;
    u32 state_ = 0;                 // the level state loaded now (levelState)
    std::vector<u32> stateWorlds_;  // the worlds whose own modifiers the session's start loads (setLevelState)
    std::vector<u32> levelWorlds_;  // the worlds the host built the level from (setLevelWorlds)

    // the host's views of the new scene after an area change (setLevelChanged)
    std::function<void(const LyN::K3D::Scene&, LyN::CollisionObject::World&)> levelChanged_;

    // The area changes' scenes and collisions, the last one current (levelSwap)
    std::vector<std::unique_ptr<LyN::K3D::Scene>> levelScenes_;
    std::vector<std::unique_ptr<LyN::CollisionObject::World>> levelCollisions_;

    // wor::Loading's swap: the area change (player_session_level.cpp); false when the state has no
    // world to load
    bool levelSwap(u32 state);
    void kitLoad(bool defaultBank = true);

    // The zombie kit a level state names (wor::zombieKitWorlds: its area's `_kit_ZombiePuppet_<area>.wog`):
    // the outfit families' managers and the heads', accessories', colours' and materials' lists of those
    // worlds taken in, those of the kit the previous state named and this one doesn't let go (the
    // exe's loader drops a world no state tree names, 0x610FD0), so a family the area's kit lacks has
    // no manager and its spawners make no zombie (docs/gameplay/zombies.md 7.7, Per level)
    void zombieKitsLoad(u32 state);
    std::set<u32> zombieKitObjects_;

    // The session's kits (wor::Loading::setKits): of each kit state's worlds, the objects whose AI
    // is a rabbids::SoundBankObject taken into the world once (the voice kit's bank, which then
    // gives the characters manager the survivor's voice: 0x102BDD50), [I] the kits' other objects
    // left to the model loads (T10)
    void kitBanksLoad(const u32* kits, u32 count);
    std::set<u32> kitBanks_;
    bool levelSwapStep();
    bool asyncLoading_ = false;  // enableAsyncLoading: the live viewer's sliced commit

    // A level object the world takes in (levelTakes): what it's taken in as. [I] The exe's world
    // adds every object of its worlds (0x60D560); the host takes in the ones that carry a gamecode
    // instance it implements, a zone, an event track that plays from the load or a MOTION body that
    // moves (docs/deviations.md T22), each once, at its turn
    struct LevelTake {
        enum Kind : u8 { kGamecode, kZone, kComponents, kProp };
        LyN::K3D::SceneAiObject object;
        Kind kind = kGamecode;
    };

    // The level's objects to take in, in the scene's order (its worlds', each world's objects with
    // the members of the prefab groups they carry after them): the gamecode objects (`ai`), the
    // zones (`zones`), the events (`events`) and the props (`props`, setLevelMotion's); with `added`,
    // only those of these worlds
    static std::vector<LevelTake>
    levelTakes(const std::vector<LyN::K3D::SceneAiObject>& placed, const std::vector<LyN::K3D::SceneAiObject>* ai,
               const std::vector<LyN::K3D::SceneAiObject>* zones, const std::vector<LyN::K3D::SceneAiObject>* events,
               const std::vector<LyN::K3D::SceneAiObject>& props, const std::unordered_set<u32>* added);

    // One taken in (wor::Objects::loadLevel and its kin), counted by its kind in `counts`
    size_t levelTake(const LevelTake& take, size_t counts[4]);
    struct PendingSwap {
        u32 state = 0;
        std::vector<u32> load;
        std::vector<u32> worlds;
        std::unordered_set<u32> added;
        std::unique_ptr<LyN::K3D::Scene> scene;
        std::unique_ptr<LyN::CollisionObject::World> collision;
        std::vector<LyN::K3D::SceneMotionObject> motion;
        std::set<u32> motionRun;
        std::vector<LevelTake> takes;  // after the MOTION (its props), levelTakes
        bool takesListed = false;
        size_t motionAt = 0, propsFrom = 0, takeAt = 0, modifierAt = 0;
        size_t counts[4] = {};
        size_t gone = 0, copies = 0, taken = 0, modifiers = 0;
        u32 steps = 0;
        double maxStepMs = 0;
    };

    std::optional<PendingSwap> pendingSwap_;
    struct PreparedLevel {
        u32 state = 0;
        std::vector<u32> worlds;
        std::unique_ptr<LyN::K3D::Scene> scene;
        std::unique_ptr<LyN::CollisionObject::World> collision;
        std::unordered_set<u32>
            loadedObjects;  // what the state's load leaves in the loader's table (wor::loadedObjects)
        double elapsedMs = 0;
    };

    void levelPrepBegin(u32 state);
    bool levelPrepReady(u32 state);

    // The loader thread's prefetch of the later slots (PlayerSessionPrefetch.cpp, wor::Prefetch): a unit of the walk
    // on the thread, and what the thread parsed, kept for the loads that follow
    void prefetchEnable();
    void prefetchStart(const LyN::World::Prefetch::Unit& unit);
    bool prefetchFinished();
    void prefetchAssetsRelease();
    void prefetchRequested(u32 state);
    std::shared_ptr<LyN::K3D::Assets> loaderAssets_;  // the loader thread's parsed files (null: each load's own)
    std::future<void> prefetchJob_;                   // the unit on the loader thread
    std::future<PreparedLevel> levelPrep_;                     // the worker building the next scene and collision
    std::vector<std::future<PreparedLevel>> staleLevelPreps_;  // workers whose state is no longer the one asked for
    std::optional<PreparedLevel> preparedLevel_;               // the worker's result, once it has finished
    std::function<bool(const LyN::K3D::Scene&, u64)> levelPrepared_;  // setLevelPrepared
    u64 levelPrepGeneration_ = 0;
    u32 startFrames_ = 0;                 // startFrames
    std::optional<u32> pendingContinue_;  // saveContinueSet: the slot a continue reads
    bool pendingOpening_ = false;  // openingDoneSet
    bool generatorDone_ = false;   // generatorDoneSet
    std::vector<std::tuple<i32, std::string, u32>> sequencersDone_;  // sequencerDoneSet
    bool continueOk_ = false;  // saveContinueSucceeded
    LyN::Physics::Queries physics_;
    LyN::Sound::SlibAi slibAi_;
    LyN::Sound::SnkInterface snk_;
    LyN::Sound::SnfInterface snf_;
    LyN::Sound::SnlInterface snl_;
    LyN::Texts::DialogSdk texts_;
    LyN::Navigation::Implementation navigation_;
    LyN::K3D::TextureProjectorManager projectors_;
    LyN::Navigation::EditorImplementation navEditor_{navigation_};
    std::vector<std::unique_ptr<LyN::NavigationModifier::Modifier>> navModifiers_;
    std::vector<u32> navWorlds_;  // each navigation modifier's world
    LyN::World::WorldCallbacks callbacks_;
    LyN::AiNative::Engine engine_;
    LyN::Input::PadInterface pads_;
    LyN::AiNative::InterfaceRegistryImplementation registry_;
    std::unique_ptr<CoopLobby> coopLobby_;  // ours (co-op): the menu's lobby (before coopWorld_: it goes after it)
    const Host::Network::CoopSession* coopWorldSession_ = nullptr;  // the session coopWorld_ was made for
    std::unique_ptr<CoopWorld> coopWorld_;  // ours (co-op): the level objects' places in a session
    std::unique_ptr<LyN::AiNative::Library> library_;
    RabbidsTools* tools_ = nullptr;  // the gamecode library's inspection and test functions (Abi/Inspection.h)

    // FIRe's localizer (the FIR modifier's) with the gamecode's FireLocalizer: after the library, so
    // that its instance goes before the library does
    LyN::FIRe::Localizer fireLocalizer_;
    void frameRun(f32 dt, const LyN::Input::Input& input, bool hooked = false);
    void frameStart(f32 dt, const LyN::Input::Input& input);
    void frameUpdate(f32 dt, bool viewsSubmitted);
    void frameSubmit(f32 dt);
    void frameEnd();
    FrameHooks hooks_;
    bool submitPending_ = false;  // a frame's data waits to be handed over (the hand-over order's)
    std::array<bool, 256> debugKeysPrev_{};  // the last frame's keys, for debugKeysFrame's presses

    // [I] The objects of a kit world whose AI is one of `classes`, loaded into the world (the game
    // loads the whole kit worlds; docs/deviations.md T10); how many.
    size_t loadKitObjects(const char* worldName, std::initializer_list<const char*> classes);
    const std::vector<LyN::K3D::SceneAiObject>* levelObjects_ = nullptr;
    const std::vector<LyN::K3D::SceneAiObject>* levelEvents_ = nullptr;
    const std::vector<LyN::K3D::SceneAiObject>* levelZones_ = nullptr;
    const std::vector<LyN::K3D::SceneAiObject>* levelPlaced_ = nullptr;
    std::vector<LyN::K3D::SceneAiObject> levelBodies_;  // setLevelMotion's props, for startSession
    bool kitGroupsIn_ = false;  // the kit's prefab groups taken in (kitLoad's walk, levelSwap)
    bool kitLoaded_ = false;  // kitLoad ran
    bool created_ = false;    // the session's start made the universe (sessionStarted)
    bool sessionKitsAsked_ = false;  // the loader's request carried a session's kits (setKits)
    bool sessionStateAsked_ = false;  // the loader was asked for a session's state (setRequested)
    bool outgameCommitted_ = false;  // the front end's first commit (the outgame's) ran without the kit
    LyN::Objects::GameObject* scannerPad_ = nullptr;  // scannerPad
};

}  // namespace Host::Tools
