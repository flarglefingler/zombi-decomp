#include "Rabbids/Effects/character_vfx.h"

#include <cmath>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"

#pragma clang fp contract(off)

namespace rabbids {

namespace {
void rotationSet(core::Mat4& matrix, const core::Vec3 rows[3]) {
    for (int i = 0; i < 3; ++i) {
        matrix.m[i * 4] = rows[i].x;
        matrix.m[i * 4 + 1] = rows[i].y;
        matrix.m[i * 4 + 2] = rows[i].z;
    }
}
} // namespace

void CharacterVFX::decayStart() {
    // 0x10265D90. Choose normal decay first; burnStop replaces it with ashes
    // only if burning is still active at this instant.
    if (decaying_ || !enabled_ || !puppet_) return;
    decaying_ = true;
    hook("decay 0x10265D90");
    decayTemplate_ = normalDecay_;
    for (auto*& fx : hitFx_) Puppet::effectDestroy(fx);
    hitFx_.clear();
    for (auto*& fx : splashFx_) Puppet::effectDestroy(fx);
    splashFx_.clear();
    mouthStop();
    Puppet::effectDestroy(puddleFx_);
    puddleArmed_ = false;
    burnStop();

    // Electrified/skeleton variants remain in T65; no such state is produced here.
    if (headOff_) {
        headOff_ = false;
        Puppet::effectDestroy(headshotFx_);
        Puppet::effectDestroy(bloodspurtFx_);
    }

    if (halfHeadShown_) {
        halfHeadShown_ = false;
        Puppet::effectDestroy(halfHeadFx_);
    }

    if (headSmashed_) {
        headSmashed_ = false;
        Puppet::effectDestroy(headSmashFx_);
    }

    if (exploded_) {
        exploded_ = false;
        Puppet::effectDestroy(explodedFx_);
    }

    jammerLookSet(false, true);
    ghostDestroy();
    puppet_->channelSet(0x3D, false, 0x30);
    Puppet::effectDestroy(superBodyFx_);
    super_ = false;
    Puppet::effectDestroy(spitterBodyFx_);
    spitter_ = false;
    Puppet::effectDestroy(screamerAuraFx_);
    Puppet::effectDestroy(screamBurstFx_);
    curtainClear();
    puppet_->channelSet(0xC, false, 0x7F);
    puppet_->channelSet(0xD, false, 0x7F);
    puppet_->channelSet(0xB, true, 0x7F);
    puppet_->channelFloatSet(0xB, 0x1C, 0);

    decayFirstUpdate_ = true;
    decayHidden_ = false;
    const auto& ai = *g_AIFunctionTable;
    if (skeleton_) {
        core::Mat4 matrix;
        ai.SKL_GlobalGet(skeleton_, i64(u64(m_BoneId_Default)), &matrix);
        const int axis = std::fabs(matrix.m[6]) < std::fabs(matrix.m[2]) ? 4 : 0;
        core::Vec3 rows[3];
        frameRows({matrix.m[axis], matrix.m[axis + 1], matrix.m[axis + 2]}, {0, 0, 1}, rows);
        rotationSet(matrix, rows);
        decayFx_ = puppet_->effectSpawn(decayTemplate_, 0, &matrix, false);
        if (decayFx_) decayAlign();
    }

    rainFxClear(); // 0x10266250: use the existing cleanup, no weather change
}

void CharacterVFX::decayAlign() {
    // 0x1026AE00: follow Hips, Z opposite the ragdoll's contact normal, Y
    // from the puppet sight. The normal is the entity's vt+0x80 report +0x6C.
    if (!decayFx_ || !puppet_ || !skeleton_ || !g_physics_Interface) return;
    const auto& ai = *g_AIFunctionTable;
    OBJ* fx = ai.SCR_ObjRefResolve(decayFx_);
    if (!fx) return;
    MDF* m = ai.OBJ_MDFGet(puppet_->object, 0x44, 1);
    auto* entity = m ? g_physics_Interface->entityGet(m) : nullptr;
    if (!entity) return;
    core::Vec3 normal, position;
    entity->contactNormalGet(&normal);
    normal = {-normal.x, -normal.y, -normal.z};
    ai.SKL_GlobalTranslationGet(skeleton_, i64(u64(0xDED10611u)), &position);
    core::Mat4 matrix = core::Mat4::identity();
    if ((normal.x * normal.x + normal.y * normal.y) + normal.z * normal.z >= 1e-7f) {
        core::Vec3 rows[3];
        frameZY(normal, puppet_->object->sightGet(), rows);
        rotationSet(matrix, rows);
    }

    matrix.m[12] = position.x;
    matrix.m[13] = position.y;
    matrix.m[14] = position.z;
    fx->matrixSetM44(&matrix);  // OBJ_MatrixSetM44 (1108), the object's vt+0x40
}

void CharacterVFX::decayUpdate() {
    // 0x102661A0: skip the first opacity read's decision. These are the
    // authored material animation outputs, not a replacement CPU fade.
    decayAlign();
    if (!decaying_) return;
    const f32 opacity = puppet_->channelFloatGet(0xB, 0x1E);
    if (decayFirstUpdate_)
        decayFirstUpdate_ = false;
    else if (opacity == 1.0f) {
        puppet_->channelSet(0, false, 0x7F);
        decayHidden_ = true;
    }

    if (decayHidden_ && puppet_->channelFloatGet(0xB, 0x1D) == 1.0f) decayStop();
}

void CharacterVFX::decayStop() {
    // 0x10266160 -> 0x102697F0: release stuck bolts even if no decay was active.
    const auto& ai = *g_AIFunctionTable;
    for (const StuckProjectile& s : stuckProjectiles_) {
        if (table_ && ai.TBL_LinkExists(table_, s.link)) ai.TBL_LinkDestroy(table_, s.link);
        if (OBJ* bolt = ai.SCR_ObjRefResolve(s.object)) ai.OBJ_DestroyRequest(bolt);
    }

    stuckProjectiles_.clear();
    if (decaying_) {
        decaying_ = false;
        hook("decay end 0x10266160");
        Puppet::effectDestroy(decayFx_);
        enabled_ = false;
    }
}

} // namespace rabbids
