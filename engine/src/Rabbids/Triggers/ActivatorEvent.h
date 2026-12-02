// ActivatorEvent (header): rabbids::ActivatorEvent, the gamecode owner of an engine EVE modifier (class 13): the
// cinematic events of the levels (the `CineEVT_*` objects), their start tests and execs, their fades, and the locks
// they put on the players and the HUD while they play. It runs a small state machine (the .cpp lists its states,
// 0x1014DCE0) and tells the player manager when it is the current cinematic. The sharedLib::TriggerExec cinematic
// methods write its live lock bytes through the setters below. Specified in docs/gameplay/flow/scripts.md (the
// `ActivatorEvent` rows) and docs/gameplay/ambient_animals.md 3 (its bypass). This file and ActivatorEvent.cpp were
// not folded together with anything else in wave 4: they only kept their names.
#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Library/StateMachine.h"
#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

// rabbids::ActivatorEvent (hash BE0C20C6, registration 0x1014EA50): the
// gamecode owner of an engine class-13 EVE modifier. See flow/scripts.md.
class ActivatorEvent final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ActivatorEvent";
    explicit ActivatorEvent(const reflx::View& values);
    ~ActivatorEvent() override;

    void reset() override;   // 0x1014E960
    void init() override;    // 0x1014E500
    void start() override;   // 0x1014E4A0
    void update(f32 dt) override;  // 0x1014E5A0

    bool over() const { return over_; }  // +0xFC, the flow's 0x1019D710
    bool userCanSkip() const { return userCanSkip_; }  // +0x94
    i32 kind() const { return kind_; }  // +0x24
    i32 priority() const { return priority_; }  // +0x34
    bool hideHUD() const { return hideHUD_; }  // +0x2D
    bool hideCrosshair() const { return hideCrosshair_; }  // +0x2E
    bool displayBackpackInCine() const { return displayBackpackInCine_; }  // +0x30
    bool lockInputs() const { return lockInputs_; }  // +0x28
    bool lockPlayers() const { return lockPlayers_; }  // +0x29
    bool hidePlayers() const { return hidePlayers_; }  // +0x2A
    bool lockNPCs() const { return lockNPCs_; }  // +0x2B
    bool hideNPCs() const { return hideNPCs_; }  // +0x2C
    bool running() const { return active_; }  // +0xF4
    bool playing() const { return playing_; }  // +0xF5
    void cancel() { machine_.dispatch(kEventCancel); }  // 0x10289730

    // sharedLib::TriggerExec's cinematic methods write these live bytes
    // (0x1001ED60, 0x1001EE00, 0x1001EAC0, 0x1014E200).
    void lockInputsSet(bool value) { lockInputs_ = value; }
    void lockPlayersSet(bool value) { lockPlayers_ = value; }
    void hidePlayersSet(bool value) { hidePlayers_ = value; }
    void hideCrosshairSet(bool value) { hideCrosshair_ = value; }
    void hideHUDSet(bool value);
    // Ours (co-op, docs/after-finishing/coop.md 12.24): the host's copy of this event started (the Nightmare's chute, CoopLink), so a
    // guest's starts at its next start test as if its own tests had passed
    void coopStart() { coopStartPending_ = true; }

private:
    struct Bypass {
        std::vector<u32> activate, deactivate;
        std::vector<ai::Trigger> exec;
    };

    void machineBuild();          // 0x1014DCE0
    bool startTest() const;       // 0x1014DBF0
    bool trackFinished() const;   // 0x1014E0B0
    void sessionEnter();          // 0x1014DA20
    void sessionExit();           // 0x1014DAD0
    void eventEnter();            // 0x1014E230
    void eventExit();             // 0x1014E330

    // State 7's and 9's: the start's (m_Start_Fade, +0x5C) or the stop's (m_Stop_Fade, +0x6C) fade
    // through the SFX manager when it has a way, kept as the one running (+0xF8); their exit
    // (0x1014E0E0) checks its clock (0x1028EC70) and forgets it; the transitions out of them wait for
    // it (0x1014E160: none, or its duration passed)
    void fadeEnter(const FadeParams& fade);  // 0x1014E120, 0x1014E1C0
    void fadeExit();                      // 0x1014E0E0
    bool fadeGuard() const;               // 0x1014E160
    void bypassRun();             // 0x1024E330

    // The player manager's current-cinematic slot is used (kind != 0, not the flow's loading
    // cinematic, flow bit 2 clear): the common test of 0x1014DBF0 / 0x1014DA20 / 0x1014DAD0 /
    // 0x1014E230 / 0x1014E330
    bool playerManagerSlot() const;

    // The state machine's event that leaves the running session (state 6 to state 5): what cancel() dispatches. [I]
    // The name is ours; the id 6 is the DLL's (0x1014DCE0's transition).
    static constexpr i32 kEventCancel = 6;

    StateMachine machine_;
    MDF* event_ = nullptr;  // +0xEC, OBJ_MDFGet(class 13, rank 0)
    std::vector<ai::Trigger> startTests_, startExec_, stopExec_;
    Bypass skip_;
    i32 kind_ = 0, priority_ = 0, testOperator_ = 0, skipProba_ = 0;
    bool lockInputs_ = false, lockPlayers_ = false, hidePlayers_ = false;
    bool lockNPCs_ = false, hideNPCs_ = false, hideHUD_ = false, hideCrosshair_ = false;
    bool displayCinematicInterface_ = true, displayBackpackInCine_ = true;
    bool reinitAtEnd_ = false, save_ = false, userCanSkip_ = false;
    bool active_ = false, playing_ = false, over_ = false;
    bool coopStartPending_ = false;  // ours (co-op): coopStart's
    FadeParams startFade_, stopFade_;      // m_Start_Fade (+0x5C), m_Stop_Fade (+0x6C)
    const FadeParams* fadeRunning_ = nullptr;  // +0xF8
};

}  // namespace Rabbids
