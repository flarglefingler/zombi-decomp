#include "Sound/SoundNatives.h"

#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "Sound/SLib/SlibAI.h"
#include "Sound/SnkKitModifier.h"

// The SND_* natives (Abi/AiFunctionTable.h) over slib::ai and snk::Interface, the sound signals' plays and stops, and
// the script wrappers of SND_Play and SND_Stop. Without the interfaces (nativesSet) every native does nothing.
// Not merged with another file (no "Was:" line).
// Docs: docs/formats/sound.md (the SND_* natives and the sound kit).

namespace LyN::Sound {

namespace {

SlibAi* g_ai = nullptr;         // DAT_00DF81FC
SnkInterface* g_snk = nullptr;  // DAT_00DAC938

// SND_Play's flags: bit 1 (value 2) picks SLib's play flag (0x811E80): looping unless it is set
constexpr i64 kPlayFlagNoLoop = 2;

// SLib's play flag for a looping play (SND_Play without the bit) and for none (SND_Play with it)
constexpr u32 kSlibPlayLoop = 1u;
constexpr u32 kSlibPlayNoLoop = 0u;

// The play flag of the sound signals' play (0x812720 as 0x84BE60 calls it). [I] named by what the code passes: bits 1
// and 2 of SLib's flags, which SlibAi::play reads.
constexpr u32 kSignalSoundPlayFlags = 3u;

// The instance's owner follow (SlibAi::instanceOwnerSet): the position and the orientation are asked for
constexpr i32 kFollowPosition = 1;
constexpr i32 kFollowOrientation = 1;

// The follow's mode (the bone its position follows) that SND_Play passes: 0xFF, the object itself (0x5D5700's +0x90)
constexpr i32 kFollowWholeObject = 0xFF;

// The script words of component 22's wrappers (0x80CDC0): 0x10000 and 0x20000 plus the component class (22 = 0x16)
constexpr u32 kScriptWordSndPlay = 0x00010016;
constexpr u32 kScriptWordSndStop = 0x00020016;

}  // namespace

void nativesSet(SlibAi* ai, SnkInterface* snk) {
    g_ai = ai;
    g_snk = snk;
}

i64 SND_Play(MDF* kit, i64 item, OBJ* owner, i64 flags) {
    // 0x811E80: bit 1 of the flags picks SLib's play flag (0x812720's last argument, loop = !(flags
    // & 2)); 0x812720: the kit's bank 0, its item, played with the kit as the switch owner, then
    // following the owner object
    if (!g_ai || !g_snk || !kit) return 0;

    const SnkBank* bank = g_snk->kitBankGet(kit, 0);
    const SLibSound* sound = g_ai->bankItemGet(bank, u32(item));
    if (!sound) return 0;

    const i32 instance = g_ai->play(sound, (flags & kPlayFlagNoLoop) ? kSlibPlayNoLoop : kSlibPlayLoop, kit);
    if (owner && instance)
        g_ai->instanceOwnerSet(instance, owner, kFollowPosition, kFollowOrientation, kFollowWholeObject);

    return instance;
}

i64 SND_InstanceRqPlay(MDF* kit, i64 item) { return SND_Play(kit, item, nullptr, 0); }

i64 SND_InstanceIsPlaying(i64 instance) { return g_ai ? g_ai->state(i32(instance)) : 0; }

void SND_InstanceStop(i64 instance) {
    if (g_ai) g_ai->stop(i32(instance));
}

void SND_InstanceParamSet(i64 instance, i64 id, f32 value) {
    // 0x8109A0: slib::ai vt+0x88 with the low words (a global parameter's id ignores the instance)
    if (g_ai) g_ai->instanceParamSet(i32(instance), u32(id), value);
}

void SND_Stop(MDF* kit, i64 item, OBJ* owner, i64) {
    // 0x812470 -> 0x812880(kit, 0, item, owner): the kit's bank 0 (snk::Interface vt+0x10), its item
    // (slib::ai vt+0xEC), and that sound's instances following the owner stopped (vt+0x14); the
    // flags unread (the native returns 0)
    if (!g_ai || !g_snk || !kit) return;

    const SnkBank* bank = g_snk->kitBankGet(kit, 0);
    if (const SLibSound* sound = g_ai->bankItemGet(bank, u32(item))) g_ai->stop(sound, owner);
}

i64 signalSoundPlay(MDF* kit, u32 bank, i64 item, OBJ* owner, u32 channel) {
    // 0x812720(kit, bank, item, owner, 1), then the instance's owner set with the signal's channel (0x84BE60)
    if (!g_ai || !g_snk || !kit) return 0;

    const SLibSound* sound = g_ai->bankItemGet(g_snk->kitBankGet(kit, bank), u32(item));
    if (!sound) return 0;

    const i32 instance = g_ai->play(sound, kSignalSoundPlayFlags, kit);
    if (owner && instance) g_ai->instanceOwnerSet(instance, owner, kFollowPosition, kFollowOrientation, channel);

    return instance;
}

void signalSoundStop(MDF* kit, u32 bank, i64 item, OBJ* owner) {
    // 0x812880(kit, bank, item, owner) (0x84BF30)
    if (!g_ai || !g_snk || !kit) return;

    if (const SLibSound* sound = g_ai->bankItemGet(g_snk->kitBankGet(kit, bank), u32(item))) g_ai->stop(sound, owner);
}

void scrRegister(LyN::Script::Registry& registry) {
    // 0x80CDC0 registers 0x10000 + sound component 22 as SND_Play: its script wrapper 0x811C80
    // pops the item, the owner and the flags and calls the native 0x811E80 on the selected kit
    registry.add(kScriptWordSndPlay, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR sound has no world host");

        const u32 flags = evaluator.popWord();
        const u32 owner = evaluator.popWord();
        const u32 item = evaluator.popWord();
        const u32 kit = evaluator.takeModifier();
        LyN::Objects::Modifier* selected = environment->modifier(kit);

        if (kit && !selected) return LyN::Script::NativeResult::stop("SCR sound modifier or owner is unresolved");

        LyN::Objects::GameObject* source = owner ? environment->object(owner) : nullptr;
        if (owner && !source) return LyN::Script::NativeResult::stop("SCR sound modifier or owner is unresolved");

        evaluator.pushWord(u32(SND_Play(selected ? selected->handle() : nullptr, item, source, flags)));

        return LyN::Script::NativeResult{};
    });

    // 0x80CDC0 registers SND_Stop as 0x20000 + component 22; 0x8121C0 consumes the same
    // three stack arguments and selected modifier as SND_Play, then pushes its native's zero.
    registry.add(kScriptWordSndStop, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR sound has no world host");

        const u32 flags = evaluator.popWord();
        const u32 owner = evaluator.popWord();
        const u32 item = evaluator.popWord();
        const u32 kit = evaluator.takeModifier();
        LyN::Objects::Modifier* selected = environment->modifier(kit);

        if (kit && !selected) return LyN::Script::NativeResult::stop("SCR sound modifier or owner is unresolved");

        LyN::Objects::GameObject* source = owner ? environment->object(owner) : nullptr;
        if (owner && !source) return LyN::Script::NativeResult::stop("SCR sound modifier or owner is unresolved");

        SND_Stop(selected ? selected->handle() : nullptr, item, source, flags);
        evaluator.pushWord(0);

        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::Sound
