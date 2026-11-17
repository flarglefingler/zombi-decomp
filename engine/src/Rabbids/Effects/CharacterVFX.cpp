#include "Rabbids/Effects/CharacterVFX.h"

#include <cmath>

#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"

// CharacterVFX (source): the body of rabbids::CharacterVFX (0x1026BB30), a character's effects. It holds the reading
// of the reflected fields, the rain's and the water curtains' particle copies, the blood mouth, the cut bones'
// shrinking, the stuck crossbow projectiles and the clear that ends every effect, and the tools' gore event log
// (goreLogAdd, goreLogTake). The hits, the cut limbs and the head's stages are in CharacterVfxHits.cpp, the zombie
// types' looks in CharacterVfxSpecials.cpp.
// Was: character_vfx.cpp, gore_log.cpp.
// Specified by docs/gameplay/gore.md and docs/gameplay/zombie_types.md; the [I]s are in docs/deviations.md T47, the
// original's defects in docs/known-bugs.md #52 and #53.

namespace Rabbids {

namespace {
// The puppet's object's modifier types (OBJ_MDFGet): its visuals, its skeleton, its table of links
constexpr i64 kVisual = 3;
constexpr i64 kSkeleton = 6;
constexpr i64 kTable = 7;

// The bones the effects are put on (hashes of the skeleton's bone names)
constexpr u32 kHead = 0x07C159A2;
constexpr u32 kNeckBone = 0x8023796Du;

// The shoulders the rain's and the curtains' copies are linked to. The first-made copy (0xF60647E5) has its link offset
// turned by pi about X, so it is the mirrored shoulder. [I] Right and Left: by HumanPuppetFPS's name for 0x2D4660A8
// (kLeftShoulder)
constexpr u32 kRightShoulderBone = 0xF60647E5u;
constexpr u32 kLeftShoulderBone = 0x2D4660A8u;

// The bones of the stuck projectile's two weight groups (0x1026946F, 0x10269533); the legs' hashes are the class's
// (CharacterVFX.h)
constexpr u32 kLeftForeArmBone = 0x89B93A80u;
constexpr u32 kRightForeArmBone = 0x7257A1AAu;
constexpr u32 kLeftUpLegBone = 0x176183F0u;
constexpr u32 kRightUpLegBone = 0x757F1291u;
constexpr u32 kLeftArmBone = 0xEB830ADAu;
constexpr u32 kRightArmBone = 0x6BB3F727u;

// The material regions and channels the puppet's effects switch (Puppet::channelSet, 0x102742D0)
constexpr u32 kAllRegions = 0x7F;          // every region of a visual
constexpr u32 kSuperZombieRegions = 0x30;  // the regions of the super zombie's look (0x1026AA30)
constexpr i32 kSuperZombieChannel = 0x3D;  // the super zombie's material channel
constexpr i32 kPutrefactionChannelA = 0xC;  // 0x10269930: the putrefaction's channels (0xC, 0xD, 0xB)
constexpr i32 kPutrefactionChannelB = 0xD;
constexpr i32 kPutrefactionChannelC = 0xB;
constexpr i32 kRainChannelLight = 1;  // rainSet: the emitters with ID 1 follow channel 1 and the others channel 2
constexpr i32 kRainChannelHeavy = 2;  // (rainFxPhase)

// The particle modifier of an effect object (0x102689B0): its type, and the parameters of it and of its sub-effects
constexpr i64 kParticleMdf = 10;
constexpr i64 kParticleSubFxCount = 0x32;  // MDF_Geti: the number of sub-effects
constexpr i64 kParticleSubFx = 0x33;       // MDF_Geti: a sub-effect's handle
constexpr i64 kSubFxEmitterId = 0x3F;      // PAR_SubFX_Geti: the emitter ID (1 is the light rain's)
constexpr i64 kSubFxEmitting = 0x3A;       // PAR_SubFX_Seti: emitting (Abi/AiFunctionTable.h)

// The rain's exposure check (0x1026AF90): every (random + 1) * 0.4 seconds the puppet is projected onto navmesh
// layer 5; it counts as exposed when its horizontal distance to the projection, squared, is under 0.05
constexpr f32 kRainCheckPeriodScale = 0.4f;
constexpr u8 kRainProjectionLayer = 5;
constexpr f32 kRainExposureDistanceSquared = 0.05f;

// How far a cut limb's stuck projectile is pulled along the bone's local X axis (0x102696BF)
constexpr f32 kCutProjectileDisplacement = 0.23f;

// The scale of a cut bone's local rotation rows, every frame (the matrix 0x103004A0 with (0.01, 0.01, 0.01),
// 0x10266F00)
constexpr f32 kCutBoneScale = 0.01f;

// The tools' gore log keeps this many events until they are taken
constexpr size_t kGoreEventLimit = 4096;
}  // namespace

CharacterVFX::CharacterVFX(const reflx::View& values) {
    // 0x10264C00: the fields' defaults (the ids −1, the bones 0, m_bCanGetDismembered 1, ...), then
    // one value of the table: the rain's check's first period (0x1026AF90)
    specialTimer_ = (g_zd_RandomTable.next() + 1.0f) * kRainCheckPeriodScale;  // +0x33C

    // The registration's fields (0x1026BB30) over the defaults
    m_VisualId_Normal = values.i32Field("m_VisualId_Normal").value_or(-1);
    normalDecay_ = values.keyField("m_Normal_Decay_SFXTemplate").value_or(0);
    ashesDecay_ = values.keyField("m_Burning_Decay_SFXTemplate").value_or(0);
    burnBody_ = values.keyField("m_Burning_SFXTemplate").value_or(0);
    burnLight_ = values.keyField("m_Burning_LightTemplate").value_or(0);
    burnArm_ = values.keyField("m_BurningArm_SFXTemplate").value_or(0);
    m_BoneId_Default = values.u32Field("m_BoneId_Default").value_or(0);
    m_BoneId_Head = values.u32Field("m_BoneId_Head").value_or(0);
    m_JammerExplodingDeath_SFXTemplate = values.keyField("m_JammerExplodingDeath_SFXTemplate").value_or(0);
    m_JammerMagnetic_SFXTemplate = values.keyField("m_JammerMagnetic_SFXTemplate").value_or(0);
    m_TimeJamDeathShader = values.f32Field("m_TimeJamDeathShader").value_or(0.0f);
    m_JammerTeleport_PuppetTemplate = values.keyField("m_JammerTeleport_PuppetTemplate").value_or(0);
    m_JammerTeleport_PuppetSFXTemplate = values.keyField("m_JammerTeleport_PuppetSFXTemplate").value_or(0);
    m_JammerTeleport_SFXTemplate = values.keyField("m_JammerTeleport_SFXTemplate").value_or(0);
    m_Screamer_SFXTemplate = values.keyField("m_Screamer_SFXTemplate").value_or(0);
    m_Screamer_ScreamSFXTemplate = values.keyField("m_Screamer_ScreamSFXTemplate").value_or(0);
    m_SuperZombie_SFXTemplate_Body = values.keyField("m_SuperZombie_SFXTemplate_Body").value_or(0);
    m_SuperZombie_SFXTemplate_Arm = values.keyField("m_SuperZombie_SFXTemplate_Arm").value_or(0);
    m_Spitter_SFXTemplate_Body = values.keyField("m_Spitter_SFXTemplate_Body").value_or(0);
    m_Spitter_SFXTemplate_Arm = values.keyField("m_Spitter_SFXTemplate_Arm").value_or(0);
    m_ShoulderRain_SFXTemplate = values.keyField("m_ShoulderRain_SFXTemplate").value_or(0);
    m_HeadRain_SFXTemplate = values.keyField("m_HeadRain_SFXTemplate").value_or(0);

    m_HeadUnderWaterCurtain_SFXTemplate = values.keyField("m_HeadUnderWaterCurtain_SFXTemplate").value_or(0);
    m_ShoulderUnderWaterCurtain_SFXTemplate = values.keyField("m_ShoulderUnderWaterCurtain_SFXTemplate").value_or(0);
    m_bCanGetHoles = values.boolField("m_bCanGetHoles").value_or(false);
    m_bCanGetDismembered = values.boolField("m_bCanGetDismembered").value_or(true);

    for (size_t i = 0; i < values.arraySize("m_Hit_SFXTemplates"); i++)
        m_Hit_SFXTemplates.push_back(HitEntry::read(values.element("m_Hit_SFXTemplates", i)));

    m_Headshot_SFXTemplate = values.keyField("m_Headshot_SFXTemplate").value_or(0);
    headshotJapan_ = values.keyField("m_Headshot_SFXTemplate_JAPAN").value_or(0);
    m_HalfHeadshot_SFXTemplate = values.keyField("m_HalfHeadshot_SFXTemplate").value_or(0);
    halfHeadshotJapan_ = values.keyField("m_HalfHeadshot_SFXTemplate_JAPAN").value_or(0);
    m_Headshot_Bloodspurt_SFXTemplate = values.keyField("m_Headshot_Bloodspurt_SFXTemplate").value_or(0);
    m_Exploded_SFXTemplate = values.keyField("m_Exploded_SFXTemplate").value_or(0);
    m_BloodSplash_SFXTemplate = values.keyField("m_BloodSplash_SFXTemplate").value_or(0);
    m_BloodPuddle_SFXTemplate = values.keyField("m_BloodPuddle_SFXTemplate").value_or(0);
    m_BloodMouth_SFXTemplate = values.keyField("m_BloodMouth_SFXTemplate").value_or(0);
    m_BloodMouth_BoneId = values.u32Field("m_BloodMouth_BoneId").value_or(0);
    m_BloodMouthSpread_TimerMin = values.f32Field("m_BloodMouthSpread_TimerMin").value_or(0.0f);
    spreadTimerMax_ = values.f32Field("m_BloodMouthSpread_TimerMax").value_or(0.0f);

    for (size_t i = 0; i < values.arraySize("m_Dismemberment_Templates"); i++)
        m_Dismemberment_Templates.push_back(Dismemberment::read(values.element("m_Dismemberment_Templates", i)));

    m_Pendulum_Probability = values.f32Field("m_Pendulum_Probability").value_or(0.0f);
    m_FinishHim_SFXTemplate = values.keyField("m_FinishHim_SFXTemplate").value_or(0);
    finishHimJapan_ = values.keyField("m_FinishHim_SFXTemplate_JAPAN").value_or(0);

    // (each element an ai::TextureRef: its m_key, the .tex)
    for (size_t i = 0; i < values.arraySize("m_ProjectedTexture"); i++)
        m_ProjectedTexture.push_back(values.element("m_ProjectedTexture", i).keyField("m_key").value_or(0));
}

void CharacterVFX::init(Puppet* puppet) {
    // 0x1026B410
    burnFadeClock_ = 0;
    burnFade_ = false;
    specialTimer_ = 0;  // +0x33C; the burn fade's +0x34C / +0x356 reset above.
    puppet_ = puppet;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(puppet->object, kSkeleton, 0);
    table_ = ai.OBJ_MDFGet(puppet->object, kTable, 0);
}

OBJRef* CharacterVFX::rainFxSpawn(u32 key, u32 bone, i32& link, bool reverse) {
    // 0x10269EA0: copy the reflected particle template and link it to the
    // shoulder or head bone. The first-made shoulder's (0xF60647E5) link offset is the identity
    // (0x1000C8C0 of DAT_1035C090) with its Y and Z rows turned by pi about X: diag(1, -1, -1).
    if (!key || !table_) return nullptr;

    const auto& ai = *g_AIFunctionTable;
    OBJ* model = g_ai_EngineInterface->objectGet(key);
    OBJ* fx = model ? ai.OBJ_Duplicate(model) : nullptr;

    if (!fx) return nullptr;

    ai.OBJ_ControlApplySet(fx, 1);
    ai.OBJ_ControlRenderSet(fx, 1);
    OBJRef* ref = ai.OBJ_ObjRefGet(fx);
    link = i32(ai.TBL_LinkCreate(table_, i64(u64(bone)), fx));

    if (reverse && link != -1) {
        Gear::Mat4 offset = Gear::Mat4::identity();
        offset.m[5] = -1.0f;
        offset.m[10] = -1.0f;
        ai.TBL_LinkOffsetSet(table_, link, &offset);
    }

    return ref;
}

OBJRef* CharacterVFX::curtainFxSpawn(u32 key, u32 bone, i32& link, bool reverse) {
    // 0x1026A360's part for one copy: the template copied (OBJ_Duplicate) and kept (0x1000B810),
    // applied and rendered, an SFX_ParticuleAutoDestroy's not to be destroyed (0x1003E560 ->
    // 0x1011FDF0(0, 0)), linked to the bone on the puppet's table (+0x1AC), the first shoulder's
    // with the identity (0x1000C8C0 of DAT_1035C090) turned by pi about X
    const auto& ai = *g_AIFunctionTable;
    OBJ* model = key && table_ ? g_ai_EngineInterface->objectGet(key) : nullptr;
    OBJ* fx = model ? ai.OBJ_Duplicate(model) : nullptr;

    if (!fx) return nullptr;

    OBJRef* ref = ai.OBJ_ObjRefGet(fx);
    ai.OBJ_ControlApplySet(fx, 1);
    ai.OBJ_ControlRenderSet(fx, 1);

    if (SFX_ParticuleAutoDestroy* particle = instanceOf<SFX_ParticuleAutoDestroy>(fx))
        particle->canBeDestroyedSet(false, false);

    link = i32(ai.TBL_LinkCreate(table_, i64(u64(bone)), fx));

    if (reverse) {
        Gear::Mat4 offset = Gear::Mat4::identity();
        offset.m[5] = -1.0f;
        offset.m[10] = -1.0f;
        ai.TBL_LinkOffsetSet(table_, link, &offset);
    }

    return ref;
}

void CharacterVFX::curtainSpawn() {
    // 0x1026A360
    if (m_ShoulderUnderWaterCurtain_SFXTemplate &&
        g_ai_EngineInterface->objectGet(m_ShoulderUnderWaterCurtain_SFXTemplate)) {
        if (curtainLinks_[0] == -1)
            curtainFx_[0] =
                curtainFxSpawn(m_ShoulderUnderWaterCurtain_SFXTemplate, kRightShoulderBone, curtainLinks_[0], true);

        if (curtainLinks_[1] == -1)
            curtainFx_[1] =
                curtainFxSpawn(m_ShoulderUnderWaterCurtain_SFXTemplate, kLeftShoulderBone, curtainLinks_[1], false);
    }

    if (m_HeadUnderWaterCurtain_SFXTemplate && g_ai_EngineInterface->objectGet(m_HeadUnderWaterCurtain_SFXTemplate) &&
        curtainLinks_[2] == -1)
        curtainFx_[2] = curtainFxSpawn(m_HeadUnderWaterCurtain_SFXTemplate, kHead, curtainLinks_[2], false);

    curtainOn_ = true;
}

void CharacterVFX::curtainClear() {
    // 0x1026A790, in the copies' order
    const auto& ai = *g_AIFunctionTable;
    for (int i = 0; i < 3; ++i) {
        if (curtainLinks_[i] == -1) continue;

        if (table_ && ai.TBL_LinkExists(table_, curtainLinks_[i])) ai.TBL_LinkDestroy(table_, curtainLinks_[i]);
        curtainLinks_[i] = -1;
        Puppet::effectDestroy(curtainFx_[i]);  // 0x1003E560 -> 0x1011FDF0(1, 1), else OBJ_DestroyRequest
    }

    curtainOn_ = false;
}

void CharacterVFX::rainFxPhase(OBJRef* ref, bool light, bool heavy) {
    // 0x102689B0: emitter ID 1 uses the light bit; every other ID uses heavy.
    const auto& ai = *g_AIFunctionTable;
    OBJ* object = ref ? ai.SCR_ObjRefResolve(ref) : nullptr;
    MDF* particle = object ? ai.OBJ_MDFGet(object, kParticleMdf, 0) : nullptr;

    if (!particle) return;

    const i64 subFxCount = ai.MDF_Geti(particle, kParticleSubFxCount, 0);
    for (i64 i = 0; i < subFxCount; ++i) {
        const i64 subFx = ai.MDF_Geti(particle, kParticleSubFx, i);
        const i64 emitterId = ai.PAR_SubFX_Geti(subFx, kSubFxEmitterId, 0);
        ai.PAR_SubFX_Seti(subFx, kSubFxEmitting, 0, (emitterId == 1 ? light : heavy) ? 1 : 0);
    }
}

void CharacterVFX::rainFxClear() {
    // 0x10266250: unlink each live bone attachment, then destroy the copy.
    const auto& ai = *g_AIFunctionTable;
    OBJRef** refs[] = {&rainShoulder_[1], &rainShoulder_[0], &rainHead_};
    const int linkSlots[] = {1, 0, 2};

    for (int i = 0; i < 3; ++i) {
        const int slot = linkSlots[i];
        if (table_ && rainLinks_[slot] != -1 && ai.TBL_LinkExists(table_, rainLinks_[slot]))
            ai.TBL_LinkDestroy(table_, rainLinks_[slot]);

        rainLinks_[slot] = -1;

        if (OBJ* fx = *refs[i] ? ai.SCR_ObjRefResolve(*refs[i]) : nullptr) ai.OBJ_DestroyRequest(fx);
        *refs[i] = nullptr;
    }
}

void CharacterVFX::rainSet(bool on, i32 channel) {
    // 0x10269EA0: the enemy manager's weather channel reaches the puppet's
    // material regions and these three particle copies.
    if (!puppet_) return;

    puppet_->channelSet(channel, on, kAllRegions);
    rainOn_ = on;
    rainVisible_ = on;
    rainChannel_ = channel;

    if (!on) {
        rainFxClear();
        return;
    }

    if (m_ShoulderRain_SFXTemplate) {
        if (rainLinks_[1] == -1)
            rainShoulder_[1] = rainFxSpawn(m_ShoulderRain_SFXTemplate, kRightShoulderBone, rainLinks_[1], true);

        if (rainLinks_[0] == -1)
            rainShoulder_[0] = rainFxSpawn(m_ShoulderRain_SFXTemplate, kLeftShoulderBone, rainLinks_[0], false);

        rainFxPhase(rainShoulder_[1], channel == kRainChannelLight, channel == kRainChannelHeavy);
        rainFxPhase(rainShoulder_[0], channel == kRainChannelLight, channel == kRainChannelHeavy);
    }

    if (m_HeadRain_SFXTemplate) {
        if (rainLinks_[2] == -1) rainHead_ = rainFxSpawn(m_HeadRain_SFXTemplate, kHead, rainLinks_[2], false);

        rainFxPhase(rainHead_, channel == kRainChannelLight, channel == kRainChannelHeavy);
    }
}

void CharacterVFX::rainUpdate(f32 dt) {
    // 0x1026AF90: check each (random+1)*0.4 seconds, project onto layer 5,
    // and allow wet material/particles only when horizontal distance² < 0.05.
    if (!rainOn_ || !puppet_) return;

    specialTimer_ -= dt;
    if (specialTimer_ > 0.0f) return;

    specialTimer_ = (g_zd_RandomTable.next() + 1.0f) * kRainCheckPeriodScale;

    bool exposed = false;
    if (navigation::Path* path = g_navigation_Interface ? g_navigation_Interface->pathNew() : nullptr) {
        navigation::ProjectionRequest request;
        request.pos = puppet_->object->posGet();
        request.surface = -1;
        request.layer = kRainProjectionLayer;

        Gear::Vec3 projected;
        if (path->project(&request, &projected)) {
            const f32 x = projected.x - request.pos.x;
            const f32 y = projected.y - request.pos.y;
            exposed = x * x + y * y < kRainExposureDistanceSquared;
        }

        path->release();
    }

    if (exposed == rainVisible_) return;

    rainVisible_ = exposed;
    const auto& ai = *g_AIFunctionTable;
    for (OBJRef* ref : {rainShoulder_[0], rainShoulder_[1], rainHead_}) {
        if (OBJ* fx = ref ? ai.SCR_ObjRefResolve(ref) : nullptr) {
            ai.OBJ_ControlRenderSet(fx, exposed ? 1 : 0);
            ai.OBJ_ControlApplySet(fx, exposed ? 1 : 0);
        }
    }

    puppet_->channelSet(rainChannel_, exposed, kAllRegions);
}

void CharacterVFX::hook(const char* what) {
    if (auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(puppet_)) enemyPuppet->effectHook(what);
}

void CharacterVFX::clear(bool start) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // 0x10269930: burn stop precedes the other effect cleanup.
    burnStop();

    // [I] Electrified cleanup remains unmirrored (T65).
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

    // 0x10267F10, 0x10265A00: the hits' and the splashes' effects
    for (OBJRef*& effect : hitFx_) Puppet::effectDestroy(effect);
    hitFx_.clear();

    for (OBJRef*& effect : splashFx_) Puppet::effectDestroy(effect);
    splashFx_.clear();

    if (mouthOn_) {
        Puppet::effectDestroy(mouthFx_);
        Puppet::effectDestroy(mouthSpreadFx_);
        mouthOn_ = false;
    }

    // The puddle's effect destroyed and its trigger cleared (0x10269A70): never made, as nothing
    // arms it (known-bugs.md #52). The decay start does the same, 0x10265E56..0x10265E73.
    if (puddleFx_) Puppet::effectDestroy(puddleFx_);
    puddleArmed_ = false;
    decayStop();  // 0x10266160, including retained projectiles (0x102697F0)

    // 0x10266DF0: the cut and stuck sets emptied, the cut limbs' effects destroyed
    cut_.clear();
    stuck_.clear();
    for (OBJRef*& effect : cutFx_) Puppet::effectDestroy(effect);
    cutFx_.clear();

    // The jammer's ghost ended (0x10268930). Channel 0x3D off for regions 0x30 (0x102742D0); the
    // super zombie's and the spitter's body smoke let go, their flags off (+0x1B5, +0x1B4; their
    // arms' smoke goes at the next update), the screamer's aura (+0x1F8) and burst (+0x1F4)
    ghostDestroy();
    puppet_->channelSet(kSuperZombieChannel, false, kSuperZombieRegions);

    if (superBodyFx_) Puppet::effectDestroy(superBodyFx_);
    super_ = false;

    if (spitterBodyFx_) Puppet::effectDestroy(spitterBodyFx_);
    spitter_ = false;

    if (screamerAuraFx_) Puppet::effectDestroy(screamerAuraFx_);
    if (screamBurstFx_) Puppet::effectDestroy(screamBurstFx_);

    // Every visual of the object hidden by its id (0x102753E0), and for each the channels 0xC, 0xD,
    // 0xB (the putrefaction), 2 and 1 (the rain) off for regions 0x7F; the wounds' 0xE and 0xF stay
    OBJ* object = puppet_->object;
    const i64 visualCount = ai.OBJ_MdfCountGetByType(object, kVisual);
    for (i64 i = 0; i < visualCount; i++) {
        MDF* visual = ai.OBJ_MDFGet(object, kVisual, i);
        if (MDF* byId = ai.OBJ_MDFGetByID(object, kVisual, ai.MDF_IDGet(visual))) ai.MDF_ControlRenderSet(byId, 0);

        for (i32 channel : {kPutrefactionChannelA, kPutrefactionChannelB, kPutrefactionChannelC, kRainChannelHeavy,
                            kRainChannelLight})
            puppet_->channelSet(channel, false, kAllRegions);
    }

    if (start) {
        if (MDF* normalVisual = ai.OBJ_MDFGetByID(object, kVisual, m_VisualId_Normal))
            ai.MDF_ControlRenderSet(normalVisual, 1);

        enabled_ = true;
        mouthStart();
    }
}

bool CharacterVFX::projectileStick(OBJRef* projectile, u32 bone, Gear::Vec3 hit, bool cut) {
    // 0x10269250. The arrow is pushed into the surface and placed between the bone's horizon
    // projection and the hit; the factors differ for limbs, torso and head. Its world transform
    // is then made relative to that bone so the table link follows animation and ragdoll motion.
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!puppet_ || !skeleton_ || !table_ || !bone || !ai.SKL_BoneExists(skeleton_, i64(u64(bone)))) return false;

    OBJ* bolt = ai.SCR_ObjRefResolve(projectile);
    if (!bolt) return false;

    Gear::Mat4 boneMatrix;
    ai.SKL_GlobalGet(skeleton_, i64(u64(bone)), &boneMatrix);
    const Gear::Vec3 origin{boneMatrix.m[12], boneMatrix.m[13], boneMatrix.m[14]};
    Gear::Vec3 pos = origin;

    // 0x10269250: Neck uses the bone origin directly; the other bones project the hit.
    if (bone != kNeckBone) {
        Gear::Vec3 horizon;
        ai.SKL_GlobalHorizonGet(skeleton_, i64(u64(bone)), &horizon);
        const Gear::Vec3 delta{hit.x - origin.x, hit.y - origin.y, hit.z - origin.z};
        const f32 along = horizon.x * delta.x + horizon.y * delta.y + horizon.z * delta.z;
        const Gear::Vec3 projected{origin.x + horizon.x * along, origin.y + horizon.y * along,
                                   origin.z + horizon.z * along};
        const Gear::Vec3 sight = bolt->sightGet();
        const f32 back = -(delta.x * sight.x + delta.y * sight.y + delta.z * sight.z);
        const Gear::Vec3 plane{hit.x + sight.x * back, hit.y + sight.y * back, hit.z + sight.z * back};

        // The torso's weights: the projection of the bone's horizon, the hit's plane, the tip along the sight
        f32 projectedWeight = 0.55f, hitWeight = 0.45f, tip = 0.1f;

        // 0x1026946F / 0x10269533 / 0x102694D6: limb, shoulder and torso groups.
        switch (bone) {
            case kLeftLegBone:
            case kRightLegBone:
            case kLeftForeArmBone:
            case kRightForeArmBone:
                projectedWeight = 0.85f;
                hitWeight = 0.15f;
                tip = 0.2f;
                break;
            case kRightUpLegBone:
            case kRightArmBone:
            case kLeftUpLegBone:
            case kLeftArmBone:
                projectedWeight = 0.7f;
                hitWeight = 0.3f;
                tip = 0.15f;
                break;
            default:
                break;
        }

        pos = {tip * sight.x + projectedWeight * projected.x + hitWeight * plane.x,
               tip * sight.y + projectedWeight * projected.y + hitWeight * plane.y,
               tip * sight.z + projectedWeight * projected.z + hitWeight * plane.z};
    }

    ai.OBJ_PosSetCut(bolt, &pos);
    const i64 link = ai.TBL_LinkCreate(table_, i64(u64(bone)), bolt);
    if (link == -1) return false;

    Gear::Mat4 world;
    bolt->matrixGetM44(&world);
    if (cut) {
        // 0x102696BF–0x10269771: the first three floats of SKL_LocalGet are the local X axis,
        // transformed by the global bone rotation for the extra 0.23 m displacement.
        Gear::Mat4 local;
        ai.SKL_LocalGet(skeleton_, i64(u64(bone)), &local);
        for (int row = 0; row < 3; ++row)
            world.m[12 + row] -=
                kCutProjectileDisplacement * (local.m[1] * boneMatrix.m[4 + row] + local.m[0] * boneMatrix.m[row] +
                                              local.m[2] * boneMatrix.m[8 + row]);
    }

    const Gear::Mat4 offset = mulRows(world, inverseRows(boneMatrix));
    ai.TBL_LinkOffsetSet(table_, link, &offset);
    stuckProjectiles_.push_back({projectile, link, bone});
    return true;
}

OBJ* CharacterVFX::stuckProjectileObject(size_t i) const {
    return i < stuckProjectiles_.size() ? g_AIFunctionTable->SCR_ObjRefResolve(stuckProjectiles_[i].object) : nullptr;
}

void CharacterVFX::projectileRemove() {
    // 0x10268A90: expired references stay in the list; select the first live one.
    for (const StuckProjectile& projectile : stuckProjectiles_) {
        if (OBJ* bolt = g_AIFunctionTable->SCR_ObjRefResolve(projectile.object)) {
            g_AIFunctionTable->OBJ_DestroyRequest(bolt);
            return;
        }
    }
}

void CharacterVFX::update(f32 dt) {
    // 0x1026AC20 (see the header for what isn't mirrored)
    decayUpdate();  // 0x102661A0
    shrink();  // 0x10266F00
    burnArms();  // 0x10265C10
    mouthUpdate(dt);  // 0x10265540

    // (0x10269DF0 on +0x318's object: [I] not mirrored, as the header says)
    puddle();  // 0x10265610: unreachable, nothing arms its trigger (known-bugs.md #52)
    deathShaderUpdate(dt);  // (the jammer's Death channel, CharacterVfxSpecials.cpp)

    // (+0x31C's channel 0x17: [I] not mirrored, as the header says)
    rainUpdate(dt);  // 0x1026AF90
    superArms();  // 0x1026AAC0

    // The water curtains: the puppet's actor (+0x358's +0xBC) under one (+0x310) or not
    const auto* actor = puppet_ ? dynamic_cast<const Actor*>(puppet_->entity()) : nullptr;
    const bool under = actor && actor->underWaterCurtain();
    if (!curtainOn_) {
        if (under) curtainSpawn();  // 0x1026A360
    } else if (!under) {
        curtainClear();  // 0x1026A790
    }

    spitterArms();  // 0x1026A280
    burnFadeUpdate(dt);  // 0x1026AC20
}

void CharacterVFX::shrink() {
    // 0x10266F00: the scale matrix (0x103004A0 with (0.01, 0.01, 0.01)) times each cut bone's local
    // matrix: its rotation rows scaled, its translation kept
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (u32 bone : cut_) {
        Gear::Mat4 local;
        ai.SKL_LocalGet(skeleton_, i64(u64(bone)), &local);

        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) local.m[4 * r + c] = kCutBoneScale * local.m[4 * r + c];

        local.m[3] = local.m[7] = local.m[11] = 0;
        local.m[15] = 1;
        ai.SKL_LocalSet(skeleton_, i64(u64(bone)), &local);
    }
}

void CharacterVFX::mouthStart() {
    // 0x10265430
    if (mouthOn_ || decaying_ || !enabled_ || boneCut(kHead)) return;

    mouthOn_ = true;
    mouthFx_ = puppet_->effectSpawn(m_BloodMouth_SFXTemplate, m_BloodMouth_BoneId, nullptr, false);
    Puppet::effectActiveSet(mouthSpreadFx_, false);  // 0x10272890(+0x268, 0)
    spreadTimer_ = 0;
    mouthTimer_ =
        (spreadTimerMax_ - m_BloodMouthSpread_TimerMin) * g_zd_RandomTable.next() + m_BloodMouthSpread_TimerMin;
}

void CharacterVFX::mouthUpdate(f32 dt) {
    // 0x10265540
    bool spreading = false;
    if (mouthOn_) {
        spreading = 0.0f < spreadTimer_;
        if (spreading) {
            f32 remaining = spreadTimer_ - dt;
            if (remaining < 0.0f) remaining = 0.0f;
            spreadTimer_ = remaining;
        } else {
            f32 remaining = mouthTimer_ - dt;
            if (remaining < 0.0f) remaining = 0.0f;
            mouthTimer_ = remaining;

            if (remaining == 0.0f) {
                const f32 random = g_zd_RandomTable.next();
                spreadTimer_ = 1.0f;
                mouthTimer_ = (spreadTimerMax_ - m_BloodMouthSpread_TimerMin) * random + m_BloodMouthSpread_TimerMin;
            }
        }
    }

    Puppet::effectActiveSet(mouthSpreadFx_, spreading);  // 0x10272890(+0x268): never made
}

void CharacterVFX::mouthStop() {
    // 0x10265500
    if (!mouthOn_) return;

    Puppet::effectDestroy(mouthFx_);
    Puppet::effectDestroy(mouthSpreadFx_);
    mouthOn_ = false;
}

namespace {
std::vector<GoreEvent>& events() {
    static std::vector<GoreEvent> stored;
    return stored;
}
}  // namespace

void goreLogAdd(const GoreEvent& event) {
    // (bounded: a session without ZOMBI --headless --gore never takes them)
    if (events().size() >= kGoreEventLimit) return;

    GoreEvent captured = event;
    if (captured.object) captured.objectSerial = captured.object->debugSerialGet();
    events().push_back(captured);
}

std::vector<GoreEvent> goreLogTake() {
    std::vector<GoreEvent> taken = std::move(events());
    events().clear();
    return taken;
}

}  // namespace Rabbids
