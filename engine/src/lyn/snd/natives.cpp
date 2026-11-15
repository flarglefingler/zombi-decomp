#include "snd/natives.h"

#include "snd/slib/slib_ai.h"
#include "obj/game_object.h"
#include "obj/modifier.h"
#include "scr/environment.h"
#include "scr/evaluator.h"
#include "scr/registry.h"
#include "snd/snk/snk_interface.h"

namespace snd {

namespace {
SlibAi* g_ai = nullptr;          // DAT_00DF81FC
SnkInterface* g_snk = nullptr;   // DAT_00DAC938
}  // namespace

void nativesSet(SlibAi* ai, SnkInterface* snk) {
    g_ai = ai;
    g_snk = snk;
}

i64 SND_Play(zd_MDF* kit, i64 item, zd_OBJ* owner, i64 flags) {
    // 0x811E80: bit 1 of the flags picks SLib's play flag (0x812720's last argument, loop = !(flags
    // & 2)); 0x812720: the kit's bank 0, its item, played with the kit as the switch owner, then
    // following the owner object
    if (!g_ai || !g_snk || !kit) return 0;
    const zd_SNK_Bank* bank = g_snk->zd_KitBankGet(kit, 0);
    const zd_SLIB_Sound* sound = g_ai->zd_BankItemGet(bank, u32(item));
    if (!sound) return 0;
    const i32 instance = g_ai->zd_Play(sound, (flags & 2) ? 0u : 1u, kit);
    if (owner && instance) g_ai->zd_InstanceOwnerSet(instance, owner, 1, 1, 0xFF);

    return instance;
}

i64 SND_InstanceRqPlay(zd_MDF* kit, i64 item) { return SND_Play(kit, item, nullptr, 0); }

i64 SND_InstanceIsPlaying(i64 instance) { return g_ai ? g_ai->state(i32(instance)) : 0; }

void SND_InstanceStop(i64 instance) {
    if (g_ai) g_ai->stop(i32(instance));
}

void SND_InstanceParamSet(i64 instance, i64 id, f32 value) {
    // 0x8109A0: slib::ai vt+0x88 with the low words (a global parameter's id ignores the instance)
    if (g_ai) g_ai->zd_InstanceParamSet(i32(instance), u32(id), value);
}

void SND_Stop(zd_MDF* kit, i64 item, zd_OBJ* owner, i64) {
    // 0x812470 -> 0x812880(kit, 0, item, owner): the kit's bank 0 (snk::Interface vt+0x10), its item
    // (slib::ai vt+0xEC), and that sound's instances following the owner stopped (vt+0x14); the
    // flags unread (the native returns 0)
    if (!g_ai || !g_snk || !kit) return;
    const zd_SNK_Bank* bank = g_snk->zd_KitBankGet(kit, 0);
    if (const zd_SLIB_Sound* sound = g_ai->zd_BankItemGet(bank, u32(item))) g_ai->zd_Stop(sound, owner);
}

i64 zd_SignalSoundPlay(zd_MDF* kit, u32 bank, i64 item, zd_OBJ* owner, u32 channel) {
    // 0x812720(kit, bank, item, owner, 1), then the instance's owner set with the signal's channel (0x84BE60)
    if (!g_ai || !g_snk || !kit) return 0;
    const zd_SLIB_Sound* sound = g_ai->zd_BankItemGet(g_snk->zd_KitBankGet(kit, bank), u32(item));
    if (!sound) return 0;
    const i32 instance = g_ai->zd_Play(sound, 3u, kit);
    if (owner && instance) g_ai->zd_InstanceOwnerSet(instance, owner, 1, 1, channel);

    return instance;
}

void zd_SignalSoundStop(zd_MDF* kit, u32 bank, i64 item, zd_OBJ* owner) {
    // 0x812880(kit, bank, item, owner) (0x84BF30)
    if (!g_ai || !g_snk || !kit) return;
    if (const zd_SLIB_Sound* sound = g_ai->zd_BankItemGet(g_snk->zd_KitBankGet(kit, bank), u32(item)))
        g_ai->zd_Stop(sound, owner);
}

void zd_ScrRegister(scr::Registry& r) {
    // 0x80CDC0 registers 0x10000 + sound component 22 as SND_Play: its script wrapper 0x811C80
    // pops the item, the owner and the flags and calls the native 0x811E80 on the selected kit
    r.add(0x00010016, [](scr::Evaluator& e) {
        scr::Environment* env = e.environment();
        if (!env) return scr::NativeResult::stop("SCR sound has no world host");
        const u32 flags = e.popWord();
        const u32 owner = e.popWord();
        const u32 item = e.popWord();
        const u32 kit = e.takeModifier();
        obj::Modifier* selected = env->modifier(kit);

        if (kit && !selected) return scr::NativeResult::stop("SCR sound modifier or owner is unresolved");
        obj::GameObject* source = owner ? env->object(owner) : nullptr;
        if (owner && !source) return scr::NativeResult::stop("SCR sound modifier or owner is unresolved");
        e.pushWord(u32(SND_Play(selected ? selected->handle() : nullptr, item, source, flags)));

        return scr::NativeResult{};
    });

    // 0x80CDC0 registers SND_Stop as 0x20000 + component 22; 0x8121C0 consumes the same
    // three stack arguments and selected modifier as SND_Play, then pushes its native's zero.
    r.add(0x00020016, [](scr::Evaluator& e) {
        scr::Environment* env = e.environment();
        if (!env) return scr::NativeResult::stop("SCR sound has no world host");
        const u32 flags = e.popWord();
        const u32 owner = e.popWord();
        const u32 item = e.popWord();
        const u32 kit = e.takeModifier();
        obj::Modifier* selected = env->modifier(kit);

        if (kit && !selected) return scr::NativeResult::stop("SCR sound modifier or owner is unresolved");
        obj::GameObject* source = owner ? env->object(owner) : nullptr;
        if (owner && !source) return scr::NativeResult::stop("SCR sound modifier or owner is unresolved");
        SND_Stop(selected ? selected->handle() : nullptr, item, source, flags);
        e.pushWord(0);

        return scr::NativeResult{};
    });
}

}  // namespace snd
