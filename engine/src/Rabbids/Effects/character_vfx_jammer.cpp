// rabbids::CharacterVFX's radar jammer parts (docs/gameplay/zombie_types.md 8.1, 8.2, 8.4): her look
// (the heat haze, the eyes, the magnetic particles and the hum), the teleport's ghost and flash, and
// the exploding death's channel. (0x10268370, the projectiles stuck in her (+0x2C4) hidden while
// she's gone: [I] that list isn't kept, no weapon here sticks in a body.)

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"
#include "Rabbids/Effects/character_vfx.h"
#include "Rabbids/Effects/sfx_particule_auto_destroy.h"

namespace rabbids {

namespace {
constexpr i64 kHips = i64(u64(0xDED10611u));
constexpr i64 kTable = 7;

// A template's object (+4 of its reference, loaded: +8 > 0): [I] its key, the kit's model
OBJ* templateObject(u32 key) { return key ? g_ai_EngineInterface->objectGet(key) : nullptr; }

// 0x102FF6F0 with the sight (0, 1, 0) and the banking (1, 0, 0) (DAT_1035C0DC, DAT_1035C0D0): X
// (0, 0, −1), Y (0, 1, 0), Z (1, 0, 0), no translation
core::Mat4 hipsOffset() {
    core::Vec3 rows[3];
    frameRows({0, 1, 0}, {1, 0, 0}, rows);
    core::Mat4 m = core::Mat4::identity();
    for (int r = 0; r < 3; r++) {
        m.m[r * 4] = rows[r].x;
        m.m[r * 4 + 1] = rows[r].y;
        m.m[r * 4 + 2] = rows[r].z;
        m.m[r * 4 + 3] = 0;
    }

    return m;
}
}  // namespace

void CharacterVFX::jammerLookSet(bool on, bool sound) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (on) {
        // 0x10268420: DistortWave (0x15) on for regions 0x7F and EyesFX (0x16) for 0x30;
        // m_JammerMagnetic_SFXTemplate copied, shown and linked to Hips once (+0x324, +0x328); with
        // `sound` item 0x11D (Zmb_Nurse_Focus) looping into +0x224
        puppet_->channelSet(0x15, true, 0x7F);
        puppet_->channelSet(0x16, true, 0x30);
        if (magneticLink_ == -1)
            if (OBJ* model = templateObject(m_JammerMagnetic_SFXTemplate))
                if (OBJ* o = ai.OBJ_Duplicate(model)) {
                    ai.OBJ_ControlRenderSet(o, 1);
                    ai.OBJ_ControlApplySet(o, 1);
                    magneticRef_ = ai.OBJ_ObjRefGet(o);
                    if (magneticLink_ == -1) magneticLink_ = ai.TBL_LinkCreate(table_, kHips, o);
                }
        if (sound) puppet_->playSound(0x11D, jammerHum_, -1, -1, 0);  // 0x10274DE0

        return;
    }

    // 0x10268530: the channels off, the magnetic copy unlinked and destroyed; with `sound` the hum
    // stopped (0x10274FF0)
    puppet_->channelSet(0x15, false, 0x7F);
    puppet_->channelSet(0x16, false, 0x30);
    if (magneticLink_ != -1) {
        if (ai.TBL_LinkExists(table_, magneticLink_) != 0) ai.TBL_LinkDestroy(table_, magneticLink_);
        magneticLink_ = -1;
        ai.OBJ_DestroyRequest(ai.SCR_ObjRefResolve(magneticRef_));
    }

    if (sound) soundListStop(jammerHum_);
}

void CharacterVFX::ghostMake(core::Vec3 dir) {
    // 0x10268630: m_JammerTeleport_PuppetTemplate copied at the puppet's position facing `dir`
    // (vt+0x30 with the up (0, 0, 1)), placed (OBJ_PosSetCut), shown and applied (+0x32C); with
    // m_JammerTeleport_PuppetSFXTemplate, a copy of it (not destroyable: 0x1011FDF0(0, 0)) and of
    // m_JammerTeleport_SFXTemplate, both at the ghost's matrix and linked to its Hips with the
    // effects' frame, shown and applied (the first's reference +0x330). (Their MOTION bodies' vt+0x40:
    // [I] as the effects', nothing here)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = templateObject(m_JammerTeleport_PuppetTemplate);
    OBJ* ghost = model ? ai.OBJ_Duplicate(model) : nullptr;

    if (!ghost) return;
    core::Vec3 pos = puppet_->object->posGet();
    const core::Vec3 up{0, 0, 1};  // DAT_1035C0E8
    ghost->sightBankingSet(&dir, &up);
    ai.OBJ_PosSetCut(ghost, &pos);
    ghost->controlRenderSet(true);  // vt+0x74(1)
    ai.OBJ_ControlApplySet(ghost, 1);  // vt+0x6C(1)
    ghostRef_ = ai.OBJ_ObjRefGet(ghost);
    OBJ* trailModel = templateObject(m_JammerTeleport_PuppetSFXTemplate);
    if (!trailModel) return;
    OBJ* trail = ai.OBJ_Duplicate(trailModel);
    OBJ* flashModel = templateObject(m_JammerTeleport_SFXTemplate);
    OBJ* flash = flashModel ? ai.OBJ_Duplicate(flashModel) : nullptr;

    if (!trail || !flash) return;  // [I] (the DLL goes on with them)
    if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(trail)) fx->canBeDestroyedSet(false, false);
    core::Mat4 m;
    ghost->matrixGetM44(&m);  // vt+0x3C
    const core::Mat4 offset = hipsOffset();
    trail->matrixSetM44(&m);  // vt+0x40
    flash->matrixSetM44(&m);
    MDF* table = ai.OBJ_MDFGet(ghost, kTable, 0);
    ai.TBL_LinkOffsetSet(table, ai.TBL_LinkCreate(table, kHips, trail), &offset);
    ai.TBL_LinkOffsetSet(table, ai.TBL_LinkCreate(table, kHips, flash), &offset);
    trail->controlRenderSet(true);
    ai.OBJ_ControlApplySet(trail, 1);
    flash->controlRenderSet(true);
    ai.OBJ_ControlApplySet(flash, 1);
    ghostSfxRef_ = ai.OBJ_ObjRefGet(trail);
}

void CharacterVFX::ghostDestroy() {
    // 0x10268930: the ghost hidden, stopped and destroyed; its trail let go (0x10272820)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ghostRef_) {
        if (OBJ* g = ai.SCR_ObjRefResolve(ghostRef_)) {
            g->controlRenderSet(false);
            ai.OBJ_ControlApplySet(g, 0);
            ai.OBJ_DestroyRequest(g);
        }

        ghostRef_ = nullptr;
    }

    if (ghostSfxRef_) {
        Puppet::effectDestroy(ghostSfxRef_);
        ghostSfxRef_ = nullptr;
    }
}

void CharacterVFX::teleportFlash() {
    // 0x102685F0: m_JammerTeleport_SFXTemplate at the puppet's object (its matrix, no bone,
    // destroyable)
    core::Mat4 m;
    puppet_->object->matrixGetM44(&m);
    puppet_->effectSpawn(m_JammerTeleport_SFXTemplate, 0, &m, true);
}

void CharacterVFX::explodingDeath(f32 time) {
    // 0x102682B0: the Death channel (0x17) on for regions 0x7F for `time` (+0x320, its clock +0x31C
    // from 0, the update's); m_JammerExplodingDeath_SFXTemplate copied, shown and applied at the
    // Hips' world position (SKL_GlobalTranslationGet)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    deathShaderTime_ = time;
    deathShaderClock_ = 0.0f;
    puppet_->channelSet(0x17, true, 0x7F);
    OBJ* model = templateObject(m_JammerExplodingDeath_SFXTemplate);
    OBJ* o = model ? ai.OBJ_Duplicate(model) : nullptr;
    if (!o) return;
    ai.OBJ_ControlRenderSet(o, 1);
    ai.OBJ_ControlApplySet(o, 1);
    core::Vec3 hips{};
    ai.SKL_GlobalTranslationGet(skeleton_, kHips, &hips);
    ai.OBJ_PosSetCut(o, &hips);
}

void CharacterVFX::deathShaderUpdate(f32 dt) {
    // 0x1026AC20's part: the Death channel's clock (+0x31C, −1 off); past +0x320, the channel off
    if (deathShaderClock_ < 0.0f) return;
    deathShaderClock_ = deathShaderClock_ + dt;
    if (deathShaderTime_ < deathShaderClock_) {
        deathShaderClock_ = -1.0f;
        puppet_->channelSet(0x17, false, 0x7F);
    }
}

}  // namespace rabbids
