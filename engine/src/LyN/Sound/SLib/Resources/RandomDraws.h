#pragma once

#include <vector>

#include "Gear/Math/Random.h"
#include "Gear/Types.h"
#include "Sound/SLib/Resources/Set.h"

// SLib's random draws. Every one of them reads the engine's shared random table and moves its one
// cursor on (DAT_00DB9360, DAT_00DBB360: core::randomTable), the same table and cursor the
// particles, the film grain and MTH_FloatRand read, so a draw here shifts what every later reader
// gets. The exe has seven such readers in SLib (0x5C7980's volume and 0x5CA5E0, 0x5C9510, 0x5D4300,
// 0x5EB6F0, 0x5F2980 and 0x5F6C10), each transcribed here or in system.cpp, in the order the table is
// read; the checks are tools/sound_rng_golden.py (the same functions run by the exe's own code under
// an x86 emulator) and zd_sound --rng-check. 0x5D4300's draw (a random seek on an instance started
// with SLib play flag 8) has no caller: slib::ai's play never sets that flag (0xC33040).
namespace LyN::Sound {

// 0x5CA5E0: a slot in [from, to) drawn with probability weight / sum; -1 (and no draw) when the weights
// add up to 0.1 or less. The sum is the exe's: eight partial sums while at least eight weights are left,
// then groups of four, then the rest, in that order (float addition isn't associative). The last slot
// takes the draw the running sums leave over; the exe's loop reads one weight past the range there,
// which is taken as 0.
i32 weightedDraw(const std::vector<f32>& weights, u32 from, u32 to, Gear::RandomTable& table);

// 0x5EB6F0: the child a random multi-player (.smp mode 1) starts. `cumulative` is its chance table
// as the file stores it, u16 totals (the shipped files: 50, 100, 150): one draw, scaled by the last
// total plus one and rounded half away from zero, and the first child whose total reaches it; 0 (no
// draw) for no child or a last total of 0.
i32 multiPlayerPick(const std::vector<u16>& cumulative, Gear::RandomTable& table);

// 0x5C9510: a file's start delay f_Delay +- f_DeltaDelay, at least 0 (one draw, made for every voice
// 0x5CA2F0 starts, and by 0x5C7EC0 for a file whose f_Delay isn't 0).
f32 startDelayDraw(const FileDesc& file, Gear::RandomTable& table);

// 0x5C7980: the set instance's volume, mi_Volume plus a draw between mi_VolRandomMin and
// mi_VolRandomMax + 1 rounded half away from zero.
i32 volumeDraw(const SoundSet& set, Gear::RandomTable& table);

// 0x5F6C10: the pitch insert's value, a draw between its lower and upper factor that avoids the
// resource's last value (+0x18) by min(span / 2, 0.03): a second draw when the first is too near, then
// the last value moved by the separation. Returns the new value (the exe stores it as +0x18 and
// returns ratio x value).
f32 pitchDraw(const Insert& pitch, f32 last, Gear::RandomTable& table);

}  // namespace LyN::Sound
