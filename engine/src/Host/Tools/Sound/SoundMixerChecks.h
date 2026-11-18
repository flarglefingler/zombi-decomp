#pragma once

#include "BigFile/Archive.h"
#include "Sound/SLib/System/SLibSystem.h"

// SoundMixerChecks (header): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   sound_mixer_check.h           (no class of its own)

// zd_sound --selftest-mixer: the scene-mix snapshots' mixer pieces (docs/sound_audit/gaps.md, area A) played through
// snd::System with the shipped data, against numbers worked out from the exe's own arithmetic. 0 when all hold.
int selfTestMixer(const LyN::BigFile::Library& lib, LyN::Sound::System& system);

// zd_sound --scan-mix-tags: one line per shipped scene mix with what the engine's parser holds of its tags 14, 17,
// 18, 19 and 20 and of its groups (tools/check_scene_mix_tags.py compares it with tools/sound_smx_tags.py's walk).
int scanMixTags(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
