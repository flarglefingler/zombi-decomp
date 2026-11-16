#pragma once

#include <unordered_map>
#include <vector>

#include "Gear/Core/Types.h"
#include "Resource/ResourceContainer.h"

// The music's description (SNL_Link, the .sld resource, tag ".sld" version 6; its load callback
// 0x81A1B0, SNL_Link::p_Callback_Load; names from Just Dance 4's symbols): the music's entries,
// each a sound (a set) and an optional scene mix, known by a name (the music id the gamecode asks
// for), and the transitions from one entry to another. The one shipped is ZombiU_Musics.sld
// (C2D0197B: 103 entries, 42 transitions), which Mng_Music.snl names (Sound/Snl/SnlModifier.h).
// docs/formats/sound.md, Music.
namespace LyN::Sound {

class SnlLink {
public:
    struct Entry {
        u32 soundType = 0;   // u_Type: the sound's SLib type (3, a set, in the data; 0 without one)
        u32 sound = 0;       // +0: the sound (loaded as soundType, 0x5C4880)
        u32 mix = 0;         // +4 (version 5 on): a scene mix (SLib type 5) played with it
        u32 name = 0;        // +0xC u_Name (version 0: the index)

        // +8 au_TransitionIdx: the transition (an index into the transitions) to each entry
        std::vector<u32> transitionIdx;
    };

    struct Transition {
        u16 userCount = 0;       // +0 u_UserCount (how many entry pairs use it; not read at run time)
        u16 transitionMode = 0;  // +2 u_TransitionMode (version 6 on): 1 holds the old sound to come back to
        u16 modeStop = 0;        // +4 u_ModeStop: 0 at once, 1 at the next cue of the current wave, 2 at its end
        u16 trigModulo = 0;      // +6 u_TrigModulo: mode 1, only the cues whose index is a multiple
        u32 trigMarkerName = 0;  // +8 u_TrigMarkerName: mode 1, only the cues of that name (0: any)
        u32 fadeOutCurve = 0;    // +0xC the current sound's fade-out (dB over its x)
        f32 fadeOutDelay = 0;    // +0x10 f_FadeOutDelay: when it starts, s after the transition's point
        f32 fadeOutScale = 0;    // +0x14 f_FadeOutScale (version 4 on): its length (0: the curve's x)
        f32 backInDelay = 0;     // +0x18 f_BackInDelay (version 5 on): a change back's fade-in of the current
        f32 backOutDelay = 0;    // +0x1C f_BackOutDelay (version 5 on): a change back's fade-out of the old
        f32 syncPositionDelay = 0;  // +0x20 f_SyncPositionDelay (not read at run time)
        u32 fadeInCurve = 0;     // +0x24 the next sound's fade-in
        f32 fadeInDelay = 0;     // +0x28 f_FadeInDelay: when the next starts, s after the point
        f32 fadeInScale = 0;     // +0x2C f_FadeInScale (version 4 on)
        u32 auxPunchCurve = 0;   // +0x30 the current sound's aux sends' curve
        f32 auxPunchDelay = 0;   // +0x34 f_AuxPunchDelay
        f32 auxPunchScale = 0;   // +0x38 f_AuxPunchScale (version 4 on)
        u32 xtraType = 0;        // u_Type of the stinger
        u32 xtraSound = 0;       // +0x3C a sound played over the change (a stinger)
        f32 xtraSoundDelay = 0;  // +0x40 f_XtraSoundDelay
    };

    // 0x81A1B0, then AfterLoading's BuildEntriesLookup (0x819E00). Throws core::LoadError.
    static SnlLink parse(const LyN::Resource::Resource& resource);

    // SNL_Link::pu_GetEntryIdx (0x81AE90): the entry of that name (the lookup at +0xC, 0xB7E870), -1
    // for none
    i32 entryIdx(u32 name) const;

    // SNL_Link::pt_GetTransition (0x81AE20): the transition from entry `from` to entry `to`: none
    // for the same entry or one past the last; an index past the transitions gives none
    const Transition* transition(u32 from, u32 to) const;

    u32 version = 0;
    std::vector<Entry> entries;          // +4 mu_EntriesCount, +8 mapt_Entries
    std::vector<Transition> transitions; // +0x28 mu_TransitionCount, +0x2C mapt_Transitions

private:
    std::unordered_map<u32, u32> lookup_;  // +0xC: u_Name -> index
};

}  // namespace LyN::Sound
