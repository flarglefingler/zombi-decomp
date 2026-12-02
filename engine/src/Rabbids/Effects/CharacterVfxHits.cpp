#include <cmath>
#include <bit>

#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Abi/Physics.h"
#include "Abi/TextureProjector.h"
#include "Rabbids/Math/Vector.h"

// CharacterVfxHits (source): the dismemberment, head and blood effects of rabbids::CharacterVFX, the part
// of a zombie's look that a weapon's hit changes. The first half (the cuts) cuts a limb or the head off,
// shows the half head and the head stages, smashes the head of a finishing blow and cuts the limbs of an
// explosion; the second half (the blood) spawns a hit's effects and wound, the splash behind a hit and
// the puddle under a body.
// Was: character_vfx_cut.cpp (the cuts and head stages), character_vfx_hits.cpp (the blood).
// Specified by docs/gameplay/gore.md (3 the hit effects, 4 and 5 the cuts and the head, 7 the wounds,
// 11 and 13 the splash and the pool); the other parts of the class are in CharacterVFX.cpp and
// CharacterVfxSpecials.cpp. This file is built with -ffp-contract=off (CMake), and cut, headSmash,
// hitEffect, splash and puddle each carry `#pragma clang fp contract(off)`: keep both where they are.

namespace Rabbids {

// rabbids::CharacterVFX's cuts and head stages: CUT (0x102663C0), the half head (0x102678D0),
// the head off (0x10267940), the finishing blow's head smash (0x10267630) and an explosion's cuts
// (0x102673F0). docs/gameplay/gore.md 4.1, 4.2, 5.1, 5.2.
namespace {
// The bone hashes of the parts and bones the cuts, the head stages and the wounds name
constexpr u32 kHead = 0x07C159A2;
constexpr u32 kHeadDeform1 = 0x64C9BE01;  // the head's deforming bone: its cut is the half head
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kSpine = 0x530EC1CB;
constexpr u32 kLeftForeArm = 0x89B93A80;
constexpr u32 kRightForeArm = 0x7257A1AA;
constexpr u32 kLeftLeg = 0x060DF401;
constexpr u32 kRightLeg = 0x863D09FC;
constexpr u32 kLeftUpLeg = 0x176183F0;
constexpr u32 kRightUpLeg = 0x757F1291;
constexpr u32 kLeftArm = 0xEB830ADA;
constexpr u32 kRightArm = 0x6BB3F727;

// The component class of an object's MOTION modifier (OBJ_MDFGet's type); its index 1 is the ragdoll's
constexpr i64 kMotion = 0x44;

// [I] The game flags' "Japan version" (DAT_10379E8C +0x1139): set only for territory 2, which the
// PC's boot never reports (gore.md 10)
constexpr bool kJapan = false;

// The part's stump bone and ragdoll body (0x10265370's map, built per call)
struct Stump {
    u32 part, bone;
    i32 body;
};

constexpr Stump kStumps[] = {
    // part, stump bone, ragdoll body
    {kRightLeg, kRightUpLeg, 4},     // RightLeg
    {kLeftLeg, kLeftUpLeg, 3},       // LeftLeg
    {kLeftForeArm, kLeftArm, 8},     // LeftForeArm
    {kRightForeArm, kRightArm, 10},  // RightForeArm
    {kHead, kNeck, 6},
    {kHeadDeform1, kHead, -1},
};
}  // namespace

void CharacterVFX::cut(u32 part) {
    // 0x102663C0
#pragma clang fp contract(off)
    // Ours (co-op, docs/after-finishing/coop.md 12.23): the host names it to the guests, which show it on their copy of the zombie
    CoopLink::goreSend(*puppet_, CoopLink::GoreKind::Cut, {}, {}, 0, 0, 0, 0, part, false);
    if (!m_bCanGetDismembered || boneCut(part)) return;
    const Stump* stump = nullptr;
    for (const Stump& candidate : kStumps)
        if (candidate.part == part) stump = &candidate;
    if (!stump) return;
    cut_.insert(part);  // (0x10264B00 on +0x2CC)
    GoreEvent event;    // (tools: ZOMBI --headless --gore)
    event.kind = GoreEvent::kCut;
    event.owner = puppet_->object;
    event.bone = part;
    goreLogAdd(event);

    // The ragdoll's body off: the object's MOTION 1 (physics vt+0x2C -> vt+0x28(body) -> vt+0xDC(0))
    if (MDF* motion = g_AIFunctionTable->OBJ_MDFGet(puppet_->object, kMotion, 1); motion && stump->body != -1)
        g_physics_Interface->entityGet(motion)->bodyGet(u32(stump->body))->enableSet(false);
    if (part == kHead) {
        headOff(stump->bone);
        return;
    }

    if (part == kHeadDeform1) {
        halfHead(stump->bone);
        return;
    }

    // A limb. (The projectiles stuck on the part (+0x2C0, 0x10268F70) unlinked and dropped: [I]
    // none, no such weapon.) The frame: the stump bone's world matrix's Y as the sight and X as the
    // banking (0x102FF6F0), at the part's position
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Mat4 boneMatrix = Gear::Mat4::identity();
    ai.SKL_GlobalGet(skeleton_, i64(u64(stump->bone)), &boneMatrix);
    Gear::Vec3 rows[3];
    frameRows({boneMatrix.m[4], boneMatrix.m[5], boneMatrix.m[6]}, {boneMatrix.m[0], boneMatrix.m[1], boneMatrix.m[2]},
              rows);
    Gear::Vec3 partPosition;
    ai.SKL_GlobalTranslationGet(skeleton_, i64(u64(part)), &partPosition);

    // (written out as the original does: calling `placed` here changes the compiler's registers)
    Gear::Mat4 frame = Gear::Mat4::identity();
    for (int r = 0; r < 3; r++) {
        frame.m[4 * r] = rows[r].x;
        frame.m[4 * r + 1] = rows[r].y;
        frame.m[4 * r + 2] = rows[r].z;
        frame.m[4 * r + 3] = 0;
    }

    frame.m[12] = partPosition.x;
    frame.m[13] = partPosition.y;
    frame.m[14] = partPosition.z;
    frame.m[15] = 1;

    // The candidates: every entry flagged for this limb, the pendulums apart
    std::vector<u32> stumps, pendulums;
    for (const Dismemberment& entry : m_Dismemberment_Templates) {
        const bool mine = (entry.leftLeg && stump->bone == kLeftUpLeg) ||
                          (entry.rightLeg && stump->bone == kRightUpLeg) ||
                          (entry.leftArm && stump->bone == kLeftArm) || (entry.rightArm && stump->bone == kRightArm);

        if (!mine) continue;
        if (entry.pendulum)
            pendulums.push_back(entry.sfxTemplate);
        else
            stumps.push_back(kJapan ? entry.sfxTemplateJapan : entry.sfxTemplate);
    }

    // A stump drawn (0x10046D90), spawned on the stump bone, kept (+0x2E0)
    if (!stumps.empty()) {
        const i32 drawn = randomRange(0, i32(stumps.size()));
        cutFx_.push_back(puppet_->effectSpawn(stumps[size_t(drawn)], stump->bone, &frame, false));
    }

    // Half the time (a table draw against m_Pendulum_Probability) a pendulum too
    if (!kJapan && !pendulums.empty() && g_zd_RandomTable.next() <= m_Pendulum_Probability) {
        const i32 drawn = randomRange(0, i32(pendulums.size()));
        cutFx_.push_back(puppet_->effectSpawn(pendulums[size_t(drawn)], stump->bone, &frame, false));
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
    // Ours (co-op, docs/after-finishing/coop.md 12.23): the host names it to the guests, which show it on their copy of the zombie
    CoopLink::goreSend(*puppet_, CoopLink::GoreKind::HeadSmash, {}, {}, 0, 0, 0, 0, 0, false);
    if (headSmashed_ || !enabled_) return;
    headSmashed_ = true;

    // The neck's horizon (its world X axis) made level and unit: the effect's X; Z up (0, 0, 1)
    // normalised; Y = Z × X normalised
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 upInverseLength = 1.0f / std::sqrt(0.0f * 0.0f + 0.0f * 0.0f + 1.0f * 1.0f);
    const Gear::Vec3 axisZ{upInverseLength * 0.0f, upInverseLength * 0.0f, upInverseLength * 1.0f};
    Gear::Vec3 horizon{0, 0, 1};  // (the global it starts from, DAT_1035C0E8)

    ai.SKL_GlobalHorizonGet(skeleton_, i64(u64(kNeck)), &horizon);
    const f32 horizonInverseLength = 1.0f / std::sqrt(horizon.x * horizon.x + horizon.y * horizon.y);
    const Gear::Vec3 axisX{horizonInverseLength * horizon.x, horizonInverseLength * horizon.y,
                           horizonInverseLength * 0.0f};
    const f32 crossZ = axisX.y * axisZ.x - axisX.x * axisZ.y;
    Gear::Vec3 axisY{axisZ.y * axisX.z - axisX.y * axisZ.z, axisX.x * axisZ.z - axisZ.x * axisX.z, crossZ};
    const f32 axisYInverseLength = 1.0f / std::sqrt(axisY.x * axisY.x + axisY.y * axisY.y + crossZ * crossZ);

    axisY = {axisYInverseLength * axisY.x, axisYInverseLength * axisY.y, axisYInverseLength * crossZ};
    Gear::Mat4 frame = Gear::Mat4::identity();  // (0x10048FB0)
    frame.m[0] = axisY.x;
    frame.m[1] = axisY.y;
    frame.m[2] = axisY.z;
    frame.m[4] = axisZ.x;
    frame.m[5] = axisZ.y;
    frame.m[6] = axisZ.z;
    frame.m[8] = axisX.x;
    frame.m[9] = axisX.y;
    frame.m[10] = axisX.z;
    Gear::Mat4 neckMatrix = Gear::Mat4::identity();
    ai.SKL_GlobalGet(skeleton_, i64(u64(kNeck)), &neckMatrix);
    frame.m[12] = neckMatrix.m[12];
    frame.m[13] = neckMatrix.m[13];
    frame.m[14] = neckMatrix.m[14];
    headSmashFx_ =
        puppet_->effectSpawn(kJapan ? finishHimJapan_ : m_FinishHim_SFXTemplate, kNeck, &frame, false);  // +0x260
}

u32 CharacterVFX::explode(i32 limbs, bool head) {
    // 0x102673F0: once (+0x1BC), not decaying (+0x1BE) and enabled (+0x1C1)
    // Ours (co-op, coop.md 12.23): the host names the explosion's own effect to the guests (no cuts: each cut below is named itself)
    CoopLink::goreSend(*puppet_, CoopLink::GoreKind::Explode, {}, {}, 0, 0, 0, 0, 0, head);
    u32 bone = kSpine;
    if (exploded_ || decaying_ || !enabled_) return bone;
    exploded_ = true;
    explodedFx_ = puppet_->effectSpawn(m_Exploded_SFXTemplate, m_BoneId_Default, nullptr, false);  // +0x270, 0x102728D0

    // The parts it may cut: the head (with `head`), the forearms, the legs; `limbs` times, one of
    // those left drawn (the generator modulo their count), cut, and replaced by the last. The bone
    // given: the first cut, then the next cut while it's a forearm, the head over a leg
    std::vector<u32> parts;
    if (head) parts.push_back(kHead);  // (0x10107270)
    for (u32 part : {kLeftForeArm, kRightForeArm, kLeftLeg, kRightLeg}) parts.push_back(part);
    for (u32 cutsLeft = u32(limbs); cutsLeft != 0; cutsLeft--) {
        if (parts.empty()) continue;
        const i32 count = i32(parts.size());
        const size_t choice = size_t(i32(g_zd_Random.step()) % count);
        cut(parts[choice]);  // 0x102663C0
        if (bone == kLeftLeg || bone == kRightLeg) {
            if (parts[choice] == kHead) bone = kHead;
        } else if (bone != kHead) {
            bone = parts[choice];
        }

        parts[choice] = parts.back();
        parts.pop_back();
    }

    return bone;
}

// rabbids::CharacterVFX's blood: a hit's (0x10267A00), the splash behind it (0x102657C0) and the
// pool under the body (0x10265610, never armed). docs/gameplay/gore.md 3.2, 3.4, 11, 13.
namespace {
constexpr i64 kSkeleton = 6;
// (the bone hashes kHead, kSpine, kLeftLeg, kRightLeg, kLeftForeArm and kRightForeArm are the first part's)

// The zombie's material animation channels of the wounds (gore.md 7.1, 7.2): the layer a hit's wound
// is projected on
constexpr i32 kBloodLightChannel = 0xE;  // Blood Light: the wound of a hit
constexpr i32 kBloodHeavyChannel = 0xF;  // Blood Heavy: the wound of a level-3 hit
constexpr i32 kHeavyHitLevel = 3;

// The Shape_Manager regions a wound goes to (gore.md 7.1: the head's is 1, the body's parts are bits)
constexpr i32 kHeadRegion = 1;
constexpr i32 kLowerBodyRegion = 2;
constexpr i32 kUpperBodyRegion = 4;  // the arms and the upper body

// The paf type bit of a fire hit: its template is the entry's SFXTemplate_Fire (HitEntry::sfxTemplateFire)
constexpr u32 kFireHitType = 0x200;

// The generator's value to a fraction: 1 / 131071, the constant of RandomTable::kScaleBits
// (MsvcRuntime.h) as the blood code multiplies by it
constexpr f32 kRandomFraction = 7.629453e-06f;

// The DLL's float constants of the wound's size draws, (0.2 - 0.1) and (0.25 - 0.15) times the fraction
// above, as the DLL's compiler folded them (0x354CCD33 and 0x354CCD32)
constexpr f32 kHeadWoundSizeRange = std::bit_cast<f32>(0x354CCD33u);  // the head and the forearms
constexpr f32 kLegWoundSizeRange = std::bit_cast<f32>(0x354CCD32u);  // the legs

// The wound's roll: a draw over a whole turn (2 pi times the fraction) minus a half turn
constexpr f32 kWoundRollRange = 4.793727e-05f;
constexpr f32 kHalfTurn = 3.1415927f;

// A random rotation of the hit effect's up vector: a whole turn (0x40C90FDB)
constexpr f32 kFullTurn = 6.2831855f;

// A template's reference loaded (+8 > 0, +4 its object): [I] its key resolves to the kit's model
bool loaded(u32 key) { return key != 0 && g_ai_EngineInterface->objectGet(key) != nullptr; }

// The generator's next value as a float
f32 lcg() { return f32(i32(g_zd_Random.step())); }

// A placement matrix from the three rows of a frame (the rotation) and a position: the matrix the blood
// effects are spawned with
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

// The splash and the puddle's rays: the splash's reach behind the hit, the share of the way it tilts toward
// up, and the puddle's reach below the body and the lift of its effect off the floor
constexpr f32 kSplashRayReach = 5.0f;
constexpr f32 kSplashTilt = 0.25f;
constexpr f32 kPuddleRayReach = 0.5f;
constexpr f32 kPuddleLift = 0.01f;
}  // namespace

void CharacterVFX::hitEffect(Gear::Vec3 pos, Gear::Vec3 dir, f32 damage, u32 type, i32 weaponType, i32 level, u32 bone,
                             bool armour) {
    // 0x10267A00
#pragma clang fp contract(off)
    // Ours (co-op, docs/after-finishing/coop.md 12.23): the host names it to the guests, which show it on their copy of the zombie
    CoopLink::goreSend(*puppet_, CoopLink::GoreKind::HitEffect, pos, dir, damage, type, weaponType, level, bone,
                       armour);
    (void)damage;  // (the hole's, 0x10267F70)
    if (decaying_ || !enabled_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const HitEntry& entry : m_Hit_SFXTemplates) {
        if (entry.weapon != weaponType) continue;  // (no break: the bat's two entries both play)
        u32 effectTemplate = entry.sfxTemplate;
        if ((type & kFireHitType) && loaded(entry.sfxTemplateFire)) effectTemplate = entry.sfxTemplateFire;
        if (armour && loaded(entry.sfxTemplateArmored)) effectTemplate = entry.sfxTemplateArmored;
        if (loaded(effectTemplate)) {
            Gear::Vec3 up{0, 0, 1};  // DAT_1035C0E8
            if (entry.randomRotate) {
                const f32 angle = ai.MTH_FloatRand(0.0f, kFullTurn);
                up = rotateCW(up, angle, dir);  // 0x103016D0 -> 0x10301500
            }

            Gear::Vec3 rows[3];
            frameZY(dir, up, rows);  // 0x102FF9F0: Z the direction, Y up
            const Gear::Mat4 frame = placed(rows, pos);
            hitFx_.push_back(puppet_->effectSpawn(effectTemplate, 0, &frame, true));  // +0x2A0
        }

        // The hole's size, one draw for every entry
        const f32 holeSize = lcg() * ((entry.holeSizeMax - entry.holeSizeMin) * kRandomFraction) + entry.holeSizeMin;

        // 0x10267F70: queued for MATANIM_AddHole (empty on PC, gore.md 7.3) only with m_bCanGetHoles
        if (0.0f < holeSize && m_bCanGetHoles) hook("hole 0x10267F70");
    }

    // The wound on the hit bone: its region and size (0x10116070 for the spine)
    const i32 channel = level == kHeavyHitLevel ? kBloodHeavyChannel : kBloodLightChannel;
    i32 region;
    f32 woundSize;

    if (bone == kHead) {
        region = kHeadRegion;
        woundSize = lcg() * kHeadWoundSizeRange + 0.1f;
    } else if (bone == kSpine) {
        region = kUpperBodyRegion;
        woundSize = lcg() * (0.3f - 0.2f) * kRandomFraction + 0.2f;
    } else if (bone == kLeftForeArm || bone == kRightForeArm) {
        region = kUpperBodyRegion;
        woundSize = lcg() * kHeadWoundSizeRange + 0.1f;
    } else if (bone == kLeftLeg || bone == kRightLeg) {
        region = kLowerBodyRegion;
        woundSize = lcg() * kLegWoundSizeRange + 0.15f;
    } else {
        return;
    }

    if (!(0.0f < woundSize)) return;
    MDF* skeleton = ai.OBJ_MDFGet(puppet_->object, kSkeleton, 0);
    Gear::Vec3 bonePos;
    ai.SKL_GlobalTranslationGet(skeleton, i64(u64(bone)), &bonePos);
    const i64 rank = ai.SKL_RankByChannelGet(skeleton, i64(u64(bone)));

    // The descriptor (0x1011F710): the texture drawn after the roll
    TextureProjectorDesc projector;
    projector.width = projector.height = woundSize * 0.4f;
    projector.roll = lcg() * kWoundRollRange - kHalfTurn;
    projector.farPlane = 1.0f;
    projector.nearPlane = -1.0f;
    projector.origin = bonePos;
    projector.direction = dir;
    const i32 textureCount = i32(m_ProjectedTexture.size());
    const i32 pick = i32(g_zd_Random.step()) % (textureCount < 0 ? -textureCount : textureCount);
    projector.texture = m_ProjectedTexture[size_t(pick)];

    // 0x10271400(region, channel, desc, rank, 1): the Shape_Manager's projection on the material
    // channel's entries of the region (0x10279FF0: MATANIM_AddProjDesc, gore.md 7.2)
    const i32 entries = puppet_->channelProjectionAdd(region, channel, &projector, i32(rank), true);
    GoreEvent event;
    event.kind = GoreEvent::kWound;
    event.owner = puppet_->object;
    event.bone = bone;
    event.position = bonePos;
    event.axisZ = dir;
    event.size = projector.width;
    event.roll = projector.roll;
    event.templateKey = projector.texture;
    event.channel = channel;
    event.region = region;
    event.rank = i32(rank);
    event.count = entries;
    goreLogAdd(event);
}

void CharacterVFX::splash(Gear::Vec3 pos, Gear::Vec3 dir, bool tilted) {
    // 0x102657C0
#pragma clang fp contract(off)
    // Ours (co-op, docs/after-finishing/coop.md 12.23): the host names it to the guests, which show it on their copy of the zombie
    CoopLink::goreSend(*puppet_, CoopLink::GoreKind::Splash, pos, dir, 0, 0, 0, 0, 0, tilted);
    if (!loaded(m_BloodSplash_SFXTemplate) || decaying_ || !enabled_) return;
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = phys.rayNew();  // vt+0xBC
    Gear::Vec3 behind{-dir.x, -dir.y, -dir.z};

    if (tilted) behind = vecSlerp(behind, {0, 0, 1}, kSplashTilt, true);  // 0x103006B0 toward DAT_1035C0E8
    const Gear::Vec3 delta{behind.x * -kSplashRayReach, behind.y * -kSplashRayReach, behind.z * -kSplashRayReach};
    ray->set(&pos, &delta);
    params->ignoreObject(puppet_->object);
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);
        Gear::Vec3 rows[3];
        frameZY(behind, {0, 1, 0}, rows);  // 0x102FF9F0 with DAT_1035C0DC
        const Gear::Mat4 frame = placed(rows, hit->position);
        splashFx_.push_back(puppet_->effectSpawn(m_BloodSplash_SFXTemplate, 0, &frame, true));  // +0x2B0
    }

    // (0x1003C1F0: the query's objects released)
    if (result) phys.resultRelease(result);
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
    const Gear::Vec3 delta{up.x * -kPuddleRayReach, up.y * -kPuddleRayReach, up.z * -kPuddleRayReach};
    ray->set(&pos, &delta);
    params->ignoreObject(puppet_->object);  // +0x1A4's object

    // 0x1003CAA0(1, 0): both committed, one hit in world 0, the queries run
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);  // 0x1003CB20(0)
        Gear::Vec3 rows[3];

        // 0x102FF9F0: Z the hit's normal (+0x28), Y the puppet's object's sight (its vt+0x2C,
        // 0x710970)
        frameZY(hit->normal, puppet_->object->sightGet(), rows);
        const Gear::Mat4 frame = placed(rows, {hit->position.x, hit->position.y, hit->position.z + kPuddleLift});
        puddleFx_ = puppet_->effectSpawn(m_BloodPuddle_SFXTemplate, 0, &frame, false);  // 0x102728D0(+0xE8, 0, m, 0)
    }

    // 0x1003C1F0: the query's objects released
    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
}

}  // namespace Rabbids
