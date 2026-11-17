#pragma once

#include "Abi/Handles.h"

// The SND_* natives of the AI function table (Abi/AiFunctionTable.h) and the sound signals' plays.
//   Like the exe's, the natives reach SLib through slib::ai (DAT_00DF81FC) and the kits through snk::Interface
//   (DAT_00DAC938): the engine's (Sound/SLib/SlibAI.h, Sound/SnkKitModifier.h), set when they're made by nativesSet.
//   Without them the natives do nothing (no instance, not playing).
//   scrRegister adds the two script wrappers of SND_Play and SND_Stop that component 22 registers (0x80CDC0).
// Not merged with another file: the natives are one set of free functions over the two interfaces.
// Docs: docs/formats/sound.md (the SND_* natives and the sound kit).

// Forward declaration of the script registry that scrRegister fills.
namespace LyN::Script {
class Registry;
}

namespace LyN::Sound {

class SlibAi;
class SnkInterface;

// The interfaces the natives call (DAT_00DF81FC, DAT_00DAC938); null to give them none.
void nativesSet(SlibAi* ai, SnkInterface* snk);

i64 SND_Play(MDF* kit, i64 item, OBJ* owner, i64 flags);  // 0x811E80 -> 0x812720

// 0x810FA0 -> 0x812720(kit, no owner, item, 0, 1): SND_Play's with no owner and flags 0, the
// instance (0 for none)
i64 SND_InstanceRqPlay(MDF* kit, i64 item);

i64 SND_InstanceIsPlaying(i64 instance);                     // 0x810400 -> slib::ai vt+0x74
void SND_InstanceStop(i64 instance);                         // 0x811360 -> slib::ai vt+0x68
void SND_InstanceParamSet(i64 instance, i64 id, f32 value);  // 0x8109A0 -> slib::ai vt+0x88
void SND_Stop(MDF* kit, i64 item, OBJ* owner, i64 flags);    // 0x812470 -> 0x812880 -> slib::ai vt+0x14

// 0x812720 / 0x812880 as the action kit's sound signals call them (0x84BE60, 0x84BF30): the kit's
// bank `bank` (not only 0), the item played with the kit as the switch owner and its instance following
// the owner with `channel`, the instance (0 for none); and the stop of that sound's instances following
// the owner
i64 signalSoundPlay(MDF* kit, u32 bank, i64 item, OBJ* owner, u32 channel);

void signalSoundStop(MDF* kit, u32 bank, i64 item, OBJ* owner);

// SND_Play/SND_Stop stack wrappers (0x811C80/0x8121C0), which component 22 registers
// for scripts (0x80CDC0: 0x00010016/0x00020016)
void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Sound
