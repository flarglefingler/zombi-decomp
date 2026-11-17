#include "Rabbids/Triggers/ActivatorEvent.h"

#include "Gear/Logging/Log.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Effects/sfx_manager.h"
#include <utility>
#include "Gear/Logging/Trace.h"

namespace Rabbids {

namespace {
std::vector<ai::Trigger> triggersRead(const reflx::View& values, const char* field) {
    std::vector<ai::Trigger> result;
    for (size_t i = 0, n = values.arraySize(field); i < n; i++) result.emplace_back(values.element(field, i));
    return result;
}
}  // namespace

ActivatorEvent::ActivatorEvent(const reflx::View& values)
    : startTests_(triggersRead(values, "m_Start_TriggerTest")), startExec_(triggersRead(values, "m_Start_TriggerExec")),
      stopExec_(triggersRead(values, "m_Stop_TriggerExec")) {
    startFade_ = FadeParams::read(values.structField("m_Start_Fade"));
    m_Start_Fade = FadeParams::read(values.structField("m_Stop_Fade"));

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
    for (size_t i = 0, n = bypass.arraySize("m_ToActivate"); i < n; i++)
        if (auto key = bypass.keyElement("m_ToActivate", i)) skip_.activate.push_back(*key);
    for (size_t i = 0, n = bypass.arraySize("m_ToDeactivate"); i < n; i++)
        if (auto key = bypass.keyElement("m_ToDeactivate", i)) skip_.deactivate.push_back(*key);
    skip_.exec = triggersRead(bypass, "m_ExecTriggers");
}

ActivatorEvent::~ActivatorEvent() {
    // 0x1014D890: a kind-0 event that isn't the flow's loading cinematic leaves the player
    // manager's background list (0x102897D0); the machine's memory is freed (0x10013590,
    // 0x100135E0) without running its states' exits, so no lock, view or FIRe refresh runs here.
    // [I] The player manager also forgets the event as its current one: the DLL keeps a dangling
    // +0x518 until the game manager's next world reset (0x10289080, PlayerManager::cinematicReset);
    // the host's objects are freed, so it can't.
    if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicForget(this);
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
    if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicRefresh(this);
}

void ActivatorEvent::machineBuild() {
    // 0x1014DCE0: the states and transitions are the DLL's exact hierarchy.
    machine_.stateAdd(4, -1);
    machine_.stateAdd(5, 4);
    machine_.stateAdd(6, 4, [this](f32) { sessionEnter(); }, [this](f32) { sessionExit(); });
    machine_.stateAdd(7, 6, [this](f32) { fadeEnter(startFade_); }, [this](f32) { fadeExit(); });
    machine_.stateAdd(8, 6, [this](f32) { eventEnter(); }, [this](f32) { eventExit(); });
    machine_.stateAdd(9, 6, [this](f32) { fadeEnter(m_Start_Fade); }, [this](f32) { fadeExit(); });
    machine_.transitionAdd(5, 6, StateMachine::kTick, [this] { return startTest(); });
    machine_.transitionAdd(6, 5, 6);
    machine_.transitionAdd(7, 8, StateMachine::kTick, [this] { return fadeGuard(); });
    machine_.transitionAdd(8, 9, StateMachine::kTick, [this] { return trackFinished(); });
    machine_.transitionAdd(9, 5, StateMachine::kTick, [this] { return fadeGuard(); });
}

void ActivatorEvent::reset() {
    // 0x1014E960: make a fresh machine and bind the object's class-13 event.
    machine_.reset();
    machine_ = StateMachine{};
    machineBuild();
    event_ = object ? g_AIFunctionTable->OBJ_MDFGet(object, 0xD, 0) : nullptr;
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
    for (ai::Trigger& t : startTests_) t.bind(modifier);
    for (ai::Trigger& t : startExec_) t.bind(modifier);
    for (ai::Trigger& t : stopExec_) t.bind(modifier);
    for (ai::Trigger& t : skip_.exec) t.bind(modifier);
    bool skip = false;
    if (skipProba_ > 0) {
        const u32 draw = g_zd_Random.step();  // 0x1014E529's DAT_1035C010 step
        skip = i32((draw % 99) + 1) <= skipProba_;
    }

    if (!skip && save_ && object) {
        if (Universe* universe = Universe::instance())
            skip = universe->saves().activatorDone(object->saveKeyGet());  // 0x101BDEC0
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
    if (playerManagerSlot())
        if (const PlayerManager* pm = PlayerManager::instance(); pm && !pm->cinematicCanStart(this))
            return false;  // 0x10288E40
    const bool andMode = testOperator_ != 0;
    bool result = false;
    for (const ai::Trigger& t : startTests_) {
        if (!t.hasMethod()) continue;
        const bool passed = t.run() != 0;
        if (passed != andMode) return passed;
        result = andMode;
    }

    return result;
}

void ActivatorEvent::fadeEnter(const FadeParams& f) {
    // 0x1014E120 / 0x1014E1C0: (an SFX manager is taken whatever the AI manager)
    if (f.way == 0) return;
    if (SFXManager* sfx = SFXManager::instance()) sfx->fade(f);
    fadeRunning_ = &f;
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
    const GameFlow* flow = GameFlow::instance();
    if (PlayerManager* pm = PlayerManager::instance()) {
        if (kind_ == 0) {
            if (!flow || !flow->loadingCineIs(this)) pm->cinematicAdd(this);  // 0x102896C0
        } else if (playerManagerSlot()) {
            pm->cinematicSet(this);  // 0x10289660
        }
    }

    if (displayCinematicInterface_)
        if (MDF* m = g_AIFunctionTable->WOR_MDFGetByID(0x28, 0x1A5)) g_AIFunctionTable->MDF_ControlApplySet(m, 1);
}

void ActivatorEvent::sessionExit() {
    // 0x1014DAD0
    if (displayCinematicInterface_)
        if (MDF* m = g_AIFunctionTable->WOR_MDFGetByID(0x28, 0x1A5)) g_AIFunctionTable->MDF_ControlApplySet(m, 0);
    const GameFlow* flow = GameFlow::instance();
    if (PlayerManager* pm = PlayerManager::instance()) {
        if (kind_ == 0) {
            if (!flow || !flow->loadingCineIs(this)) pm->cinematicRemove(this);  // 0x102897D0
        } else if (playerManagerSlot()) {
            pm->cinematicRemove(this);  // 0x10289730
        }
    }

    if (!reinitAtEnd_) over_ = true;
    if (!reinitAtEnd_ && save_ && object)
        if (Universe* universe = Universe::instance())
            universe->saves().activatorWrite(object->saveKeyGet(), true);  // 0x101BFA80
    active_ = false;
}

void ActivatorEvent::eventEnter() {
    // 0x1014E230
    playing_ = true;
    if (playerManagerSlot())
        if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicRefresh(this);
    for (const ai::Trigger& t : startExec_)
        if (t.hasMethod()) t.run();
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

    for (const ai::Trigger& t : stopExec_)
        if (t.hasMethod()) t.run();
    playing_ = false;
    if (playerManagerSlot())
        if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicRefresh(this);
}

void ActivatorEvent::bypassRun() {
    // 0x1024E330, the same bypass record as Sequencer_LD's: each element is an object reference the
    // loader's table resolved to the object it made (0x1000B920 -> vt+0x18 -> loa vt+0x28), the placed
    // object itself. objectGet is the template's lookup here (the model), so the animals of a
    // skipped event stayed applied and rendered; the level object is the one the reference names
    // (as Trigger::bind's, 0x6DBA50).
    for (const auto& [keys, on] : {std::pair{&skip_.activate, true}, std::pair{&skip_.deactivate, false}})
        for (u32 key : *keys)
            if (OBJ* target = g_ai_EngineInterface->levelObjectGet(key)) {
                g_AIFunctionTable->OBJ_ControlApplySet(target, on);
                g_AIFunctionTable->OBJ_ControlRenderSet(target, on);
            }
    for (const ai::Trigger& t : skip_.exec)
        if (t.hasMethod()) t.run();
}

}  // namespace Rabbids
