#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "rabbids/scripts/trigger.h"
#include "rabbids/state_machine.h"
#include "rabbids/vfx/fade_params.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids {

// rabbids::ActivatorEvent (hash BE0C20C6, registration 0x1014EA50): the
// gamecode owner of an engine class-13 EVE modifier. See flow/scripts.md.
class ActivatorEvent final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ActivatorEvent";
    explicit ActivatorEvent(const reflx::View& values);
    ~ActivatorEvent() override;

    void zd_Reset() override;   // 0x1014E960
    void zd_Init() override;    // 0x1014E500
    void zd_Start() override;   // 0x1014E4A0
    void zd_Update(f32 dt) override;  // 0x1014E5A0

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
    void zd_Cancel() { machine_.dispatch(6); }  // 0x10289730

    // sharedLib::TriggerExec's cinematic methods write these live bytes
    // (0x1001ED60, 0x1001EE00, 0x1001EAC0, 0x1014E200).
    void zd_LockInputsSet(bool value) { lockInputs_ = value; }
    void zd_LockPlayersSet(bool value) { lockPlayers_ = value; }
    void zd_HidePlayersSet(bool value) { hidePlayers_ = value; }
    void zd_HideCrosshairSet(bool value) { hideCrosshair_ = value; }
    void zd_HideHUDSet(bool value);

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
    void fadeEnter(const FadeParams& f);  // 0x1014E120, 0x1014E1C0
    void fadeExit();                      // 0x1014E0E0
    bool fadeGuard() const;               // 0x1014E160
    void bypassRun();             // 0x1024E330

    // The player manager's current-cinematic slot is used (kind != 0, not the flow's loading
    // cinematic, flow bit 2 clear): the common test of 0x1014DBF0 / 0x1014DA20 / 0x1014DAD0 /
    // 0x1014E230 / 0x1014E330
    bool zd_PlayerManagerSlot() const;

    zd_StateMachine machine_;
    zd_MDF* event_ = nullptr;  // +0xEC, OBJ_MDFGet(class 13, rank 0)
    std::vector<ai::Trigger> startTests_, startExec_, stopExec_;
    Bypass skip_;
    i32 kind_ = 0, priority_ = 0, testOperator_ = 0, skipProba_ = 0;
    bool lockInputs_ = false, lockPlayers_ = false, hidePlayers_ = false;
    bool lockNPCs_ = false, hideNPCs_ = false, hideHUD_ = false, hideCrosshair_ = false;
    bool displayCinematicInterface_ = true, displayBackpackInCine_ = true;
    bool reinitAtEnd_ = false, save_ = false, userCanSkip_ = false;
    bool active_ = false, playing_ = false, over_ = false;
    FadeParams startFade_, stopFade_;      // m_Start_Fade (+0x5C), m_Stop_Fade (+0x6C)
    const FadeParams* fadeRunning_ = nullptr;  // +0xF8
};

}  // namespace rabbids
