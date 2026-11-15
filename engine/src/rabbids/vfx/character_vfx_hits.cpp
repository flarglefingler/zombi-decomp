// rabbids::CharacterVFX's blood: a hit's (0x10267A00), the splash behind it (0x102657C0) and the
// pool under the body (0x10265610, never armed). docs/gameplay/gore.md 3.2, 3.4, 11, 13.

#include <bit>

#include "abi/physics.h"
#include "abi/texture_projector.h"
#include "rabbids/vfx/character_vfx.h"
#include "rabbids/vfx/gore_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/random.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {
constexpr i64 kSkeleton = 6;
constexpr u32 kHead = 0x07C159A2, kSpine = 0x530EC1CB, kLeftLeg = 0x060DF401, kRightLeg = 0x863D09FC;
constexpr u32 kLeftForeArm = 0x89B93A80, kRightForeArm = 0x7257A1AA;

// A template's reference loaded (+8 > 0, +4 its object): [I] its key resolves to the kit's model
bool loaded(u32 key) { return key != 0 && g_ai_EngineInterface->zd_ObjectGet(key) != nullptr; }

// The generator's next value as a float
f32 lcg() { return f32(i32(g_zd_Random.step())); }

core::Mat4 placed(const core::Vec3 rows[3], core::Vec3 pos) {
    core::Mat4 m = core::Mat4::identity();
    for (int r = 0; r < 3; r++) {
        m.m[4 * r] = rows[r].x;
        m.m[4 * r + 1] = rows[r].y;
        m.m[4 * r + 2] = rows[r].z;
        m.m[4 * r + 3] = 0;
    }

    m.m[12] = pos.x;
    m.m[13] = pos.y;
    m.m[14] = pos.z;
    m.m[15] = 1;

    return m;
}
}  // namespace

void CharacterVFX::hitEffect(core::Vec3 pos, core::Vec3 dir, f32 damage, u32 type, i32 weaponType, i32 level, u32 bone,
                             bool armour) {
    // 0x10267A00
#pragma clang fp contract(off)
    (void)damage;  // (the hole's, 0x10267F70)
    if (decaying_ || !enabled_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const HitEntry& h : hits_) {
        if (h.weapon != weaponType) continue;  // (no break: the bat's two entries both play)
        u32 t = h.sfxTemplate;
        if ((type & 0x200) && loaded(h.sfxTemplateFire)) t = h.sfxTemplateFire;
        if (armour && loaded(h.sfxTemplateArmored)) t = h.sfxTemplateArmored;
        if (loaded(t)) {
            core::Vec3 up{0, 0, 1};  // DAT_1035C0E8
            if (h.randomRotate) {
                const f32 a = ai.MTH_FloatRand(0.0f, 6.2831855f);  // 0x40C90FDB
                up = rotateCW(up, a, dir);                       // 0x103016D0 -> 0x10301500
            }

            core::Vec3 rows[3];
            frameZY(dir, up, rows);  // 0x102FF9F0: Z the direction, Y up
            const core::Mat4 m = placed(rows, pos);
            hitFx_.push_back(puppet_->effectSpawn(t, 0, &m, true));  // +0x2A0
        }

        // The hole's size, one draw for every entry
        const f32 size = lcg() * ((h.holeSizeMax - h.holeSizeMin) * 7.629453e-06f) + h.holeSizeMin;

        // 0x10267F70: queued for MATANIM_AddHole (empty on PC, gore.md 7.3) only with m_bCanGetHoles
        if (0.0f < size && canGetHoles_) hook("hole 0x10267F70");
    }

    // The wound on the hit bone: its region and size (0x10116070 for the spine)
    const f32 k33 = std::bit_cast<f32>(0x354CCD33u), k32 = std::bit_cast<f32>(0x354CCD32u);
    const i32 channel = level == 3 ? 0xF : 0xE;
    i32 region;
    f32 s;

    if (bone == kHead) {
        region = 1;
        s = lcg() * k33 + 0.1f;
    } else if (bone == kSpine) {
        region = 4;
        s = lcg() * (0.3f - 0.2f) * 7.629453e-06f + 0.2f;
    } else if (bone == kLeftForeArm || bone == kRightForeArm) {
        region = 4;
        s = lcg() * k33 + 0.1f;
    } else if (bone == kLeftLeg || bone == kRightLeg) {
        region = 2;
        s = lcg() * k32 + 0.15f;
    } else {
        return;
    }

    if (!(0.0f < s)) return;
    zd_MDF* skeleton = ai.OBJ_MDFGet(puppet_->object, kSkeleton, 0);
    core::Vec3 bonePos;
    ai.SKL_GlobalTranslationGet(skeleton, i64(u64(bone)), &bonePos);
    const i64 rank = ai.SKL_RankByChannelGet(skeleton, i64(u64(bone)));

    // The descriptor (0x1011F710): the texture drawn after the roll
    zd_TextureProjectorDesc d;
    d.width = d.height = s * 0.4f;
    d.roll = lcg() * 4.793727e-05f - 3.1415927f;
    d.farPlane = 1.0f;
    d.nearPlane = -1.0f;
    d.origin = bonePos;
    d.direction = dir;
    const i32 n = i32(projectedTextures_.size());
    const i32 pick = i32(g_zd_Random.step()) % (n < 0 ? -n : n);
    d.texture = projectedTextures_[size_t(pick)];

    // 0x10271400(region, channel, desc, rank, 1): the Shape_Manager's projection on the material
    // channel's entries of the region (0x10279FF0: MATANIM_AddProjDesc, gore.md 7.2)
    const i32 entries = puppet_->channelProjectionAdd(region, channel, &d, i32(rank), true);
    zd_GoreEvent e;
    e.kind = zd_GoreEvent::kWound;
    e.owner = puppet_->object;
    e.bone = bone;
    e.position = bonePos;
    e.axisZ = dir;
    e.size = d.width;
    e.roll = d.roll;
    e.templateKey = d.texture;
    e.channel = channel;
    e.region = region;
    e.rank = i32(rank);
    e.count = entries;
    zd_GoreLogAdd(e);
}

void CharacterVFX::splash(core::Vec3 pos, core::Vec3 dir, bool tilted) {
    // 0x102657C0
#pragma clang fp contract(off)
    if (!loaded(bloodSplash_) || decaying_ || !enabled_) return;
    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* params = phys.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* ray = phys.zd_RayNew();                      // vt+0xBC
    core::Vec3 v{-dir.x, -dir.y, -dir.z};

    if (tilted) v = vecSlerp(v, {0, 0, 1}, 0.25f, true);  // 0x103006B0 toward DAT_1035C0E8
    const core::Vec3 delta{v.x * -5.0f, v.y * -5.0f, v.z * -5.0f};
    ray->zd_Set(&pos, &delta);
    params->zd_IgnoreObject(puppet_->object);
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* r = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), ray, 1, params);
    phys.zd_QueriesRun(0);
    if (r && r->zd_CountGet() != 0) {
        const physics::zd_CastHit* h = r->zd_HitGet(0);
        core::Vec3 rows[3];
        frameZY(v, {0, 1, 0}, rows);  // 0x102FF9F0 with DAT_1035C0DC
        const core::Mat4 m = placed(rows, h->position);
        splashFx_.push_back(puppet_->effectSpawn(bloodSplash_, 0, &m, true));  // +0x2B0
    }

    // (0x1003C1F0: the query's objects released)
    if (r) phys.zd_ResultRelease(r);
    phys.zd_QueryParamsRelease(params);
    phys.zd_RayRelease(ray);
}

void CharacterVFX::puddle() {
    // 0x10265610. Unreachable as in the original: the trigger (+0x1C0) is never armed
    // (known-bugs.md #52)
#pragma clang fp contract(off)
    if (!puddleArmed_ || puddleFx_ || decaying_ || !enabled_) return;

    // vt+0xB4 (the 0 pushed with it is read by neither 0x1005E9D0 nor BunnyPuppet's 0x1008D780)
    if (!puppet_->atRest()) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;

    // 0x1003C1C0: the query's params (vt+0xF4) and ray (vt+0xBC)
    physics::zd_QueryParams* params = phys.zd_QueryParamsNew();
    physics::zd_Ray* ray = phys.zd_RayNew();
    core::Vec3 pos{0, 0, 0};  // DAT_1039A3B0, then m_BoneId_Default's on the skeleton (+0x1A8)

    ai.SKL_GlobalTranslationGet(skeleton_, i64(u64(boneDefault_)), &pos);
    const core::Vec3 up{0, 0, 1};  // DAT_1035C0E8
    const core::Vec3 delta{up.x * -0.5f, up.y * -0.5f, up.z * -0.5f};
    ray->zd_Set(&pos, &delta);
    params->zd_IgnoreObject(puppet_->object);  // +0x1A4's object

    // 0x1003CAA0(1, 0): both committed, one hit in world 0, the queries run
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* r = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), ray, 1, params);
    phys.zd_QueriesRun(0);
    if (r && r->zd_CountGet() != 0) {
        const physics::zd_CastHit* h = r->zd_HitGet(0);  // 0x1003CB20(0)
        core::Vec3 rows[3];

        // 0x102FF9F0: Z the hit's normal (+0x28), Y the puppet's object's sight (its vt+0x2C,
        // 0x710970)
        frameZY(h->normal, puppet_->object->zd_SightGet(), rows);
        const core::Mat4 m = placed(rows, {h->position.x, h->position.y, h->position.z + 0.01f});
        puddleFx_ = puppet_->effectSpawn(bloodPuddle_, 0, &m, false);  // 0x102728D0(+0xE8, 0, m, 0)
    }

    // 0x1003C1F0: the query's objects released
    if (r) phys.zd_ResultRelease(r);
    phys.zd_QueryParamsRelease(params);
    phys.zd_RayRelease(ray);
}

}  // namespace rabbids
