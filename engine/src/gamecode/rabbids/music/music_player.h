#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "rabbids/scripts/trigger.h"
#include "reflx/reflection.h"

// rabbids::MusicPlayer (hash 0xD437FA79, size 0x280, base rabbids::AIBasic; registration 0x10250790,
// constructor 0x10250440, vtable 0x10345460; 153 in the data, the levels' SND_Music_* objects): a
// music the level asks for. While it applies, its two start tests (combined by m_Operator: 0 both,
// 1 either) start a wait of music_Delai, after which the music manager is asked for music_ID with
// its priorities (rabbids/music/music_manager.h) and its execs run; with m_TestStop, its two stop
// tests (m_OperatorStop) then ask the manager to stop. A trigger without a method counts as passed
// for the "both" operators only. docs/formats/sound.md, Music.
namespace rabbids {

class MusicPlayer final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MusicPlayer";

    explicit MusicPlayer(const reflx::View& values);

    // vt+0x10 (0x10250750): waiting again (+0x270, +0x274, +0x278 cleared)
    void zd_Reset() override;
    // vt+0x14: nothing (0x101FFEF0). [I] The triggers are bound here (docs/gameplay/flow/scripts.md 2)
    void zd_Init() override;
    // vt+0x1C (0x10250520)
    void zd_Update(f32 dt) override;

    i32 state() const { return state_; }  // tools: 0 waiting, 1 played, 2 stopped

private:
    // A test of the pair: true when the trigger's method returns non-zero (0x102FE8D0); a trigger
    // without a method is `empty`
    static bool passed(const ai::Trigger& t, bool* empty);

    ai::Trigger test1_;               // +0x30 m_Test1
    i32 operator_ = 0;                // +0xB0 m_Operator
    ai::Trigger test2_;               // +0xB8 m_Test2
    i32 testStop_ = 0;                // +0x138 m_TestStop
    ai::Trigger testStop1_;           // +0x140 m_TestStop1
    i32 operatorStop_ = 0;            // +0x1C0 m_OperatorStop
    ai::Trigger testStop2_;           // +0x1C8 m_TestStop2
    i32 persistant_ = 0;              // +0x248 m_Persistant: the start tests run again after a play
    i32 id_ = -1;                     // +0x24C music_ID: the entry's name in ZombiU_Musics.sld
    i32 priority_ = 0;                // +0x250 music_Priority
    i32 priorityPlaying_ = -1;        // +0x254 music_Priority_Playing (-1: music_Priority's)
    f32 delay_ = 0;                   // +0x258 music_Delai
    std::vector<ai::Trigger> execs_;  // +0x25C m_ExecutionTriggers
    bool alreadyPlayed_ = false;      // +0x26C AlreadyPlayed (written, not read)
    i32 state_ = 0;                   // +0x270
    f32 timer_ = 0;                   // +0x274
    bool pending_ = false;            // +0x278: the tests passed, the delay running
};

}  // namespace rabbids
