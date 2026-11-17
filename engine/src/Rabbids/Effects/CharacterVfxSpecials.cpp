#include <cmath>

#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"

// CharacterVfxSpecials (source): the parts of rabbids::CharacterVFX that dress a zombie in the look of its
// special state or type: the burning (its flames, its arms and the 1.5 s fade to black), the decay (the
// putrefaction channel, the dissolve effect that follows the hips, and the release of the stuck bolts),
// the spitter's smoke, the super zombie's look, the radar jammer's look, teleport ghost, flash and exploding
// death, and the screamer's aura and scream burst.
// Was: character_vfx_burning.cpp, character_vfx_decay.cpp, character_vfx_specials.cpp, character_vfx_jammer.cpp,
// character_vfx_screamer.cpp.
// Specified by docs/gameplay/zombie_types.md (5 the spitter, 7.1 the super zombie, 8.1, 8.2 and 8.4 the jammer,
// 9.1 and 9.2 the screamer, 12.2 the burn) and docs/gameplay/gore.md 7.4 (the decay). The file-level
// `#pragma clang fp contract(off)` before the decay's helper covers the decay part, which is last in the file
// (burnFadeUpdate has a function-body one of its own).

namespace Rabbids {

namespace {
// The forearms' bone hashes (the burning, the spitter's and the super zombie's arm effects sit on them)
constexpr u32 kLeftForeArm = 0x89B93A80;
constexpr u32 kRightForeArm = 0x7257A1AA;

// The hips' bone hash as the skeleton natives take it (the decay's alignment, the jammer's magnetic
// particles and ghost, her exploding death)
constexpr i64 kHips = i64(u64(0xDED10611u));

// The component class of an object's MOTION modifier (OBJ_MDFGet's type); its index 1 is the ragdoll's
constexpr i64 kMotion = 0x44;

// The zombie's material animation channels (gore.md 7.1) the looks switch
constexpr i32 kPutrefactionChannel = 0xB;  // Putrefaction: the decay
constexpr i32 kBurningChannel = 0xC;       // Burning (2 layers)
constexpr i32 kElectrifiedChannel = 0xD;   // the electrified zombie's, which the zombies' library lacks (T65)
constexpr i32 kBlackBurntChannel = 0x10;   // BlackBurnt: the burnt body after the fade
constexpr i32 kDistortWaveChannel = 0x15;  // DistortWave: the jammer's heat haze
constexpr i32 kEyesFxChannel = 0x16;       // EyesFX: the jammer's eyes
constexpr i32 kDeathChannel = 0x17;        // Death: the jammer's exploding death
constexpr i32 kSuperLookChannel = 0x3D;    // the super zombie's look (the library lacks it too, gore.md 14)

// The region masks the channels are switched for (gore.md 7.1: the bits of the Shape_Manager's regions)
constexpr u32 kAllRegions = 0x7F;
constexpr u32 kEyeRegions = 0x30;  // [I] by use: the regions 16 and 32 (gore.md 7.1: the eyes, hair and hat)

// The parameters of a material layer (gore.md 7.4, 7.1): its clock, its alpha test's threshold and its opacity
constexpr i32 kLayerClockParam = 0x1C;
constexpr i32 kLayerThresholdParam = 0x1D;
constexpr i32 kLayerOpacityParam = 0x1E;

// The burn's fade parameter (zombie_types.md 12.2: parameter 0x10006, CV+0x34C and +0x356) and its length
constexpr i32 kBurnFadeParam = 0x10006;
constexpr f32 kBurnFadeSeconds = 1.5f;
constexpr f32 kBurnFadeRate = 0.6666667f;  // 1 / 1.5 as a float

// The sound items the puppet plays (burning: Zmb_Gen_Sfx_Burning_Lp; jammer: Zmb_Nurse_Focus)
constexpr i32 kBurningLoopItem = 100;
constexpr i32 kJammerHumItem = 0x11D;
}  // namespace

bool CharacterVFX::quiet() const {
    // 0x10265D00: not burning (+0x1B6), electrified (+0x1B7: T65, never), decaying (+0x1BE) or
    // fading (+0x356), and the burning body's (+0x214) and arms' (+0x21C, +0x220) copies gone
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto gone = [&](OBJRef* ref) { return !ref || !ai.SCR_ObjRefResolve(ref); };

    return !burning_ && !decaying_ && !burnFade_ && gone(burnBodyFx_) && gone(burnArmFx_[0]) && gone(burnArmFx_[1]);
}

void CharacterVFX::burnStart() {
    // 0x10265A60: Burning replaces putrefaction/electricity, once per ignition.
    if (burning_ || decaying_ || !enabled_ || !puppet_) return;
    burning_ = true;
    hook("burn 0x10265A60");
    puppet_->channelSet(kPutrefactionChannel, false, kAllRegions);
    puppet_->channelSet(kElectrifiedChannel, false, kAllRegions);
    puppet_->channelSet(kBurningChannel, true, kAllRegions);
    burnBodyFx_ = puppet_->effectSpawn(burnBody_, m_BoneId_Default, nullptr, false);
    burnLightFx_ = puppet_->effectSpawn(burnLight_, m_BoneId_Default, nullptr, false);
    puppet_->playSound(kBurningLoopItem, burnSound_, -1, -1, 0);
}

void CharacterVFX::burnStop() {
    // 0x10265B20: release the emitters and start the 1.5 s transition to BlackBurnt.
    if (!burning_) return;
    burning_ = false;
    hook("burn stop 0x10265B20");
    Puppet::effectDestroy(burnBodyFx_);
    Puppet::effectDestroy(burnLightFx_);
    burnFadeClock_ = 0;
    burnFade_ = true;
    puppet_->channelSet(kBlackBurntChannel, true, kAllRegions);
    puppet_->channelFloatSet(kBlackBurntChannel, kBurnFadeParam, 0);

    // +0x1E0/+0x1E4 also cache normal visual / ashes material ids; the decay
    // consumer uses the existing channel B rather than reading these ids.
    decayTemplate_ = ashesDecay_;  // +0x1EC, consumed by 0x10265D90
    soundListStop(burnSound_);
}

void CharacterVFX::burnArms() {
    // 0x10265C10: independent emitters, released when the forearm is cut.
    constexpr u32 bones[] = {kLeftForeArm, kRightForeArm};
    for (int i = 0; i < 2; ++i) {
        if (burning_ && !boneCut(bones[i])) {
            if (!burnArmFx_[i] && puppet_) burnArmFx_[i] = puppet_->effectSpawn(burnArm_, bones[i], nullptr, false);
        } else if (burnArmFx_[i])
            Puppet::effectDestroy(burnArmFx_[i]);
    }
}

void CharacterVFX::burnFadeUpdate(f32 dt) {
    // Tail of 0x1026AC20. BlackBurnt remains enabled after this transition.
#pragma clang fp contract(off)
    if (!burnFade_) return;
    burnFadeClock_ += dt;
    if (burnFadeClock_ < kBurnFadeSeconds) {
        const f32 fadeValue = (kBurnFadeSeconds - burnFadeClock_) * kBurnFadeRate;
        puppet_->channelFloatSet(kBurningChannel, kBurnFadeParam, fadeValue);
        puppet_->channelFloatSet(kBlackBurntChannel, kBurnFadeParam, 1.0f - fadeValue);
    } else {
        burnFade_ = false;
        hook("burn faded 0x1026AC20");
        puppet_->channelSet(kBurningChannel, false, kAllRegions);
    }
}

// rabbids::CharacterVFX's parts for the special zombies (docs/gameplay/zombie_types.md): the
// spitter's smoke, the super zombie's look.
void CharacterVFX::spitterSmokeStart() {
    // 0x1026A210
    if (!spitterBodyFx_ && puppet_)
        spitterBodyFx_ = puppet_->effectSpawn(m_Spitter_SFXTemplate_Body, m_BoneId_Default, nullptr, false);
    spitter_ = true;
}

void CharacterVFX::spitterSmokeStop() {
    // 0x1026A250
    if (spitterBodyFx_) Puppet::effectDestroy(spitterBodyFx_);  // 0x10272820
    spitterBodyFx_ = nullptr;
    spitter_ = false;
}

void CharacterVFX::spitterArms() {
    // 0x1026A280: LeftForeArm, RightForeArm
    constexpr u32 kForearms[2] = {kLeftForeArm, kRightForeArm};
    for (int i = 0; i < 2; i++) {
        OBJRef*& fx = spitterArmFx_[i];
        if (spitter_ && !boneCut(kForearms[i])) {
            if (!fx && puppet_) fx = puppet_->effectSpawn(m_Spitter_SFXTemplate_Arm, kForearms[i], nullptr, false);
        } else if (fx) {
            Puppet::effectDestroy(fx);
        }
    }
}

void CharacterVFX::superLookStart() {
    // 0x1026AA30
    if (!puppet_) return;
    puppet_->channelSet(kSuperLookChannel, true, kEyeRegions);  // 0x102742D0
    if (!superBodyFx_)
        superBodyFx_ = puppet_->effectSpawn(m_SuperZombie_SFXTemplate_Body, m_BoneId_Default, nullptr, false);
    super_ = true;
}

void CharacterVFX::superLookStop() {
    // 0x1026AA80
    if (puppet_) puppet_->channelSet(kSuperLookChannel, false, kEyeRegions);
    if (superBodyFx_) Puppet::effectDestroy(superBodyFx_);  // 0x10272820
    super_ = false;
}

void CharacterVFX::superArms() {
    // 0x1026AAC0: LeftForeArm, RightForeArm (+0x2D0, the cut set)
    constexpr u32 kForearms[2] = {kLeftForeArm, kRightForeArm};
    for (int i = 0; i < 2; i++) {
        OBJRef*& fx = superArmFx_[i];
        if (super_ && !boneCut(kForearms[i])) {
            if (!fx && puppet_) fx = puppet_->effectSpawn(m_SuperZombie_SFXTemplate_Arm, kForearms[i], nullptr, false);
        } else if (fx) {
            Puppet::effectDestroy(fx);
        }
    }
}

// rabbids::CharacterVFX's radar jammer parts (docs/gameplay/zombie_types.md 8.1, 8.2, 8.4): her look
// (the heat haze, the eyes, the magnetic particles and the hum), the teleport's ghost and flash, and
// the exploding death's channel. (0x10268370, the projectiles stuck in her (+0x2C4) hidden while
// she's gone: [I] that list isn't kept, no weapon here sticks in a body.)
namespace {
constexpr i64 kTable = 7;

// A template's object (+4 of its reference, loaded: +8 > 0): [I] its key, the kit's model
OBJ* templateObject(u32 key) { return key ? g_ai_EngineInterface->objectGet(key) : nullptr; }

// 0x102FF6F0 with the sight (0, 1, 0) and the banking (1, 0, 0) (DAT_1035C0DC, DAT_1035C0D0): X
// (0, 0, −1), Y (0, 1, 0), Z (1, 0, 0), no translation
Gear::Mat4 hipsOffset() {
    Gear::Vec3 rows[3];
    frameRows({0, 1, 0}, {1, 0, 0}, rows);
    Gear::Mat4 matrix = Gear::Mat4::identity();
    for (int r = 0; r < 3; r++) {
        matrix.m[r * 4] = rows[r].x;
        matrix.m[r * 4 + 1] = rows[r].y;
        matrix.m[r * 4 + 2] = rows[r].z;
        matrix.m[r * 4 + 3] = 0;
    }

    return matrix;
}
}  // namespace

void CharacterVFX::jammerLookSet(bool on, bool sound) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (on) {
        // 0x10268420: DistortWave (0x15) on for regions 0x7F and EyesFX (0x16) for 0x30;
        // m_JammerMagnetic_SFXTemplate copied, shown and linked to Hips once (+0x324, +0x328); with
        // `sound` item 0x11D (Zmb_Nurse_Focus) looping into +0x224
        puppet_->channelSet(kDistortWaveChannel, true, kAllRegions);
        puppet_->channelSet(kEyesFxChannel, true, kEyeRegions);
        if (magneticLink_ == -1) {
            if (OBJ* model = templateObject(m_JammerMagnetic_SFXTemplate)) {
                if (OBJ* magnetic = ai.OBJ_Duplicate(model)) {
                    ai.OBJ_ControlRenderSet(magnetic, 1);
                    ai.OBJ_ControlApplySet(magnetic, 1);
                    magneticRef_ = ai.OBJ_ObjRefGet(magnetic);
                    if (magneticLink_ == -1) magneticLink_ = ai.TBL_LinkCreate(table_, kHips, magnetic);
                }
            }
        }

        if (sound) puppet_->playSound(kJammerHumItem, jammerHum_, -1, -1, 0);  // 0x10274DE0

        return;
    }

    // 0x10268530: the channels off, the magnetic copy unlinked and destroyed; with `sound` the hum
    // stopped (0x10274FF0)
    puppet_->channelSet(kDistortWaveChannel, false, kAllRegions);
    puppet_->channelSet(kEyesFxChannel, false, kEyeRegions);
    if (magneticLink_ != -1) {
        if (ai.TBL_LinkExists(table_, magneticLink_) != 0) ai.TBL_LinkDestroy(table_, magneticLink_);
        magneticLink_ = -1;
        ai.OBJ_DestroyRequest(ai.SCR_ObjRefResolve(magneticRef_));
    }

    if (sound) soundListStop(jammerHum_);
}

void CharacterVFX::ghostMake(Gear::Vec3 dir) {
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
    Gear::Vec3 pos = puppet_->object->posGet();
    const Gear::Vec3 up{0, 0, 1};  // DAT_1035C0E8
    ghost->sightBankingSet(&dir, &up);
    ai.OBJ_PosSetCut(ghost, &pos);
    ghost->controlRenderSet(true);     // vt+0x74(1)
    ai.OBJ_ControlApplySet(ghost, 1);  // vt+0x6C(1)
    ghostRef_ = ai.OBJ_ObjRefGet(ghost);
    OBJ* trailModel = templateObject(m_JammerTeleport_PuppetSFXTemplate);
    if (!trailModel) return;
    OBJ* trail = ai.OBJ_Duplicate(trailModel);
    OBJ* flashModel = templateObject(m_JammerTeleport_SFXTemplate);
    OBJ* flash = flashModel ? ai.OBJ_Duplicate(flashModel) : nullptr;

    if (!trail || !flash) return;  // [I] (the DLL goes on with them)
    if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(trail)) fx->canBeDestroyedSet(false, false);
    Gear::Mat4 ghostMatrix;
    ghost->matrixGetM44(&ghostMatrix);  // vt+0x3C
    const Gear::Mat4 offset = hipsOffset();
    trail->matrixSetM44(&ghostMatrix);  // vt+0x40
    flash->matrixSetM44(&ghostMatrix);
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
        if (OBJ* ghost = ai.SCR_ObjRefResolve(ghostRef_)) {
            ghost->controlRenderSet(false);
            ai.OBJ_ControlApplySet(ghost, 0);
            ai.OBJ_DestroyRequest(ghost);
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
    Gear::Mat4 matrix;
    puppet_->object->matrixGetM44(&matrix);
    puppet_->effectSpawn(m_JammerTeleport_SFXTemplate, 0, &matrix, true);
}

void CharacterVFX::explodingDeath(f32 time) {
    // 0x102682B0: the Death channel (0x17) on for regions 0x7F for `time` (+0x320, its clock +0x31C
    // from 0, the update's); m_JammerExplodingDeath_SFXTemplate copied, shown and applied at the
    // Hips' world position (SKL_GlobalTranslationGet)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    deathShaderTime_ = time;
    deathShaderClock_ = 0.0f;
    puppet_->channelSet(kDeathChannel, true, kAllRegions);
    OBJ* model = templateObject(m_JammerExplodingDeath_SFXTemplate);
    OBJ* explosion = model ? ai.OBJ_Duplicate(model) : nullptr;
    if (!explosion) return;
    ai.OBJ_ControlRenderSet(explosion, 1);
    ai.OBJ_ControlApplySet(explosion, 1);
    Gear::Vec3 hips{};
    ai.SKL_GlobalTranslationGet(skeleton_, kHips, &hips);
    ai.OBJ_PosSetCut(explosion, &hips);
}

void CharacterVFX::deathShaderUpdate(f32 dt) {
    // 0x1026AC20's part: the Death channel's clock (+0x31C, −1 off); past +0x320, the channel off
    if (deathShaderClock_ < 0.0f) return;
    deathShaderClock_ = deathShaderClock_ + dt;
    if (deathShaderTime_ < deathShaderClock_) {
        deathShaderClock_ = -1.0f;
        puppet_->channelSet(kDeathChannel, false, kAllRegions);
    }
}

// rabbids::CharacterVFX's screamer parts (docs/gameplay/zombie_types.md 9.1, 9.2): his aura (and a
// screamer's spawns' for a while) and the scream's burst, both on Spine2.
namespace {
constexpr u32 kSpine2 = 0x1630ABF4;
}  // namespace

void CharacterVFX::screamerAuraStart() {
    // 0x10269D50
    if (!screamerAuraFx_ && puppet_)
        screamerAuraFx_ = puppet_->effectSpawn(m_Screamer_SFXTemplate, kSpine2, nullptr, false);
}

void CharacterVFX::screamerAuraStop() {
    // 0x10269D90
    if (screamerAuraFx_) Puppet::effectDestroy(screamerAuraFx_);  // 0x10272820
    screamerAuraFx_ = nullptr;
}

void CharacterVFX::screamBurstStart() {
    // 0x10269CC0: not while the last one still lives
    if (screamBurstFx_ && g_AIFunctionTable->SCR_ObjRefResolve(screamBurstFx_)) return;
    if (puppet_) screamBurstFx_ = puppet_->effectSpawn(m_Screamer_ScreamSFXTemplate, kSpine2, nullptr, true);
}

void CharacterVFX::screamBurstStop() {
    // 0x10269D20
    if (screamBurstFx_) Puppet::effectDestroy(screamBurstFx_);
    screamBurstFx_ = nullptr;
}

// File level, as the decay's own file had it: contract(off) from here to the end of this file. This part is last so
// that the pragma reaches nothing else (the old decay file was the only one of the five built that way).
#pragma clang fp contract(off)
namespace {
// The three rows of a frame into the rotation of a matrix (its translation and last column stay)
void rotationSet(Gear::Mat4& matrix, const Gear::Vec3 rows[3]) {
    for (int i = 0; i < 3; ++i) {
        matrix.m[i * 4] = rows[i].x;
        matrix.m[i * 4 + 1] = rows[i].y;
        matrix.m[i * 4 + 2] = rows[i].z;
    }
}
}  // namespace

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
    puppet_->channelSet(kSuperLookChannel, false, kEyeRegions);
    Puppet::effectDestroy(superBodyFx_);
    super_ = false;
    Puppet::effectDestroy(spitterBodyFx_);
    spitter_ = false;
    Puppet::effectDestroy(screamerAuraFx_);
    Puppet::effectDestroy(screamBurstFx_);
    curtainClear();
    puppet_->channelSet(kBurningChannel, false, kAllRegions);
    puppet_->channelSet(kElectrifiedChannel, false, kAllRegions);
    puppet_->channelSet(kPutrefactionChannel, true, kAllRegions);
    puppet_->channelFloatSet(kPutrefactionChannel, kLayerClockParam, 0);

    decayFirstUpdate_ = true;
    decayHidden_ = false;
    const auto& ai = *g_AIFunctionTable;
    if (skeleton_) {
        Gear::Mat4 matrix;
        ai.SKL_GlobalGet(skeleton_, i64(u64(m_BoneId_Default)), &matrix);

        // The frame's sight: the bone's matrix row 1 (offset 4) when its Z is the smaller of row 1's and row 0's,
        // else row 0 (offset 0)
        const int axis = std::fabs(matrix.m[6]) < std::fabs(matrix.m[2]) ? 4 : 0;
        Gear::Vec3 rows[3];
        frameRows({matrix.m[axis], matrix.m[axis + 1], matrix.m[axis + 2]}, {0, 0, 1}, rows);
        rotationSet(matrix, rows);
        decayFx_ = puppet_->effectSpawn(decayTemplate_, 0, &matrix, false);
        if (decayFx_) decayAlign();
    }

    rainFxClear();  // 0x10266250: use the existing cleanup, no weather change
}

void CharacterVFX::decayAlign() {
    // 0x1026AE00: follow Hips, Z opposite the ragdoll's contact normal, Y
    // from the puppet sight. The normal is the entity's vt+0x80 report +0x6C.
    if (!decayFx_ || !puppet_ || !skeleton_ || !g_physics_Interface) return;
    const auto& ai = *g_AIFunctionTable;
    OBJ* decayObject = ai.SCR_ObjRefResolve(decayFx_);
    if (!decayObject) return;
    MDF* motion = ai.OBJ_MDFGet(puppet_->object, kMotion, 1);
    auto* entity = motion ? g_physics_Interface->entityGet(motion) : nullptr;
    if (!entity) return;
    Gear::Vec3 normal, position;
    entity->contactNormalGet(&normal);
    normal = {-normal.x, -normal.y, -normal.z};
    ai.SKL_GlobalTranslationGet(skeleton_, kHips, &position);
    Gear::Mat4 matrix = Gear::Mat4::identity();
    if ((normal.x * normal.x + normal.y * normal.y) + normal.z * normal.z >= 1e-7f) {
        Gear::Vec3 rows[3];
        frameZY(normal, puppet_->object->sightGet(), rows);
        rotationSet(matrix, rows);
    }

    matrix.m[12] = position.x;
    matrix.m[13] = position.y;
    matrix.m[14] = position.z;
    decayObject->matrixSetM44(&matrix);  // OBJ_MatrixSetM44 (1108), the object's vt+0x40
}

void CharacterVFX::decayUpdate() {
    // 0x102661A0: skip the first opacity read's decision. These are the
    // authored material animation outputs, not a replacement CPU fade.
    decayAlign();
    if (!decaying_) return;
    const f32 opacity = puppet_->channelFloatGet(kPutrefactionChannel, kLayerOpacityParam);
    if (decayFirstUpdate_)
        decayFirstUpdate_ = false;
    else if (opacity == 1.0f) {
        puppet_->channelSet(0, false, kAllRegions);
        decayHidden_ = true;
    }

    if (decayHidden_ && puppet_->channelFloatGet(kPutrefactionChannel, kLayerThresholdParam) == 1.0f) decayStop();
}

void CharacterVFX::decayStop() {
    // 0x10266160 -> 0x102697F0: release stuck bolts even if no decay was active.
    const auto& ai = *g_AIFunctionTable;
    for (const StuckProjectile& stuck : stuckProjectiles_) {
        if (table_ && ai.TBL_LinkExists(table_, stuck.link)) ai.TBL_LinkDestroy(table_, stuck.link);
        if (OBJ* bolt = ai.SCR_ObjRefResolve(stuck.object)) ai.OBJ_DestroyRequest(bolt);
    }

    stuckProjectiles_.clear();
    if (decaying_) {
        decaying_ = false;
        hook("decay end 0x10266160");
        Puppet::effectDestroy(decayFx_);
        enabled_ = false;
    }
}

}  // namespace Rabbids
