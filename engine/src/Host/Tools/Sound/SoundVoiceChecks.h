#pragma once

#include "BigFile/Archive.h"
#include "Sound/SLib/System/SLibSystem.h"

// The sound tool's voice self test (SoundVoiceChecks.cpp; global namespace, as it always was).
// Was: sound_voices_check.h.

// zd_sound --selftest-voices: SLib's voices (docs/sound_audit/gaps.md, area F: SA-023 the config keys, the urgent fade of a
// stolen set, the polyphony budget and the emulation; SA-033 the wall clock; SA-020's playback clock) played through
// snd::System with the shipped data, against numbers worked out from the exe's own arithmetic. 0 when all hold.
int selfTestVoices(const LyN::BigFile::Library& library, LyN::Sound::System& system);
