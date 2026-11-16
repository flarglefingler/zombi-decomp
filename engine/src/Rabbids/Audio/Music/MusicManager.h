#pragma once

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::MusicManager (hash 0x84447411, size 0x40, base rabbids::AIMng; registration 0x102BBC10,
// constructor 0x102BBBE0, vtable 0x1034B9A8): _kit_interne's Mng_Music.obj, whose SNL modifier is
// the music (the engine's, Sound/Snl/SnlModifier.h, through snl::Interface). It plays one music at a
// time by id (an entry's name in ZombiU_Musics.sld) and priority: a request plays when it names
// another music with a higher priority than the one playing, which then holds the request's
// "playing" priority. The level's rabbids::MusicPlayers ask for theirs (Rabbids/Audio/Music/MusicPlayer.h),
// the death's camera and the death's recap theirs. docs/formats/sound.md, Music.
namespace rabbids {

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
    void play(i32 id, i32 priority, i32 priorityPlaying, core::Vec3 position);

    // 0x102BBAD0: the music 0 (the silence) played at the origin, priority 0, when the current music's
    // id + 1 is above its priority: the argument isn't read (docs/known-bugs.md #159)
    void stop(i32 id);

    i32 current() const { return current_; }    // +0x38: the music playing, -1 none
    i32 priority() const { return priority_; }  // +0x3C: its priority, -1 none

private:
    MDF* snl_ = nullptr;  // +0x34: the object's SNL modifier (OBJ_MDFGetByID 0x29, ID 0)
    i32 current_ = -1;       // +0x38
    i32 priority_ = -1;      // +0x3C
};

// Tools only (Rabbids/Flow/flow_log.h, docs/deviations.md #7): a music request or its answer for
// ZOMBI --headless --music (FlowEvent::kMusic)
void musicLog(i32 music, i32 priority, i32 what, OBJ* object = nullptr);

}  // namespace rabbids
