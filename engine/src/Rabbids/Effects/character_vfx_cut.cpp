// rabbids::CharacterVFX's cuts and head stages: CUT (0x102663C0), the half head (0x102678D0),
// the head off (0x10267940), the finishing blow's head smash (0x10267630) and an explosion's cuts
// (0x102673F0). docs/gameplay/gore.md 4.1, 4.2, 5.1, 5.2.

#include <cmath>

#include "Rabbids/Effects/character_vfx.h"
#include "Rabbids/Effects/gore_log.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"

namespace Rabbids {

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

}  // namespace Rabbids
