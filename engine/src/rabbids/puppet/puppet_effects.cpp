// rabbids::Puppet's effects: an effect object spawned from a kit's template (0x102728D0).
// docs/gameplay/gore.md 2.3.

#include "rabbids/class_registration.h"
#include "rabbids/vfx/gore_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/vfx/sfx_particule_auto_destroy.h"
#include "rabbids/managers/shape_manager.h"

namespace rabbids {

namespace {
constexpr i64 kMotion = 0x44;  // the .mtn's component class
}  // namespace

void Puppet::zd_EffectsReset(bool) {
    // 0x10274510
    categorySet(0);
    for (auto& sound : signalSounds_) soundListStop(sound);
    signalSounds_.clear();
    ragdollFlagsSet(false, ragdollUsed());
}

zd_OBJRef* Puppet::effectSpawn(u32 templateKey, u32 bone, const core::Mat4* matrix, bool canBeDestroyed) {
    // 0x102728D0. The template's reference resolved and loaded (+8 > 0, +4 its object): [I] its
    // key, which the engine resolves to the kit's model (ai::EngineInterface's zd_ObjectGet)
    zd_OBJ* model = templateKey ? g_ai_EngineInterface->zd_ObjectGet(templateKey) : nullptr;
    if (!model) return nullptr;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* o = ai.OBJ_Duplicate(model);

    // An effect object's "can be destroyed" (0x1003E560: its SFX_ParticuleAutoDestroy; 0x1011FDF0
    // without the stop)
    if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(o))
        fx->canBeDestroyedSet(canBeDestroyed, false);

    // The place (local_88): the matrix, or the puppet's object's (vt+0x3C)
    core::Mat4 place;
    if (matrix) {
        place = *matrix;  // 0x10044650
    } else {
        object->zd_MatrixGetM44(&place);
    }

    if (bone == 0) {
        o->zd_MatrixSetM44(&place);  // vt+0x40
    } else {
        // Linked to the bone (TBL_LinkCreate on the puppet's table, +0x200) with an offset
        // (local_c8): the matrix relative to the bone's world matrix (SKL_GlobalGet, inverted by
        // 0x1005F560, 0x10012790: matrix × inverse(bone)); without a matrix the frame 0x102FF6F0
        // makes of the sight (0, 1, 0) and the banking (1, 0, 0): X (0, 0, -1), Y (0, 1, 0), Z
        // (1, 0, 0), the effect's Z along the bone's X axis
        core::Mat4 offset = core::Mat4::identity();
        if (matrix) {
            core::Mat4 boneMatrix = core::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
            ai.SKL_GlobalGet(skeleton_, i64(u64(bone)), &boneMatrix);
            offset = mulRows(*matrix, inverseRows(boneMatrix));
        } else {
            core::Vec3 rows[3];
            frameRows({0, 1, 0}, {1, 0, 0}, rows);  // DAT_1035C0DC, DAT_1035C0D0
            for (int r = 0; r < 3; r++) {
                offset.m[r * 4] = rows[r].x;
                offset.m[r * 4 + 1] = rows[r].y;
                offset.m[r * 4 + 2] = rows[r].z;
                offset.m[r * 4 + 3] = 0;
            }

            offset.m[12] = offset.m[13] = offset.m[14] = 0;
            offset.m[15] = 1;
        }

        o->zd_MatrixSetM44(&place);
        const i64 link = ai.TBL_LinkCreate(table_, i64(u64(bone)), o);
        ai.TBL_LinkOffsetSet(table_, link, &offset);
    }

    ai.OBJ_ControlApplySet(o, 1);
    ai.OBJ_ControlRenderSet(o, 1);

    // Every .mtn of it activated: physics::Interface vt+0x2C (the modifier's MOTION entity) and its
    // vt+0x40 (0x72CD10, the bodies each placed on their target, the pendulums' and the debris')
    const i64 bodies = ai.OBJ_MdfCountGetByType(o, kMotion);
    for (i64 i = 0; i < bodies; i++) {
        zd_MDF* motion = ai.OBJ_MDFGet(o, kMotion, i);
        if (physics::zd_Entity* entity = g_physics_Interface->zd_EntityGet(motion)) entity->zd_ResetBodiesToTargets();
    }

    zd_OBJRef* ref = ai.OBJ_ObjRefGet(o);

    // (tools: the spawn recorded for ZOMBI --headless --gore, rabbids/vfx/gore_log.h)
    zd_GoreEvent e;
    e.kind = zd_GoreEvent::kSpawn;
    e.object = o;
    e.owner = object;
    e.templateKey = templateKey;
    e.bone = bone;
    core::Mat4 m;
    o->zd_MatrixGetM44(&m);
    e.position = {m.m[12], m.m[13], m.m[14]};
    e.axisX = {m.m[0], m.m[1], m.m[2]};
    e.axisY = {m.m[4], m.m[5], m.m[6]};
    e.axisZ = {m.m[8], m.m[9], m.m[10]};
    zd_GoreLogAdd(e);

    return ref;
}

void Puppet::effectDestroy(zd_OBJRef*& ref) {
    // 0x10272820
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (zd_OBJ* o = ref ? ai.SCR_ObjRefResolve(ref) : nullptr) {
        if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(o))  // 0x1003E560
            fx->canBeDestroyedSet(true, true);
        else
            ai.OBJ_DestroyRequest(o);
    }

    ref = nullptr;
}

void Puppet::effectActiveSet(zd_OBJRef* ref, bool on) {
    // 0x10272890
    zd_OBJ* o = ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr;
    if (SFX_ParticuleAutoDestroy* fx = o ? instanceOf<SFX_ParticuleAutoDestroy>(o) : nullptr) fx->subFxActiveSet(on);
}

void Puppet::channelSet(i32 channel, bool on, u32 regions) {
    // 0x102742D0
    if (Shape_Manager* m = instanceOf<Shape_Manager>(object)) m->channelSet(channel, on, regions);
}

void Puppet::channelFloatSet(i32 channel, i32 param, f32 value) {
    // 0x102742F0
    if (Shape_Manager* m = instanceOf<Shape_Manager>(object)) m->channelFloatSet(channel, param, value);
}

f32 Puppet::channelFloatGet(i32 channel, i32 param) const {
    // 0x10274290
    const Shape_Manager* m = instanceOf<Shape_Manager>(object);
    return m ? m->channelFloatGet(channel, param) : 0.0f;
}

i32 Puppet::channelProjectionAdd(i32 region, i32 channel, const zd_TextureProjectorDesc* desc, i32 rank, bool attach) {
    // 0x10271400
    Shape_Manager* m = instanceOf<Shape_Manager>(object);
    return m ? m->channelProjectionAdd(region, channel, desc, rank, attach) : 0;
}

}  // namespace rabbids
