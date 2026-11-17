#include <cmath>
#include <bit>

#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Abi/Physics.h"
#include "Abi/TextureProjector.h"
#include "Rabbids/Math/Vector.h"

// CharacterVfxHits (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   character_vfx_cut.cpp                         (no class of its own)
//   character_vfx_hits.cpp                        (no class of its own)

namespace Rabbids {

// rabbids::CharacterVFX's cuts and head stages: CUT (0x102663C0), the half head (0x102678D0),
// the head off (0x10267940), the finishing blow's head smash (0x10267630) and an explosion's cuts
// (0x102673F0). docs/gameplay/gore.md 4.1, 4.2, 5.1, 5.2.
namespace {
constexpr u32 kHead = 0x07C159A2, kHeadDeform1 = 0x64C9BE01, kNeck = 0x8023796D, kSpine = 0x530EC1CB;
constexpr u32 kLeftForeArm = 0x89B93A80, kRightForeArm = 0x7257A1AA, kLeftLeg = 0x060DF401, kRightLeg = 0x863D09FC;
constexpr u32 kLeftUpLeg = 0x176183F0, kRightUpLeg = 0x757F1291, kLeftArm = 0xEB830ADA, kRightArm = 0x6BB3F727;

// [I] The game flags' "Japan version" (DAT_10379E8C +0x1139): set only for territory 2, which the
// PC's boot never reports (gore.md 10)
constexpr bool kJapan = false;

// The part's stump bone and ragdoll body (0x10265370's map, built per call)
struct Stump {
    u32 part, bone;
    i32 body;
};

constexpr Stump kStumps[] = {
    {0x863D09FC, kRightUpLeg, 4},  // RightLeg
    {0x060DF401, kLeftUpLeg, 3},   // LeftLeg
    {0x89B93A80, kLeftArm, 8},     // LeftForeArm
    {0x7257A1AA, kRightArm, 10},   // RightForeArm
    {kHead, kNeck, 6},
    {kHeadDeform1, kHead, -1},
};
}  // namespace

void CharacterVFX::cut(u32 part) {
    // 0x102663C0
#pragma clang fp contract(off)
    if (!m_bCanGetDismembered || boneCut(part)) return;
    const Stump* s = nullptr;
    for (const Stump& x : kStumps)
        if (x.part == part) s = &x;
    if (!s) return;
    cut_.insert(part);  // (0x10264B00 on +0x2CC)
    GoreEvent e;     // (tools: ZOMBI --headless --gore)
    e.kind = GoreEvent::kCut;
    e.owner = puppet_->object;
    e.bone = part;
    goreLogAdd(e);

    // The ragdoll's body off: the object's MOTION 1 (physics vt+0x2C -> vt+0x28(body) -> vt+0xDC(0))
    if (MDF* motion = g_AIFunctionTable->OBJ_MDFGet(puppet_->object, 0x44, 1); motion && s->body != -1)
        g_physics_Interface->entityGet(motion)->bodyGet(u32(s->body))->enableSet(false);
    if (part == kHead) {
        headOff(s->bone);
        return;
    }

    if (part == kHeadDeform1) {
        halfHead(s->bone);
        return;
    }

    // A limb. (The projectiles stuck on the part (+0x2C0, 0x10268F70) unlinked and dropped: [I]
    // none, no such weapon.) The frame: the stump bone's world matrix's Y as the sight and X as the
    // banking (0x102FF6F0), at the part's position
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Mat4 g = Gear::Mat4::identity();
    ai.SKL_GlobalGet(skeleton_, i64(u64(s->bone)), &g);
    Gear::Vec3 rows[3];
    frameRows({g.m[4], g.m[5], g.m[6]}, {g.m[0], g.m[1], g.m[2]}, rows);
    Gear::Vec3 p;
    ai.SKL_GlobalTranslationGet(skeleton_, i64(u64(part)), &p);
    Gear::Mat4 m = Gear::Mat4::identity();
    for (int r = 0; r < 3; r++) {
        m.m[4 * r] = rows[r].x;
        m.m[4 * r + 1] = rows[r].y;
        m.m[4 * r + 2] = rows[r].z;
        m.m[4 * r + 3] = 0;
    }

    m.m[12] = p.x;
    m.m[13] = p.y;
    m.m[14] = p.z;
    m.m[15] = 1;

    // The candidates: every entry flagged for this limb, the pendulums apart
    std::vector<u32> stumps, pendulums;
    for (const Dismemberment& d : m_Dismemberment_Templates) {
        const bool mine = (d.leftLeg && s->bone == kLeftUpLeg) || (d.rightLeg && s->bone == kRightUpLeg) ||
                          (d.leftArm && s->bone == kLeftArm) || (d.rightArm && s->bone == kRightArm);
        if (!mine) continue;
        if (d.pendulum)
            pendulums.push_back(d.sfxTemplate);
        else
            stumps.push_back(kJapan ? d.sfxTemplateJapan : d.sfxTemplate);
    }

    // A stump drawn (0x10046D90), spawned on the stump bone, kept (+0x2E0)
    if (!stumps.empty()) {
        const i32 i = randomRange(0, i32(stumps.size()));
        cutFx_.push_back(puppet_->effectSpawn(stumps[size_t(i)], s->bone, &m, false));
    }

    // Half the time (a table draw against m_Pendulum_Probability) a pendulum too
    if (!kJapan && !pendulums.empty() && g_zd_RandomTable.next() <= m_Pendulum_Probability) {
        const i32 i = randomRange(0, i32(pendulums.size()));
        cutFx_.push_back(puppet_->effectSpawn(pendulums[size_t(i)], s->bone, &m, false));
    }
}

void CharacterVFX::halfHead(u32 bone) {
    // 0x102678D0
    if (halfHeadShown_ || headOff_ || decaying_ || !enabled_) return;
    halfHeadShown_ = true;
    halfHeadFx_ =
        puppet_->effectSpawn(kJapan ? halfHeadshotJapan_ : m_HalfHeadshot_SFXTemplate, bone, nullptr, false);  // +0x25C
}

void CharacterVFX::headOff(u32 bone) {
    // 0x10267940
    if (headOff_ || decaying_ || !enabled_) return;
    headOff_ = true;
    mouthStop();  // 0x10265500
    if (halfHeadShown_) {
        halfHeadShown_ = false;
        Puppet::effectDestroy(halfHeadFx_);
    }

    headshotFx_ =
        puppet_->effectSpawn(kJapan ? headshotJapan_ : m_Headshot_SFXTemplate, bone, nullptr, false);  // +0x254
    bloodspurtFx_ = puppet_->effectSpawn(m_Headshot_Bloodspurt_SFXTemplate, bone, nullptr, false);  // +0x258
}

void CharacterVFX::headSmash() {
    // 0x10267630
#pragma clang fp contract(off)
    if (headSmashed_ || !enabled_) return;
    headSmashed_ = true;

    // The neck's horizon (its world X axis) made level and unit: the effect's X; Z up (0, 0, 1)
    // normalised; Y = Z × X normalised
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 zl = 1.0f / std::sqrt(0.0f * 0.0f + 0.0f * 0.0f + 1.0f * 1.0f);
    const Gear::Vec3 z{zl * 0.0f, zl * 0.0f, zl * 1.0f};
    Gear::Vec3 h{0, 0, 1};  // (the global it starts from, DAT_1035C0E8)

    ai.SKL_GlobalHorizonGet(skeleton_, i64(u64(kNeck)), &h);
    const f32 hl = 1.0f / std::sqrt(h.x * h.x + h.y * h.y);
    const Gear::Vec3 x{hl * h.x, hl * h.y, hl * 0.0f};
    const f32 cz = x.y * z.x - x.x * z.y;
    Gear::Vec3 y{z.y * x.z - x.y * z.z, x.x * z.z - z.x * x.z, cz};
    const f32 yl = 1.0f / std::sqrt(y.x * y.x + y.y * y.y + cz * cz);

    y = {yl * y.x, yl * y.y, yl * cz};
    Gear::Mat4 m = Gear::Mat4::identity();  // (0x10048FB0)
    m.m[0] = y.x, m.m[1] = y.y, m.m[2] = y.z;
    m.m[4] = z.x, m.m[5] = z.y, m.m[6] = z.z;
    m.m[8] = x.x, m.m[9] = x.y, m.m[10] = x.z;
    Gear::Mat4 neck = Gear::Mat4::identity();
    ai.SKL_GlobalGet(skeleton_, i64(u64(kNeck)), &neck);
    m.m[12] = neck.m[12];
    m.m[13] = neck.m[13];
    m.m[14] = neck.m[14];
    headSmashFx_ =
        puppet_->effectSpawn(kJapan ? finishHimJapan_ : m_FinishHim_SFXTemplate, kNeck, &m, false);  // +0x260
}

u32 CharacterVFX::explode(i32 limbs, bool head) {
    // 0x102673F0: once (+0x1BC), not decaying (+0x1BE) and enabled (+0x1C1)
    u32 bone = kSpine;
    if (exploded_ || decaying_ || !enabled_) return bone;
    exploded_ = true;
    explodedFx_ = puppet_->effectSpawn(m_Exploded_SFXTemplate, m_BoneId_Default, nullptr, false);  // +0x270, 0x102728D0

    // The parts it may cut: the head (with `head`), the forearms, the legs; `limbs` times, one of
    // those left drawn (the generator modulo their count), cut, and replaced by the last. The bone
    // given: the first cut, then the next cut while it's a forearm, the head over a leg
    std::vector<u32> parts;
    if (head) parts.push_back(kHead);  // (0x10107270)
    for (u32 p : {kLeftForeArm, kRightForeArm, kLeftLeg, kRightLeg}) parts.push_back(p);
    for (u32 n = u32(limbs); n != 0; n--) {
        if (parts.empty()) continue;
        const i32 count = i32(parts.size());
        const size_t i = size_t(i32(g_zd_Random.step()) % count);
        cut(parts[i]);  // 0x102663C0
        if (bone == kLeftLeg || bone == kRightLeg) {
            if (parts[i] == kHead) bone = kHead;
        } else if (bone != kHead) {
            bone = parts[i];
        }

        parts[i] = parts.back();
        parts.pop_back();
    }

    return bone;
}

// rabbids::CharacterVFX's blood: a hit's (0x10267A00), the splash behind it (0x102657C0) and the
// pool under the body (0x10265610, never armed). docs/gameplay/gore.md 3.2, 3.4, 11, 13.
namespace {
constexpr i64 kSkeleton = 6;
// (the bone hashes kHead, kSpine, kLeftLeg, kRightLeg, kLeftForeArm and kRightForeArm are the first part's)

// A template's reference loaded (+8 > 0, +4 its object): [I] its key resolves to the kit's model
bool loaded(u32 key) { return key != 0 && g_ai_EngineInterface->objectGet(key) != nullptr; }

// The generator's next value as a float
f32 lcg() { return f32(i32(g_zd_Random.step())); }

Gear::Mat4 placed(const Gear::Vec3 rows[3], Gear::Vec3 pos) {
    Gear::Mat4 m = Gear::Mat4::identity();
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

void CharacterVFX::hitEffect(Gear::Vec3 pos, Gear::Vec3 dir, f32 damage, u32 type, i32 weaponType, i32 level, u32 bone,
                             bool armour) {
    // 0x10267A00
#pragma clang fp contract(off)
    (void)damage;  // (the hole's, 0x10267F70)
    if (decaying_ || !enabled_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const HitEntry& h : m_Hit_SFXTemplates) {
        if (h.weapon != weaponType) continue;  // (no break: the bat's two entries both play)
        u32 t = h.sfxTemplate;
        if ((type & 0x200) && loaded(h.sfxTemplateFire)) t = h.sfxTemplateFire;
        if (armour && loaded(h.sfxTemplateArmored)) t = h.sfxTemplateArmored;
        if (loaded(t)) {
            Gear::Vec3 up{0, 0, 1};  // DAT_1035C0E8
            if (h.randomRotate) {
                const f32 a = ai.MTH_FloatRand(0.0f, 6.2831855f);  // 0x40C90FDB
                up = rotateCW(up, a, dir);  // 0x103016D0 -> 0x10301500
            }

            Gear::Vec3 rows[3];
            frameZY(dir, up, rows);  // 0x102FF9F0: Z the direction, Y up
            const Gear::Mat4 m = placed(rows, pos);
            hitFx_.push_back(puppet_->effectSpawn(t, 0, &m, true));  // +0x2A0
        }

        // The hole's size, one draw for every entry
        const f32 size = lcg() * ((h.holeSizeMax - h.holeSizeMin) * 7.629453e-06f) + h.holeSizeMin;

        // 0x10267F70: queued for MATANIM_AddHole (empty on PC, gore.md 7.3) only with m_bCanGetHoles
        if (0.0f < size && m_bCanGetHoles) hook("hole 0x10267F70");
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
    MDF* skeleton = ai.OBJ_MDFGet(puppet_->object, kSkeleton, 0);
    Gear::Vec3 bonePos;
    ai.SKL_GlobalTranslationGet(skeleton, i64(u64(bone)), &bonePos);
    const i64 rank = ai.SKL_RankByChannelGet(skeleton, i64(u64(bone)));

    // The descriptor (0x1011F710): the texture drawn after the roll
    TextureProjectorDesc d;
    d.width = d.height = s * 0.4f;
    d.roll = lcg() * 4.793727e-05f - 3.1415927f;
    d.farPlane = 1.0f;
    d.nearPlane = -1.0f;
    d.origin = bonePos;
    d.direction = dir;
    const i32 n = i32(m_ProjectedTexture.size());
    const i32 pick = i32(g_zd_Random.step()) % (n < 0 ? -n : n);
    d.texture = m_ProjectedTexture[size_t(pick)];

    // 0x10271400(region, channel, desc, rank, 1): the Shape_Manager's projection on the material
    // channel's entries of the region (0x10279FF0: MATANIM_AddProjDesc, gore.md 7.2)
    const i32 entries = puppet_->channelProjectionAdd(region, channel, &d, i32(rank), true);
    GoreEvent e;
    e.kind = GoreEvent::kWound;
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
    goreLogAdd(e);
}

void CharacterVFX::splash(Gear::Vec3 pos, Gear::Vec3 dir, bool tilted) {
    // 0x102657C0
#pragma clang fp contract(off)
    if (!loaded(m_BloodSplash_SFXTemplate) || decaying_ || !enabled_) return;
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = phys.rayNew();  // vt+0xBC
    Gear::Vec3 v{-dir.x, -dir.y, -dir.z};

    if (tilted) v = vecSlerp(v, {0, 0, 1}, 0.25f, true);  // 0x103006B0 toward DAT_1035C0E8
    const Gear::Vec3 delta{v.x * -5.0f, v.y * -5.0f, v.z * -5.0f};
    ray->set(&pos, &delta);
    params->ignoreObject(puppet_->object);
    ray->commit();
    params->commit();
    physics::Result* r = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    if (r && r->countGet() != 0) {
        const physics::CastHit* h = r->hitGet(0);
        Gear::Vec3 rows[3];
        frameZY(v, {0, 1, 0}, rows);  // 0x102FF9F0 with DAT_1035C0DC
        const Gear::Mat4 m = placed(rows, h->position);
        splashFx_.push_back(puppet_->effectSpawn(m_BloodSplash_SFXTemplate, 0, &m, true));  // +0x2B0
    }

    // (0x1003C1F0: the query's objects released)
    if (r) phys.resultRelease(r);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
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
    physics::QueryParams* params = phys.queryParamsNew();
    physics::Ray* ray = phys.rayNew();
    Gear::Vec3 pos{0, 0, 0};  // DAT_1039A3B0, then m_BoneId_Default's on the skeleton (+0x1A8)

    ai.SKL_GlobalTranslationGet(skeleton_, i64(u64(m_BoneId_Default)), &pos);
    const Gear::Vec3 up{0, 0, 1};  // DAT_1035C0E8
    const Gear::Vec3 delta{up.x * -0.5f, up.y * -0.5f, up.z * -0.5f};
    ray->set(&pos, &delta);
    params->ignoreObject(puppet_->object);  // +0x1A4's object

    // 0x1003CAA0(1, 0): both committed, one hit in world 0, the queries run
    ray->commit();
    params->commit();
    physics::Result* r = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    if (r && r->countGet() != 0) {
        const physics::CastHit* h = r->hitGet(0);  // 0x1003CB20(0)
        Gear::Vec3 rows[3];

        // 0x102FF9F0: Z the hit's normal (+0x28), Y the puppet's object's sight (its vt+0x2C,
        // 0x710970)
        frameZY(h->normal, puppet_->object->sightGet(), rows);
        const Gear::Mat4 m = placed(rows, {h->position.x, h->position.y, h->position.z + 0.01f});
        puddleFx_ = puppet_->effectSpawn(m_BloodPuddle_SFXTemplate, 0, &m, false);  // 0x102728D0(+0xE8, 0, m, 0)
    }

    // 0x1003C1F0: the query's objects released
    if (r) phys.resultRelease(r);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
}

}  // namespace Rabbids
