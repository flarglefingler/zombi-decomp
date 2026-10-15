#include "snd/natives.h"

#include "snd/slib/slib_ai.h"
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

}  // namespace snd
