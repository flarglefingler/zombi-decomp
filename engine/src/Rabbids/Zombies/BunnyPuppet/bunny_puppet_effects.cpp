// rabbids::BunnyPuppet's effect signals (list 4000, vt+0x58 0x10086280): the SFX manager's
// templates by type at the head or the chin (docs/gameplay/zombie_types.md 5.2).

#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Effects/sfx_manager.h"

namespace rabbids {

void BunnyPuppet::effectSpawnSignal(i32 id) {
    // 0x10086280: nothing without the SFX manager (the AI manager's +0x4C)
#pragma clang fp contract(off)
    const SFXManager* sfx = SFXManager::instance();
    if (!sfx) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    constexpr u32 kHead = 0x07C159A2;
    const u32 chin = effects_.mouthBone();  // +0x6CC

    switch (id) {
        case 0x6A: {
            if (u32 tpl = sfx->templateGet(id)) {
                core::Mat4 m;
                ai.SKL_GlobalGet(skeleton_, kHead, &m);
                effectSpawn(tpl, kHead, &m, true);
            }

            break;
        }
        case 0x6B:
            if (u32 tpl = sfx->templateGet(id)) effectSpawn(tpl, chin, nullptr, true);
            break;
        case 0x6C:
            // The jammer's death: her exploding death for m_TimeJamDeathShader (+0x73C, the
            // CharacterVFX's +0x168; 0x102682B0), her look and hum off (0x10268530(1))
            effects_.explodingDeath(effects_.timeJamDeathShader());
            effects_.jammerLookSet(false, true);

            break;
        case 0x70: {
            if (u32 tpl = sfx->templateGet(id)) {
                core::Mat4 m = core::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
                ai.SKL_GlobalGet(skeleton_, i64(u64(chin)), &m);
                rotateLocalZ(m, 3.14159274f);  // 0x10024BE0(0x40490FDB)
                effectSpawn(tpl, chin, &m, true);
            }

            break;
        }
        default:
            break;
    }
}

}  // namespace rabbids
