// ActivatorEvent (source): rabbids::ActivatorEvent (hash BE0C20C6), the gamecode owner of an engine class-13 EVE
// modifier (docs/gameplay/flow/scripts.md; the bypass: docs/gameplay/ambient_animals.md 3). Here: the constructor
// that reads the reflected fields (registered at 0x1014EA50), the state machine of one cinematic (built by
// 0x1014DCE0: idle, a session, the start fade, the event playing, the stop fade), the start test (0x1014DBF0), the
// session's and the event's enter and exit (0x1014DA20, 0x1014DAD0, 0x1014E230, 0x1014E330), the fades (0x1014E120
// and following) and the bypass that skips or replays a cinematic (0x1024E330). This file and ActivatorEvent.h were
// not folded together with anything else in wave 4: they only kept their names.
#include "Rabbids/Triggers/ActivatorEvent.h"

#include "Gear/Logging/Log.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Coop/CoopLink.h"
#include <utility>
#include "Gear/Logging/Trace.h"

namespace Rabbids {

namespace {

// The component class of an EVE (event) modifier, for OBJ_MDFGet (0x1014E960: class 13, rank 0)
constexpr i64 kEveModifierClass = 0xD;

// The state machine's states (0x1014DCE0). [I] The names are ours. State 4 is the root, 5 waits for the start test,
// 6 is the running session (its children: 7 the start's fade, 8 the event playing, 9 the stop's fade)
constexpr i32 kStateRoot = 4;
constexpr i32 kStateIdle = 5;
constexpr i32 kStateSession = 6;
constexpr i32 kStateStartFade = 7;
constexpr i32 kStatePlaying = 8;
constexpr i32 kStateStopFade = 9;

// The cinematic interface, a world modifier switched on while an event with m_DisplayCinematicInterface runs
// (0x1014DA20, 0x1014DAD0): WOR_MDFGetByID(class 0x28, ID 0x1A5). [I] The class and ID are as the DLL reads them; their
// meaning (the cinematic UI) is from the code's use
constexpr i64 kCinematicInterfaceClass = 0x28;
constexpr i64 kCinematicInterfaceId = 0x1A5;

// m_SkipProba is a percentage: the init's draw is (random % 99) + 1, a number from 1 to 99 (0x1014E529)
constexpr u32 kSkipDrawRange = 99;

std::vector<ai::Trigger> triggersRead(const reflx::View& values, const char* field) {
    std::vector<ai::Trigger> result;
    for (size_t i = 0, count = values.arraySize(field); i < count; i++) {
        result.emplace_back(values.element(field, i));
    }

    return result;
}
}  // namespace

ActivatorEvent::ActivatorEvent(const reflx::View& values)
    : startTests_(triggersRead(values, "m_Start_TriggerTest")), startExec_(triggersRead(values, "m_Start_TriggerExec")),
      stopExec_(triggersRead(values, "m_Stop_TriggerExec")) {
    startFade_ = FadeParams::read(values.structField("m_Start_Fade"));
    stopFade_ = FadeParams::read(values.structField("m_Stop_Fade"));

    // 0x1014EA50 registers the fields at their original offsets.
    kind_ = values.i32Field("m_Kind").value_or(0);
    priority_ = values.i32Field("m_Priority").value_or(0);
    testOperator_ = values.i32Field("m_Start_TriggerTestOperator").value_or(0);
    skipProba_ = values.i32Field("m_SkipProba").value_or(0);
    lockInputs_ = values.boolField("m_LockInputs").value_or(false);
    lockPlayers_ = values.boolField("m_LockPlayers").value_or(false);
    hidePlayers_ = values.boolField("m_HidePlayers").value_or(false);
    lockNPCs_ = values.boolField("m_LockNPCs").value_or(false);
    hideNPCs_ = values.boolField("m_HideNPCs").value_or(false);
    hideHUD_ = values.boolField("m_HideHUD").value_or(false);
    hideCrosshair_ = values.boolField("m_HideCrosshair").value_or(false);
    displayCinematicInterface_ = values.boolField("m_DisplayCinematicInterface").value_or(true);
    displayBackpackInCine_ = values.boolField("m_DisplayBackpackInCine").value_or(true);
    reinitAtEnd_ = values.boolField("m_ReinitAtEnd").value_or(false);
    save_ = values.boolField("m_Save").value_or(false);
    userCanSkip_ = values.boolField("m_UserCanSkip").value_or(false);

    const reflx::View bypass = values.structField("m_Skip");
    for (size_t i = 0, count = bypass.arraySize("m_ToActivate"); i < count; i++) {
        if (auto key = bypass.keyElement("m_ToActivate", i)) skip_.activate.push_back(*key);
    }

    for (size_t i = 0, count = bypass.arraySize("m_ToDeactivate"); i < count; i++) {
        if (auto key = bypass.keyElement("m_ToDeactivate", i)) skip_.deactivate.push_back(*key);
    }

    skip_.exec = triggersRead(bypass, "m_ExecTriggers");
}

ActivatorEvent::~ActivatorEvent() {
    // 0x1014D890: a kind-0 event that isn't the flow's loading cinematic leaves the player
    // manager's background list (0x102897D0); the machine's memory is freed (0x10013590,
    // 0x100135E0) without running its states' exits, so no lock, view or FIRe refresh runs here.
    // [I] The player manager also forgets the event as its current one: the DLL keeps a dangling
    // +0x518 until the game manager's next world reset (0x10289080, PlayerManager::cinematicReset);
    // the host's objects are freed, so it can't.
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->cinematicForget(this);
    CoopLink::eventEnded(*this);  // ours (co-op): a guest's camera bit its cue left set
}

bool ActivatorEvent::playerManagerSlot() const {
    // The test 0x1014DBF0, the session's enter/exit 0x1014DA20 / 0x1014DAD0 and the event's
    // enter/exit 0x1014E230 / 0x1014E330 reach the player manager's current cinematic only for
    // an event of a nonzero kind that isn't the flow's loading cinematic (GF+0xC) while the
    // flow's outgame bit 2 is clear (GF+0x84 >> 1 & 1, e.g. 0x1014DC18).
    if (kind_ == 0) return false;

    const GameFlow* flow = GameFlow::instance();

    return !flow || (!flow->loadingCineIs(this) && !(flow->flags() & GameFlow::kFlagOutgame));
}

void ActivatorEvent::hideHUDSet(bool value) {
    // 0x1014E200 writes +0x2D, then 0x10288AD0 refreshes FIRe's
    // players when a current cinematic exists.
    hideHUD_ = value;
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->cinematicRefresh(this);
}

void ActivatorEvent::machineBuild() {
    // 0x1014DCE0: the states and transitions are the DLL's exact hierarchy.
    machine_.stateAdd(kStateRoot, -1);
    machine_.stateAdd(kStateIdle, kStateRoot);
    machine_.stateAdd(kStateSession, kStateRoot, [this](f32) { sessionEnter(); }, [this](f32) { sessionExit(); });
    machine_.stateAdd(
        kStateStartFade, kStateSession, [this](f32) { fadeEnter(startFade_); }, [this](f32) { fadeExit(); });
    machine_.stateAdd(kStatePlaying, kStateSession, [this](f32) { eventEnter(); }, [this](f32) { eventExit(); });
    machine_.stateAdd(
        kStateStopFade, kStateSession, [this](f32) { fadeEnter(stopFade_); }, [this](f32) { fadeExit(); });

    machine_.transitionAdd(kStateIdle, kStateSession, StateMachine::kTick, [this] { return startTest(); });
    machine_.transitionAdd(kStateSession, kStateIdle, kEventCancel);
    machine_.transitionAdd(kStateStartFade, kStatePlaying, StateMachine::kTick, [this] { return fadeGuard(); });
    machine_.transitionAdd(kStatePlaying, kStateStopFade, StateMachine::kTick, [this] { return trackFinished(); });
    machine_.transitionAdd(kStateStopFade, kStateIdle, StateMachine::kTick, [this] { return fadeGuard(); });
}

void ActivatorEvent::reset() {
    // 0x1014E960: make a fresh machine and bind the object's class-13 event.
    machine_.reset();
    machine_ = StateMachine{};
    machineBuild();
    event_ = object ? g_AIFunctionTable->OBJ_MDFGet(object, kEveModifierClass, 0) : nullptr;
    active_ = playing_ = over_ = false;
    if (reinitAtEnd_) save_ = false;

    if (kind_ == 0) {
        priority_ = 0;

        // 0x1014E960 zeros two whole words at +0x28 and +0x2C.
        lockInputs_ = lockPlayers_ = hidePlayers_ = lockNPCs_ = false;
        hideNPCs_ = hideHUD_ = hideCrosshair_ = displayCinematicInterface_ = false;
    } else if (kind_ == 2) {
        lockInputs_ = lockPlayers_ = hidePlayers_ = lockNPCs_ = hideNPCs_ = hideHUD_ = hideCrosshair_ =
            displayCinematicInterface_ = true;
    }
}

void ActivatorEvent::init() {
    // 0x1014E500 first stops the old tracks, then can bypass a percentage of
    // cinematics. The bypass is also the manual-skip path at 0x1014E330.
    if (event_) g_AIFunctionTable->EVE_StopAll(event_);

    for (ai::Trigger& trigger : startTests_) trigger.bind(modifier);
    for (ai::Trigger& trigger : startExec_) trigger.bind(modifier);
    for (ai::Trigger& trigger : stopExec_) trigger.bind(modifier);
    for (ai::Trigger& trigger : skip_.exec) trigger.bind(modifier);

    bool skip = false;
    if (skipProba_ > 0) {
        const u32 draw = g_zd_Random.step();  // 0x1014E529's DAT_1035C010 step
        skip = i32((draw % kSkipDrawRange) + 1) <= skipProba_;
    }

    if (!skip && save_ && object) {
        if (Universe* universe = Universe::instance()) {
            skip = universe->saves().activatorDone(object->saveKeyGet());  // 0x101BDEC0
        }
    }

    if (skip) {
        if (Gear::traceOn(Gear::Channel::Eve))
            Gear::trace(Gear::Channel::Eve, "EVE activator %08X bypassed at its init (skip probability %d, saved %d)\n",
                        object ? object->saveKeyGet() : 0, skipProba_, int(save_));
        over_ = true;
        bypassRun();
    }
}

void ActivatorEvent::start() {
    // 0x1014E4A0: the normal path starts the state machine; a finished or
    // eventless object has its apply control switched off.
    if (event_ && !over_)
        machine_.start();
    else if (object)
        g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
}

void ActivatorEvent::update(f32 dt) {
    // 0x1014E5A0: only with an event and a machine that's started (the context's +0x24): a finished
    // event's machine is reset here once, and the object applied off once, so an object something
    // applies again (the start screen's idle movie, 0x101A7690) stays applied and shows it's over
    if (!event_ || !machine_.started()) return;

    machine_.tick(dt);
    if (over_) {
        machine_.reset();
        if (object) g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
    }
}

bool ActivatorEvent::startTest() const {
    // 0x1014DBF0: an empty list never fires. Connector 0 is OR, 1 AND.
    if (over_ || startTests_.empty()) return false;

    if (playerManagerSlot()) {
        if (const PlayerManager* playerManager = PlayerManager::instance();
            playerManager && !playerManager->cinematicCanStart(this)) {
            return false;  // 0x10288E40
        }
    }

    if (coopStartPending_) return true;  // ours (co-op): the host's started

    const bool andMode = testOperator_ != 0;
    bool result = false;
    for (const ai::Trigger& trigger : startTests_) {
        if (!trigger.hasMethod()) continue;

        const bool passed = trigger.run() != 0;
        if (passed != andMode) return passed;

        result = andMode;
    }

    return result;
}

void ActivatorEvent::fadeEnter(const FadeParams& fade) {
    // 0x1014E120 / 0x1014E1C0: (an SFX manager is taken whatever the AI manager)
    if (fade.way == 0) return;

    if (SFXManager* sfx = SFXManager::instance()) sfx->fade(fade);
    fadeRunning_ = &fade;
}

void ActivatorEvent::fadeExit() {
    // 0x1014E0E0
    if (!fadeRunning_) return;

    if (SFXManager* sfx = SFXManager::instance()) sfx->fadeCheck();
    fadeRunning_ = nullptr;
}

bool ActivatorEvent::fadeGuard() const {
    // 0x1014E160 (its body isn't a function Ghidra made: decoded from its bytes)
    if (!fadeRunning_) return true;

    const SFXManager* sfx = SFXManager::instance();
    return !sfx || sfx->fadeOver();
}

bool ActivatorEvent::trackFinished() const {
    // 0x1014E0B0: track 0 is the cinematic's lifetime sentinel.
    return !event_ || !g_AIFunctionTable->EVE_IsTrackRunning(event_, 0);
}

void ActivatorEvent::sessionEnter() {
    // 0x1014DA20: the player manager's active cinematic registration follows
    // separately from the EVE transport. The world MDF is the cinematic UI.
    active_ = true;
    coopStartPending_ = false;  // ours (co-op)
    CoopLink::eventStarted(*this);  // ours (co-op): the host names the chute's to the guests
    const GameFlow* flow = GameFlow::instance();
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        if (kind_ == 0) {
            if (!flow || !flow->loadingCineIs(this)) playerManager->cinematicAdd(this);  // 0x102896C0
        } else if (playerManagerSlot()) {
            playerManager->cinematicSet(this);  // 0x10289660
        }
    }

    if (displayCinematicInterface_) {
        if (MDF* cinematicInterface =
                g_AIFunctionTable->WOR_MDFGetByID(kCinematicInterfaceClass, kCinematicInterfaceId)) {
            g_AIFunctionTable->MDF_ControlApplySet(cinematicInterface, 1);
        }
    }
}

void ActivatorEvent::sessionExit() {
    // 0x1014DAD0
    if (displayCinematicInterface_) {
        if (MDF* cinematicInterface =
                g_AIFunctionTable->WOR_MDFGetByID(kCinematicInterfaceClass, kCinematicInterfaceId)) {
            g_AIFunctionTable->MDF_ControlApplySet(cinematicInterface, 0);
        }
    }

    const GameFlow* flow = GameFlow::instance();
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        if (kind_ == 0) {
            if (!flow || !flow->loadingCineIs(this)) playerManager->cinematicRemove(this);  // 0x102897D0
        } else if (playerManagerSlot()) {
            playerManager->cinematicRemove(this);  // 0x10289730
        }
    }

    if (!reinitAtEnd_) over_ = true;
    if (!reinitAtEnd_ && save_ && object) {
        if (Universe* universe = Universe::instance()) {
            universe->saves().activatorWrite(object->saveKeyGet(), true);  // 0x101BFA80
        }
    }

    active_ = false;
    CoopLink::eventEnded(*this);  // ours (co-op): a guest's camera bit its cue left set
}

void ActivatorEvent::eventEnter() {
    // 0x1014E230
    playing_ = true;
    if (playerManagerSlot()) {
        if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->cinematicRefresh(this);
    }

    for (const ai::Trigger& trigger : startExec_) {
        if (trigger.hasMethod()) trigger.run();
    }

    if (event_) g_AIFunctionTable->EVE_PlayAll(event_);
}

void ActivatorEvent::eventExit() {
    // 0x1014E330: only a still-running track 0 is a skip.
    if (event_) {
        if (userCanSkip_ && g_AIFunctionTable->EVE_IsTrackRunning(event_, 0)) {
            g_AIFunctionTable->EVE_Skip(event_);  // 0x829D80 is empty on PC
            bypassRun();
        }

        if (reinitAtEnd_) g_AIFunctionTable->EVE_ReinitAll(event_);
        g_AIFunctionTable->EVE_StopAll(event_);
    }

    for (const ai::Trigger& trigger : stopExec_) {
        if (trigger.hasMethod()) trigger.run();
    }

    playing_ = false;
    if (playerManagerSlot()) {
        if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->cinematicRefresh(this);
    }
}

void ActivatorEvent::bypassRun() {
    // 0x1024E330, the same bypass record as Sequencer_LD's: each element is an object reference the
    // loader's table resolved to the object it made (0x1000B920 -> vt+0x18 -> loa vt+0x28), the placed
    // object itself. objectGet is the template's lookup here (the model), so the animals of a
    // skipped event stayed applied and rendered; the level object is the one the reference names
    // (as Trigger::bind's, 0x6DBA50).
    for (const auto& [keys, enable] : {std::pair{&skip_.activate, true}, std::pair{&skip_.deactivate, false}}) {
        for (u32 key : *keys) {
            if (OBJ* target = g_ai_EngineInterface->levelObjectGet(key)) {
                g_AIFunctionTable->OBJ_ControlApplySet(target, enable);
                g_AIFunctionTable->OBJ_ControlRenderSet(target, enable);
            }
        }
    }

    for (const ai::Trigger& trigger : skip_.exec) {
        if (trigger.hasMethod()) trigger.run();
    }
}

}  // namespace Rabbids
