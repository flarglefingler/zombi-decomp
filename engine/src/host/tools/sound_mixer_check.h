#pragma once

#include "big/archive.h"
#include "snd/slib/system.h"

// zd_sound --selftest-mixer: the scene-mix snapshots' mixer pieces (docs/sound_audit/gaps.md, area A) played through
// snd::System with the shipped data, against numbers worked out from the exe's own arithmetic. 0 when all hold.
int selfTestMixer(const big::Library& lib, snd::System& system);
