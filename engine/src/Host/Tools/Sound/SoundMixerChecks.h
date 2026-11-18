#pragma once

#include "BigFile/Archive.h"
#include "Sound/SLib/System/SLibSystem.h"

// SoundMixerChecks (header): the two zd_sound commands that look at the scene-mix snapshots (.smx files).
// Specified by docs/sound_audit/gaps.md (area A). Global-namespace functions, as the original had them.
// Was: sound_mixer_check.h.

// zd_sound --selftest-mixer: the scene-mix snapshots' mixer pieces (docs/sound_audit/gaps.md, area A) played through
// snd::System with the shipped data, against numbers worked out from the exe's own arithmetic. 0 when all hold.
int selfTestMixer(const LyN::BigFile::Library& library, LyN::Sound::System& system);

// zd_sound --scan-mix-tags: one line per shipped scene mix with what the engine's parser holds of its tags 14, 17,
// 18, 19 and 20 and of its groups (tools/check_scene_mix_tags.py compares it with tools/sound_smx_tags.py's walk).
int scanMixTags(const LyN::BigFile::Library& library, LyN::Sound::System& system);
