#pragma once

#include <set>
#include <vector>

#include "Abi/Handles.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Gear/Types.h"
#include "Abi/Inspection.h"

// CharacterVFX (header): a character's effects and the three reflected records its fields and the effects use.
// CharacterVFX is the zombie's m_CharacterVFX (rabbids::CharacterVFX, hash 0xDCF126E8): the blood of its hits, the
// cut limbs, the head's stages, the rain and the water curtains, the zombie types' looks. Dismemberment is one limb
// set's stump or pendulum template, FadeParams a screen fade the SFX manager runs, HitEntry one weapon type's hit
// effect. The tools' gore event log (goreLogAdd, goreLogTake) is declared at the end.
// Was: dismemberment.h, fade_params.h, hit_entry.h, character_vfx.h, gore_log.h.
// Specified by docs/gameplay/gore.md, docs/gameplay/zombie_types.md and docs/formats/postprocess.md (the fades); the
// [I]s are in docs/deviations.md T47, the original's defects in docs/known-bugs.md #52 and #53.

namespace Rabbids {

class Puppet;

// rabbids::Dismemberment (hash 0xAC1FF0F9, size 0x18, registration 0x1026C810): a stump or a flesh
// pendulum for the limbs it's flagged for (CharacterVFX's m_Dismemberment_Templates,
// docs/gameplay/gore.md 2.2, 5.1).
struct Dismemberment {
    u32 sfxTemplate = 0;        // +0: SFXTemplate (a template's reference: [I] its key, T42 (1))
    u32 sfxTemplateJapan = 0;   // +8: SFXTemplate_JAPAN
    bool leftLeg = false;       // +0x10
    bool rightLeg = false;      // +0x11
    bool leftArm = false;       // +0x12
    bool rightArm = false;      // +0x13
    bool pendulum = false;      // +0x14: bPendulum

    static Dismemberment read(const reflx::View& values) {
        Dismemberment dismemberment;
        dismemberment.sfxTemplate = values.keyField("SFXTemplate").value_or(0);
        dismemberment.sfxTemplateJapan = values.keyField("SFXTemplate_JAPAN").value_or(0);
        dismemberment.leftLeg = values.boolField("bLeftLeg").value_or(false);
        dismemberment.rightLeg = values.boolField("bRightLeg").value_or(false);
        dismemberment.leftArm = values.boolField("bLeftArm").value_or(false);
        dismemberment.rightArm = values.boolField("bRightArm").value_or(false);
        dismemberment.pendulum = values.boolField("bPendulum").value_or(false);

        return dismemberment;
    }
};

// rabbids::FadeParams (hash 0x64711F29, 0x10 bytes, registration 0x1028EF50, an empty constructor
// 0x101FFEF0 over zeroed memory): a fade of the screen (and the world's sound) to or from black or
// white, which the SFX manager runs (SFXManager::fade, 0x1028E960): Exec_StartFade's parameters,
// rabbids::ActivatorEvent's m_Start_Fade / m_Stop_Fade. docs/formats/postprocess.md, Timed cross-fades.
struct FadeParams {
    i32 way = 0;        // m_Way (+0): 0 none, 1 from the colour (its block off), 2 to it (its block on)
    f32 duration = 0;   // m_Duration (+4): seconds, the block's fade in (way 2) or fade out (way 1)
    i32 color = 0;      // m_Color (+8): 0 black (render parameters 10, FadeBlack), 1 white (11, FadeWhite)
    i32 smx = 0;        // m_SMX_ID (+0xC): the SFX manager's kit item to play, -1 its own fade sounds

    // The fields of a reflected FadeParams, 0 where the file has none
    static FadeParams read(const reflx::View& values) {
        return {values.i32Field("m_Way").value_or(0), values.f32Field("m_Duration").value_or(0.0f),
                values.i32Field("m_Color").value_or(0), values.i32Field("m_SMX_ID").value_or(0)};
    }
};

// rabbids::HitEntry (hash 0xF54C690A, size 0x28, registration 0x1026C9B0): one weapon type's hit
// effect on a character (CharacterVFX's m_Hit_SFXTemplates, docs/gameplay/gore.md 2.2, 3.2).
struct HitEntry {
    i32 weapon = 0;            // +0: Weapon, the weapon type (docs/gameplay/melee.md 2.2)
    u32 sfxTemplate = 0;       // +4: SFXTemplate (a template's reference: [I] its key, T42 (1))
    u32 sfxTemplateFire = 0;   // +0xC: SFXTemplate_Fire (paf type 0x200)
    u32 sfxTemplateArmored = 0;  // +0x14: SFXTemplate_Armored (the armour took the hit)
    bool randomRotate = false;   // +0x1C: RandomRotateSFX
    f32 holeSizeMin = 0;        // +0x20: HoleSizeMin
    f32 holeSizeMax = 0;        // +0x24: HoleSizeMax

    static HitEntry read(const reflx::View& values) {
        HitEntry entry;
        entry.weapon = values.i32Field("Weapon").value_or(0);
        entry.sfxTemplate = values.keyField("SFXTemplate").value_or(0);
        entry.sfxTemplateFire = values.keyField("SFXTemplate_Fire").value_or(0);
        entry.sfxTemplateArmored = values.keyField("SFXTemplate_Armored").value_or(0);
        entry.randomRotate = values.boolField("RandomRotateSFX").value_or(false);
        entry.holeSizeMin = values.f32Field("HoleSizeMin").value_or(0.0f);
        entry.holeSizeMax = values.f32Field("HoleSizeMax").value_or(0.0f);

        return entry;
    }
};

// rabbids::CharacterVFX (hash 0xDCF126E8, size 0x35C, registration 0x1026BB30, constructor
// 0x10264C00): a character's effects, the zombie's m_CharacterVFX (BaseEnemy_Puppet +0x5D4): the
// blood of its hits, the splash behind, the head's stages, the cut limbs (their bones shrunk every
// frame), the blood mouth, the pool under the body (never armed). docs/gameplay/gore.md 2.1, 3, 4,
// 5, 11. [I]s: docs/deviations.md T47.
class CharacterVFX {
public:
    // +0xF8 m_BloodMouth_BoneId (the zombie puppet's +0x6CC: the spit leaves the mouth there)
    u32 mouthBone() const { return m_BloodMouth_BoneId; }

    // The spitter's smoke (CharacterVfxSpecials.cpp; docs/gameplay/zombie_types.md 5.4).
    // 0x1026A210 (the take): m_Spitter_SFXTemplate_Body on m_BoneId_Default once (+0x1FC, not
    // destroyable, the bone's default frame), +0x1B4 on; 0x1026A250 (the death's start): the body's
    // smoke let go (0x10272820), +0x1B4 off
    void spitterSmokeStart();
    void spitterSmokeStop();

    // 0x10265A60 / 0x10265B20: flames, sound, material transition.
    void burnStart();
    void burnStop();
    void decayStart(); // 0x10265D90
    void decayStop();  // 0x10266160

    // The super zombie's look (CharacterVfxSpecials.cpp; docs/gameplay/zombie_types.md 7.1).
    // 0x1026AA30 (the take): the material channel 0x3D on for regions 0x30, m_SuperZombie_SFXTemplate_Body
    // on m_BoneId_Default once (+0x208), +0x1B5 on; 0x1026AA80 (the death's start): the channel off,
    // the body's smoke let go, +0x1B5 off
    void superLookStart();
    void superLookStop();

    // The radar jammer (CharacterVfxSpecials.cpp; docs/gameplay/zombie_types.md 8): her look on
    // (0x10268420: DistortWave 0x15 and EyesFX 0x16, m_JammerMagnetic_SFXTemplate linked to Hips
    // once, +0x324 / +0x328; with `sound` the hum, item 0x11D, into +0x224) or off (0x10268530);
    // the teleport's ghost (0x10268630: m_JammerTeleport_PuppetTemplate facing `dir` with its two
    // effects on its Hips, +0x32C / +0x330) and its end (0x10268930); the flash where she reappears
    // (0x102685F0); the exploding death (0x102682B0: the Death channel 0x17 for `time`,
    // m_JammerExplodingDeath_SFXTemplate at the Hips) and its clock in the update
    void jammerLookSet(bool on, bool sound);

    // The screamer (CharacterVfxSpecials.cpp; docs/gameplay/zombie_types.md 9): his aura
    // (0x10269D50: m_Screamer_SFXTemplate on Spine2 once, +0x1F8, not destroyable) and its end
    // (0x10269D90); the scream's burst (0x10269CC0: m_Screamer_ScreamSFXTemplate on Spine2 unless
    // one still lives, +0x1F4, destroyable) and its end (0x10269D20)
    void screamerAuraStart();
    void screamerAuraStop();
    void screamBurstStart();
    void screamBurstStop();
    void ghostMake(Gear::Vec3 dir);
    void ghostDestroy();
    bool ghostLive() const { return ghostRef_ != nullptr; }  // ours (co-op: the check of a guest's teleport)
    bool burning() const { return burning_; }                 // ours (co-op: a zombie's fire told to the guests)
    void teleportFlash();

    // 0x10269EA0 / 0x1026AF90: wet material and linked shoulder/head rain
    // emitters, exposed only when projected onto outdoor navmesh layer 5.
    void rainSet(bool on, i32 channel);

    // 0x10266250: the three rain attachments unlinked and destroyed (the rain's stop, the decay's start and,
    // for every zombie with a puppet, the death behaviour's start 0x10095D50)
    void rainFxClear();
    i32 rainChannel() const { return rainChannel_; }
    bool rainVisible() const { return rainVisible_; }
    i32 rainFxCount() const {
        return (rainShoulder_[0] != nullptr) + (rainShoulder_[1] != nullptr) + (rainHead_ != nullptr);
    }

    // The water curtains' copies on (+0x355) and how many there are (tools)
    bool curtainOn() const { return curtainOn_; }
    i32 curtainFxCount() const {
        return (curtainFx_[0] != nullptr) + (curtainFx_[1] != nullptr) + (curtainFx_[2] != nullptr);
    }

    void explodingDeath(f32 time);
    void deathShaderUpdate(f32 dt);
    f32 timeJamDeathShader() const { return m_TimeJamDeathShader; }  // +0x168 (the puppet's +0x73C)

    // +0x2D: the take's m_bCanGetDismembered off for a jammer (her puppet's +0x601)
    void canDismemberSet(bool on) { m_bCanGetDismembered = on; }

    // 0x10264C00 and the fields of 0x1026BB30. The constructor takes one value of the gamecode's
    // random table (+0x33C = (value + 1) × 0.4: the first period of the rain's check, 0x1026AF90,
    // which the init sets back to 0; docs/gameplay/zombie_types.md 12.4)
    explicit CharacterVFX(const reflx::View& values);

    // 0x1026B410 (from the BaseEnemy_Puppet's init 0x100D0490): the puppet (+0x358), its object
    // (+0x1A4), skeleton (+0x1A8) and table (+0x1AC); the rain's timer and position 0
    void init(Puppet* puppet);

    // The rabbids::BunnyPuppet's vt+0x1A8 (0x10086A60): m_VisualId_Normal (+0) = 100
    void visualNormalSet(i32 id) { m_VisualId_Normal = id; }

    // 0x10269930: every effect destroyed (the head's stages, the hits', the splashes', the mouth's,
    // the stuck projectiles', the cut limbs'), the cut and stuck sets emptied, the decay ended, every
    // visual of the object hidden; with `start` m_VisualId_Normal shown, the effects enabled (+0x1C1)
    // and the blood mouth started (0x10265430); the material channels off through the Shape_Manager
    // (0x3D for regions 0x30, then per visual 0xC, 0xD, 0xB, 2 and 1 for 0x7F); the super zombie's
    // and the spitter's body smoke. [I] Electrified remains unmirrored (T65).
    void clear(bool start);

    // 0x1026AC20 (the puppet's after-physics callback 0x100867A0): the cut bones shrunk (0x10266F00),
    // the blood mouth's timer (0x10265540), the puddle (0x10265610: never armed, known-bugs.md #52),
    // the rain's exposure (0x1026AF90), the super zombie's and the spitter's arms (0x1026AAC0,
    // 0x1026A280) and the water curtains: while the puppet's actor is under one (its +0x310, which
    // the enemy manager's update sets) the three copies are made (0x1026A360), once it isn't they
    // go (0x1026A790). Decay alignment/end (0x102661A0) runs first. [I] The holes' queue
    // (0x10268100: empty, m_bCanGetHoles 0) and +0x318's object (0x10269DF0) aren't mirrored.
    // Burning arms and the fade run here.
    void update(f32 dt);

    // 0x10267A00: a hit's effects at `pos` along `dir` (the paf's): every m_Hit_SFXTemplates entry
    // of the weapon type (no break) spawns its template (the fire one for type 0x200, the armoured
    // one for an armour's hit) there, Z along dir, Y up turned about dir by MTH_FloatRand(0, 2π)
    // with RandomRotateSFX, kept in the hits' list (+0x2A0); each draws its hole's size from the
    // generator (a hole only with m_bCanGetHoles: [I] recorded); then the wound on the bone (Head,
    // Spine, the forearms, the legs: its size, roll and texture drawn) handed to the Shape_Manager
    // (0x10271400: a projection on the blood channel's entries of the bone's region)
    void hitEffect(Gear::Vec3 pos, Gear::Vec3 dir, f32 damage, u32 type, i32 weaponType, i32 level, u32 bone,
                   bool armour);

    // 0x102657C0: the blood splash behind: a ray 5 m from `pos` along −v (v = −dir, tilted: a
    // quarter of the way to up, 0x103006B0), the puppet's object ignored; at its hit
    // m_BloodSplash_SFXTemplate spawned (Z = v, Y = (0, 1, 0)), kept in the splashes' list (+0x2B0)
    void splash(Gear::Vec3 pos, Gear::Vec3 dir, bool tilted);

    // 0x102663C0 (CUT): with m_bCanGetDismembered, a part not cut yet among the limbs, the head and
    // HeadDeform1: into the cut set (shrunk every frame), its ragdoll body off ([I] MOTION:
    // recorded), then the head off (Head), the half head (HeadDeform1), or a limb's stump drawn among
    // its entries and spawned on the stump bone (half the time a pendulum too)
    void cut(u32 part);

    // 0x10267630 (the finishing blow's kill, the BunnyPuppet's vt+0x5C): once (+0x1BB),
    // m_FinishHim_SFXTemplate on Neck, its frame the neck's horizon (SKL_GlobalHorizonGet) made level
    void headSmash();

    // 0x102673F0 (an explosion's hit, the hit reaction's enter, docs/gameplay/gore.md 5.2): once
    // (+0x1BC), not decaying and enabled: m_Exploded_SFXTemplate on m_BoneId_Default (+0x270), then
    // `limbs` cuts drawn among the forearms, the legs and (with `head`) the head; the bone the hit
    // takes: Spine, or the cuts' (the first; a forearm replaced by the next; a leg by the head)
    u32 explode(i32 limbs, bool head);

    // 0x10265500 (the death's enter, the head off): the blood mouth's effects destroyed
    void mouthStop();

    // 0x10265D00 (a corpse's cheap test, the puppet's vt+0x158): no effect going on: +0x1B6,
    // +0x1B7, the decay (+0x1BE) and +0x356 clear, the objects +0x214, +0x21C and +0x220 gone. [I]
    // The electrified flag remains absent (T65); burning and its retained copies are checked.
    bool quiet() const;

    // 0x10266D00: a bone in the cut set (+0x2CC)
    bool boneCut(u32 bone) const { return cut_.count(bone) != 0; }

    // 0x10266E60: a leg cut off (LeftLeg 0x060DF401 or RightLeg 0x863D09FC in the cut set): the
    // zombie crawls (its default category 4, BunnyPuppet's crawl-ahead test 0x1008DA80) and takes
    // only the default and drop links (BunnyActor vt+0xF0, 0x10097450)
    bool legCut() const { return boneCut(kLeftLegBone) || boneCut(kRightLegBone); }

    // 0x10266D50: a bone holding a projectile (+0x2D4)
    bool boneStuck(u32 bone) const { return stuck_.count(bone) != 0; }

    // 0x102668B0: the bone noted as holding a projectile.
    void boneStick(u32 bone) { stuck_.insert(bone); }

    // 0x10269250: retain a crossbow projectile on the hit bone and follow its skeleton/table.
    bool projectileStick(OBJRef* projectile, u32 bone, Gear::Vec3 hit, bool cut);
    void projectileRemove();  // 0x10268A90: destroy the first retained projectile whose reference resolves
    size_t stuckProjectileCount() const { return stuckProjectiles_.size(); }
    OBJ* stuckProjectileObject(size_t i) const;

    bool canDismember() const { return m_bCanGetDismembered; }  // +0x2D
    u32 headBone() const { return m_BoneId_Head; }           // +0x28

private:
    // The skeleton's bone hashes the cut set is asked about (the other bones are the .cpp's and CharacterVfxHits.cpp's)
    static constexpr u32 kLeftLegBone = 0x060DF401u;   // LeftLeg
    static constexpr u32 kRightLegBone = 0x863D09FCu;  // RightLeg

    // 0x102678D0: once (+0x1BA, not after the head off), m_HalfHeadshot_SFXTemplate on the bone
    void halfHead(u32 bone);

    // 0x10267940: once (+0x1B9): the mouth stopped, the half head's effect removed,
    // m_Headshot_SFXTemplate and m_Headshot_Bloodspurt_SFXTemplate on the bone
    void headOff(u32 bone);

    // 0x10265430: the blood mouth on m_BloodMouth_BoneId (not with the head cut), its spread
    // effect's sub-effects off (0x10272890), a 10–30 s timer drawn from the table
    void mouthStart();

    // 0x10265540: the mouth's timer, then a 1 s spread (a new table draw each time), which switches
    // the spread effect's sub-effects (+0x268, never made: known-bugs.md #53)
    void mouthUpdate(f32 dt);

    // 0x10265610 (CharacterVfxHits.cpp): the blood pool under the body. With its trigger (+0x1C0),
    // no pool yet (+0x26C), not decaying, enabled and the puppet at rest (vt+0xB4): a ray 0.5 m down
    // from m_BoneId_Default, the puppet's object ignored; at its hit m_BloodPuddle_SFXTemplate
    // spawned (Z the hit's normal, Y the object's sight, 0.01 m above the hit) into +0x26C.
    // Unreachable: nothing arms the trigger (known-bugs.md #52)
    void puddle();

    // 0x10266F00: every cut bone's local rotation rows scaled by 0.01 (SKL_LocalGet / LocalSet)
    void shrink();

    // 0x1026A280 (the update): for each forearm (LeftForeArm, RightForeArm), with +0x1B4 and the
    // forearm not cut, m_Spitter_SFXTemplate_Arm on it once (+0x200, +0x204); otherwise its smoke
    // let go
    void spitterArms();
    void decayUpdate(); // 0x102661A0
    void decayAlign();  // 0x1026AE00
    void burnArms();       // 0x10265C10
    void burnFadeUpdate(f32 dt); // 0x1026AC20

    // 0x1026AAC0 (the update, before the spitter's): the same for the super zombie, with +0x1B5 and
    // m_SuperZombie_SFXTemplate_Arm (+0x20C, +0x210)
    void superArms();
    void rainUpdate(f32 dt);
    void rainFxPhase(OBJRef* ref, bool light, bool heavy);
    OBJRef* rainFxSpawn(u32 key, u32 bone, i32& link, bool reverse);

    // 0x1026A360: the water curtain's copies made where missing: m_ShoulderUnderWaterCurtain's on
    // the two shoulders (F60647E5 with the link offset diag(1, -1, -1), 2D4660A8), m_HeadUnderWater-
    // Curtain's on the head (07C159A2); each applied, rendered, an SFX_ParticuleAutoDestroy's not
    // to be destroyed (0x1011FDF0(0, 0)); +0x355 set
    void curtainSpawn();
    OBJRef* curtainFxSpawn(u32 key, u32 bone, i32& link, bool reverse);

    // 0x1026A790: each copy's link destroyed while it exists, the copy let go (an SFX_Particule-
    // AutoDestroy's stopped and left to die, 0x1011FDF0(1, 1), else destroyed); +0x355 cleared
    void curtainClear();

    // A hook for the tools (ZOMBI --headless --melee's effects) on the puppet: what isn't mirrored
    void hook(const char* what);

    // The reflected fields (0x1026BB30)
    i32 m_VisualId_Normal = -1;      // +0: m_VisualId_Normal
    u32 normalDecay_ = 0, ashesDecay_ = 0; // +0x10C, +0x88: decay templates
    u32 decayTemplate_ = 0; // +0x1EC: current decay descriptor's template
    OBJRef* decayFx_ = nullptr; // +0x274
    bool decayFirstUpdate_ = false, decayHidden_ = false; // +0x1E8, +0x353
    u32 burnBody_ = 0, burnLight_ = 0, burnArm_ = 0; // +0x70, +0x78, +0x80
    bool burning_ = false;      // +0x1B6
    bool burnFade_ = false;     // +0x356
    f32 burnFadeClock_ = 0;     // +0x34C
    OBJRef* burnBodyFx_ = nullptr; // +0x214
    OBJRef* burnLightFx_ = nullptr; // +0x218
    OBJRef* burnArmFx_[2] = {}; // +0x21C, +0x220
    SoundInstanceList burnSound_{{0}, 0}; // +0x238
    u32 m_BoneId_Default = 0;        // +0x20: m_BoneId_Default
    u32 m_JammerExplodingDeath_SFXTemplate = 0;     // +0x150: m_JammerExplodingDeath_SFXTemplate
    u32 m_JammerMagnetic_SFXTemplate = 0;           // +0x160: m_JammerMagnetic_SFXTemplate
    f32 m_TimeJamDeathShader = 0; // +0x168: m_TimeJamDeathShader
    u32 m_JammerTeleport_PuppetTemplate = 0;           // +0x16C: m_JammerTeleport_PuppetTemplate
    u32 m_JammerTeleport_PuppetSFXTemplate = 0;        // +0x174: m_JammerTeleport_PuppetSFXTemplate
    u32 m_JammerTeleport_SFXTemplate = 0;     // +0x17C: m_JammerTeleport_SFXTemplate
    SoundInstanceList jammerHum_{{0}, 0};  // +0x224 (0x1000D3F0(0, 0))
    f32 deathShaderClock_ = -1;  // +0x31C: the Death channel's clock, −1 off
    f32 deathShaderTime_ = 0;    // +0x320
    OBJRef* magneticRef_ = nullptr;  // +0x324
    i64 magneticLink_ = -1;             // +0x328
    OBJRef* ghostRef_ = nullptr;     // +0x32C
    OBJRef* ghostSfxRef_ = nullptr;  // +0x330
    u32 m_Screamer_SFXTemplate = 0;        // +0x60: m_Screamer_SFXTemplate
    u32 m_Screamer_ScreamSFXTemplate = 0;          // +0x68: m_Screamer_ScreamSFXTemplate
    OBJRef* screamBurstFx_ = nullptr;  // +0x1F4
    OBJRef* screamerAuraFx_ = nullptr; // +0x1F8
    u32 m_SuperZombie_SFXTemplate_Body = 0;          // +0x40: m_SuperZombie_SFXTemplate_Body
    u32 m_SuperZombie_SFXTemplate_Arm = 0;           // +0x48: m_SuperZombie_SFXTemplate_Arm
    bool super_ = false;         // +0x1B5
    OBJRef* superBodyFx_ = nullptr;     // +0x208
    OBJRef* superArmFx_[2] = {};        // +0x20C, +0x210
    u32 m_Spitter_SFXTemplate_Body = 0;        // +0x50: m_Spitter_SFXTemplate_Body
    u32 m_Spitter_SFXTemplate_Arm = 0;         // +0x58: m_Spitter_SFXTemplate_Arm
    bool spitter_ = false;       // +0x1B4
    OBJRef* spitterBodyFx_ = nullptr;     // +0x1FC
    OBJRef* spitterArmFx_[2] = {};        // +0x200, +0x204
    u32 m_BoneId_Head = 0;           // +0x28: m_BoneId_Head
    u32 m_ShoulderRain_SFXTemplate = 0;       // +0x140: m_ShoulderRain_SFXTemplate
    u32 m_HeadRain_SFXTemplate = 0;           // +0x148: m_HeadRain_SFXTemplate
    u32 m_HeadUnderWaterCurtain_SFXTemplate = 0;        // +0x184: m_HeadUnderWaterCurtain_SFXTemplate
    u32 m_ShoulderUnderWaterCurtain_SFXTemplate = 0;    // +0x18C: m_ShoulderUnderWaterCurtain_SFXTemplate
    bool m_bCanGetHoles = false;   // +0x2C: m_bCanGetHoles
    bool m_bCanGetDismembered = true;   // +0x2D: m_bCanGetDismembered (the constructor's 1)
    std::vector<HitEntry> m_Hit_SFXTemplates;  // +0x30: m_Hit_SFXTemplates
    u32 m_Headshot_SFXTemplate = 0, headshotJapan_ = 0;  // +0xB0, +0xB8: m_Headshot_SFXTemplate(_JAPAN)
    u32 m_HalfHeadshot_SFXTemplate = 0, halfHeadshotJapan_ = 0;  // +0xC0, +0xC8: m_HalfHeadshot_SFXTemplate(_JAPAN)
    u32 m_Headshot_Bloodspurt_SFXTemplate = 0;         // +0xD0: m_Headshot_Bloodspurt_SFXTemplate
    u32 m_Exploded_SFXTemplate = 0;        // +0xD8: m_Exploded_SFXTemplate
    u32 m_BloodSplash_SFXTemplate = 0;        // +0xE0: m_BloodSplash_SFXTemplate
    u32 m_BloodPuddle_SFXTemplate = 0;        // +0xE8: m_BloodPuddle_SFXTemplate
    u32 m_BloodMouth_SFXTemplate = 0;         // +0xF0: m_BloodMouth_SFXTemplate
    u32 m_BloodMouth_BoneId = 0;     // +0xF8: m_BloodMouth_BoneId
    f32 m_BloodMouthSpread_TimerMin = 0, spreadTimerMax_ = 0;  // +0x104, +0x108: m_BloodMouthSpread_TimerMin / Max
    std::vector<Dismemberment> m_Dismemberment_Templates;  // +0x114: m_Dismemberment_Templates
    f32 m_Pendulum_Probability = 0;  // +0x124: m_Pendulum_Probability
    u32 m_FinishHim_SFXTemplate = 0, finishHimJapan_ = 0;  // +0x128, +0x130: m_FinishHim_SFXTemplate(_JAPAN)
    std::vector<u32> m_ProjectedTexture;  // +0x194: m_ProjectedTexture (the wounds' textures)

    // The run-time state
    Puppet* puppet_ = nullptr;   // +0x358
    MDF* skeleton_ = nullptr;  // +0x1A8
    MDF* table_ = nullptr;     // +0x1AC
    bool headOff_ = false;        // +0x1B9
    bool halfHeadShown_ = false;  // +0x1BA
    bool headSmashed_ = false;    // +0x1BB
    bool exploded_ = false;       // +0x1BC
    bool decaying_ = false;       // +0x1BE
    bool mouthOn_ = false;        // +0x1BF

    // +0x1C0: the puddle's trigger. Never armed in the original (0x10265E73, 0x10269A70 only clear
    // it; known-bugs #52), so never set here either
    bool puddleArmed_ = false;
    bool enabled_ = false;        // +0x1C1
    f32 mouthTimer_ = 0;          // +0x1C4
    f32 spreadTimer_ = 0;         // +0x1C8
    OBJRef* headshotFx_ = nullptr;    // +0x254
    OBJRef* bloodspurtFx_ = nullptr;  // +0x258
    OBJRef* halfHeadFx_ = nullptr;    // +0x25C
    OBJRef* headSmashFx_ = nullptr;   // +0x260
    OBJRef* explodedFx_ = nullptr;    // +0x270
    OBJRef* mouthFx_ = nullptr;       // +0x264
    OBJRef* mouthSpreadFx_ = nullptr; // +0x268 (never made)
    OBJRef* puddleFx_ = nullptr;      // +0x26C (never made: known-bugs.md #52)
    std::vector<OBJRef*> hitFx_;      // +0x2A0
    std::vector<OBJRef*> splashFx_;   // +0x2B0
    std::set<u32> cut_;                  // +0x2CC
    std::set<u32> stuck_;                // +0x2D4
    struct StuckProjectile {
        OBJRef* object;
        i64 link;
        u32 bone;
    };

    std::vector<StuckProjectile> stuckProjectiles_;  // +0x2C0
    std::vector<OBJRef*> cutFx_;      // +0x2E0
    f32 specialTimer_ = 0;               // +0x33C
    i32 rainChannel_ = 0;                 // +0x338
    bool rainOn_ = false;                 // +0x351
    bool rainVisible_ = false;            // +0x352
    OBJRef* rainShoulder_[2] = {};     // +0x278, +0x280
    OBJRef* rainHead_ = nullptr;       // +0x288
    i32 rainLinks_[3] = {-1, -1, -1};     // +0x27C, +0x284, +0x28C

    // The water curtain's copies (+0x2F0 / +0x2F4 the shoulders', +0x2F8 the head's) and their
    // links (+0x2FC / +0x300 / +0x304), +0x355 while they're made
    OBJRef* curtainFx_[3] = {};
    i32 curtainLinks_[3] = {-1, -1, -1};
    bool curtainOn_ = false;
};

// Tools only (docs/deviations.md #7): the effects' events as the gamecode makes them (an effect
// spawned, an effect object's state changes and its destruction), which ZOMBI --headless --gore prints
// (Abi/Inspection.h, RabbidsTools::goreEventsGet). The original has no such record.
void goreLogAdd(const GoreEvent& event);

// The events since the last call
std::vector<GoreEvent> goreLogTake();

}  // namespace Rabbids
