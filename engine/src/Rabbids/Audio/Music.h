#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Triggers/Trigger.h"

// Music (header): the game's background music.
// MusicManager is the one object that plays a music at a time, by id and priority (ZombiU_Musics.sld);
// MusicPlayer is the level object (SND_Music_*) that asks the manager for a music when its tests pass.
// Both are AI models of the gamecode (rabbids::MusicManager, rabbids::MusicPlayer); the manager is
// found through the AI manager's +0x88 (the instance() accessor).
// docs/formats/sound.md, Music.
//
// Was: MusicManager.h, MusicPlayer.h. The classes keep the comments of their old files below, with the
// addresses and markers.

namespace Rabbids {

// rabbids::MusicManager (hash 0x84447411, size 0x40, base rabbids::AIMng; registration 0x102BBC10,
// constructor 0x102BBBE0, vtable 0x1034B9A8): _kit_interne's Mng_Music.obj, whose SNL modifier is
// the music (the engine's, Sound/SnlModifier.h, through snl::Interface). It plays one music at a
// time by id (an entry's name in ZombiU_Musics.sld) and priority: a request plays when it names
// another music with a higher priority than the one playing, which then holds the request's
// "playing" priority. The level's rabbids::MusicPlayers ask for theirs (Rabbids/Audio/Music.h),
// the death's camera and the death's recap theirs. docs/formats/sound.md, Music.
class MusicManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MusicManager";

    // m_display_DBG (+0x30, 1 in Mng_Music.reflx): [I] its debug display isn't mirrored
    explicit MusicManager(const reflx::View& values);

    // 0x102BB9F0: the AI manager's +0x88 cleared
    ~MusicManager() override;

    // vt+0xC (0x102BBBB0): the attach, the AI manager's +0x88. Then its vt+0x48 (0x102BBA40), which
    // the AI manager's init runs (0x10284DB0) at every world's reinit: [I] here the instance's own
    // init does both, as the sound manager's (docs/deviations.md T24)
    void init() override;
    // vt+0x1C: nothing (the AI manager runs the update, vt+0x4C)

    // The AI manager's +0x88; null without either
    static MusicManager* instance();

    // vt+0x4C (0x102BBB50), the AI manager's update: the SNL modifier fetched while it has none; once
    // the music is silent (snl::Interface vt+0x14 0), no music and no priority (-1)
    void managerUpdate(f32 dt);

    // 0x102BBA80: a music other than the current one, with a higher priority than the current one's,
    // plays (snl::Interface vt+0xC) at `position` (vt+0x18), and holds `priorityPlaying`
    void play(i32 id, i32 priority, i32 priorityPlaying, Gear::Vec3 position, bool level = false);

    // Death and recap cues belong to the local player.
    i32 levelCue() const { return current_ < 0 ? 0 : personal_ ? -1 : current_; }
    void followLevelCue(i32 id);

    // 0x102BBAD0: the music 0 (the silence) played at the origin, priority 0, when the current music's
    // id + 1 is above its priority: the argument isn't read (docs/known-bugs.md #159)
    void stop(i32 id);

    i32 current() const { return current_; }    // +0x38: the music playing, -1 none
    i32 priority() const { return priority_; }  // +0x3C: its priority, -1 none

private:
    bool personal_ = false;
    i32 followedCue_ = -1;
    MDF* snl_ = nullptr;  // +0x34: the object's SNL modifier (OBJ_MDFGetByID 0x29, ID 0)
    i32 current_ = -1;    // +0x38
    i32 priority_ = -1;   // +0x3C
};

// Tools only (Rabbids/Flow/Universe.h, docs/deviations.md #7): a music request or its answer for
// ZOMBI --headless --music (FlowEvent::kMusic)
void musicLog(i32 music, i32 priority, i32 what, OBJ* object = nullptr);

// rabbids::MusicPlayer (hash 0xD437FA79, size 0x280, base rabbids::AIBasic; registration 0x10250790,
// constructor 0x10250440, vtable 0x10345460; 153 in the data, the levels' SND_Music_* objects): a
// music the level asks for. While it applies, its two start tests (combined by m_Operator: 0 both,
// 1 either) start a wait of music_Delai, after which the music manager is asked for music_ID with
// its priorities (Rabbids/Audio/Music.h) and its execs run; with m_TestStop, its two stop
// tests (m_OperatorStop) then ask the manager to stop. A trigger without a method counts as passed
// for the "both" operators only. docs/formats/sound.md, Music.
class MusicPlayer final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MusicPlayer";

    explicit MusicPlayer(const reflx::View& values);

    // vt+0x10 (0x10250750): waiting again (+0x270, +0x274, +0x278 cleared)
    void reset() override;

    // vt+0x14: nothing (0x101FFEF0). [I] The triggers are bound here (docs/gameplay/flow/scripts.md 2)
    void init() override;

    // vt+0x1C (0x10250520)
    void update(f32 dt) override;

    i32 state() const { return state_; }  // tools: 0 waiting, 1 played, 2 stopped

private:
    // A test of the pair: true when the trigger's method returns non-zero (0x102FE8D0); a trigger
    // without a method is `empty`
    static bool passed(const ai::Trigger& trigger, bool* empty);

    ai::Trigger m_Test1;               // +0x30 m_Test1
    i32 m_Operator = 0;                // +0xB0 m_Operator
    ai::Trigger m_Test2;               // +0xB8 m_Test2
    i32 m_TestStop = 0;                // +0x138 m_TestStop
    ai::Trigger m_TestStop1;           // +0x140 m_TestStop1
    i32 m_OperatorStop = 0;            // +0x1C0 m_OperatorStop
    ai::Trigger m_TestStop2;           // +0x1C8 m_TestStop2
    i32 m_Persistant = 0;              // +0x248 m_Persistant: the start tests run again after a play
    i32 music_ID = -1;                     // +0x24C music_ID: the entry's name in ZombiU_Musics.sld
    i32 music_Priority = 0;                // +0x250 music_Priority
    i32 music_Priority_Playing = -1;        // +0x254 music_Priority_Playing (-1: music_Priority's)
    f32 music_Delai = 0;                   // +0x258 music_Delai
    std::vector<ai::Trigger> m_ExecutionTriggers;  // +0x25C m_ExecutionTriggers
    bool AlreadyPlayed = false;      // +0x26C AlreadyPlayed (written, not read)
    i32 state_ = 0;                   // +0x270
    f32 timer_ = 0;                   // +0x274
    bool pending_ = false;            // +0x278: the tests passed, the delay running
};

}  // namespace Rabbids
