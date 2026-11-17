#include "Rabbids/Effects/SFXManager.h"

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Reflection/Reflection.h"

// The SFX manager and the material animation helpers of the gamecode.
// SFXManager is the AI manager's +0x4C: the impacts' effects on the environment (a template by weapon type and game
// material, copied at the hit, with the cap on the decals) and the screen's fades to and from black or white.
// SFX_MaterialSetup switches the layers of its object's materials on or off every frame. matAnimGroupApply and its
// siblings are the DLL's unnamed helpers that drive the material animation instances of an object's visuals by group
// (rain, blood, putrefaction...).
//
// Was: sfx_manager.cpp, sfx_material_setup.cpp, MatAnimGroup.cpp.
// Specified by: docs/gameplay/gore.md 6.2 and 7.1, docs/formats/postprocess.md (Timed cross-fades),
// docs/formats/material.md (Material animation instances).

namespace Rabbids {

namespace {

// The weapon types the impact's table is chosen by (0x1028E1F0; docs/gameplay/gore.md 6.2). Only the crossbow (4), the
// bat (6) and the boots' push (9) are named by the docs; the others are named by the table they select [I]
// (docs/deviations.md T358).
constexpr i32 kPistolWeaponType1 = 1;
constexpr i32 kPistolWeaponType0D = 0xD;
constexpr i32 kPistolWeaponType0E = 0xE;
constexpr i32 kPistolWeaponType11 = 0x11;
constexpr i32 kPistolWeaponType12 = 0x12;
constexpr i32 kShotgunWeaponType2 = 2;
constexpr i32 kShotgunWeaponType0F = 0xF;
constexpr i32 kShotgunWeaponType10 = 0x10;
constexpr i32 kWeaponTypeCrossbow = 4;  // m_PistolSFX's table; its template is moved there, not copied
constexpr i32 kWeaponTypeBat = 6;
constexpr i32 kMeleeWeaponType8 = 8;
constexpr i32 kMeleeWeaponType15 = 0x15;
constexpr i32 kMeleeWeaponType16 = 0x16;
constexpr i32 kWeaponTypeBoots = 9;  // m_FootSFX's table; its template is moved there, not copied
constexpr i32 kOptimizedWeaponType0A = 0xA;
constexpr i32 kOptimizedWeaponType0B = 0xB;
constexpr i32 kOptimizedWeaponType0C = 0xC;
constexpr i32 kOptimizedWeaponType13 = 0x13;
constexpr i32 kOptimizedWeaponType14 = 0x14;

// Game materials 37..40 (0x25..0x28) also have their template moved to the impact (tested as 0x24 < material < 0x29)
constexpr i32 kMovedMaterialAbove = 0x24;
constexpr i32 kMovedMaterialBelow = 0x29;

// An object with this custom bit takes no impact (0x1028E1F0)
constexpr i64 kObjectNoImpactBit = 0x40000000;

// The game flow's load modes (+0xDC) that do not make the manager's reset go black (0x1028E7F0)
constexpr i32 kLoadModeContinue = 1;
constexpr i32 kLoadModeRebirth = 2;
constexpr i32 kLoadModeReloadBeforeDying = 4;

// The fade (0x1028E960): the ways and colours of FadeParams, the worlds' render-parameter blocks and their parameters
constexpr i32 kFadeWayNone = 0;
constexpr i32 kFadeWayFromColor = 1;
constexpr i32 kFadeWayToColor = 2;
constexpr i32 kFadeColorBlack = 0;
constexpr i32 kFadeColorWhite = 1;
constexpr i64 kRenderParametersClass = 0x28;     // the worlds' render-parameter blocks (WOR_MDFGetByIndex's class)
constexpr i64 kRenderParametersBlackId = 10;     // their ID for the fade to or from black
constexpr i64 kRenderParametersWhiteId = 11;     // their ID for the fade to or from white
constexpr i64 kParamFadeIn = 0x67;               // MDF_Setf: the block's fade in (way 2)
constexpr i64 kParamFadeOut = 0x68;              // MDF_Setf: the block's fade out (way 1)
constexpr f32 kDefaultFadeOutDuration = 0.5f;    // the fade out set with a fade in that has no duration
constexpr i64 kSoundKitClass = 0x16;             // OBJ_MDFGet's class of a sound kit
constexpr i32 kFadeOutSoundItem = 0;             // Map_FadeOut_Standard_2S.smx
constexpr i32 kFadeInSoundItem = 1;              // Map_FadeIn_Standard_2S.smx
constexpr i64 kSoundPlayAllFlags = 0xFFFFFFFFu;  // the helper's plays: every flag bit (SND_Play's)

// The material animation helpers: OBJ_MDFGet's classes and the MATANIM_* parameters
constexpr i64 kVisualClass = 3;           // OBJ_MDFGet's visual class
constexpr i64 kTableClass = 7;            // ... and the table's
constexpr i64 kLayerActive = 0x10000001;  // MATANIM_SetInt's parameter that switches a layer
constexpr i64 kLayerCount = 0x10000002;   // MATANIM_GetInt's parameter that gives an instance's layer count

}  // namespace

SFXManager::SFXManager(const reflx::View& values) {
    const Tuning tuning(values, kClassName);
    destroyAfterMaxDisplay_ = tuning.readBool("m_DecalImpact_DestroyAfterMaxDisplay");
    maximumDisplay_ = tuning.readInt("m_DecalImpact_MaximumDisplay");
    m_GenericSFX = tableRead(values.structField("m_GenericSFX"));
    m_PistolSFX = tableRead(values.structField("m_PistolSFX"));
    m_ShotgunSFX = tableRead(values.structField("m_ShotgunSFX"));
    m_MeleeSFX = tableRead(values.structField("m_MeleeSFX"));
    m_FootSFX = tableRead(values.structField("m_FootSFX"));
    m_ImpactOptimized = tableRead(values.structField("m_ImpactOptimized"));

    for (size_t i = 0, n = values.arraySize("m_SFXTemplates"); i < n; i++) {
        const Tuning entry(values.element("m_SFXTemplates", i), "rabbids::SFXManager::SFXTemplate");
        m_SFXTemplates.push_back({entry.readInt("m_SFXType"), entry.readKey("m_SFXObject")});
    }
}

u32 SFXManager::templateGet(i32 type) const {
    // 0x1028E7A0
    for (const Template& entry : m_SFXTemplates)
        if (entry.type == type) return entry.object;

    return 0;
}

SFXManager::~SFXManager() {
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->sfx() == this) aiManager->sfxSet(nullptr);
}

SFXManager::WeaponSFX SFXManager::tableRead(const reflx::View& table) {
    WeaponSFX weaponSfx;
    for (size_t i = 0; i < weaponSfx.byMat.size(); i++)
        weaponSfx.byMat[i] = table.keyElement("m_SfxByMat", i).value_or(0);

    weaponSfx.byDefault = table.keyField("m_SfxDefault").value_or(0);
    return weaponSfx;
}

void SFXManager::init() {
    // 0x1028ED80 (no null check)
    if (AIManager* aiManager = AIManager::instance()) aiManager->sfxSet(this);
}

SFXManager* SFXManager::instance() {
    const AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->sfx() : nullptr;
}

void SFXManager::managerReset() {
    // 0x1028E7F0
    count_ = 0;
    list_.clear();
    sounds_.init(object);                     // 0x10039B30
    fadeList_ = SoundInstanceList{{-1}, -1};  // 0x10039B10
    fadeStart_ = 0;

    // The universe's game flow (DAT_10379E8C +0x10CC): its +0xD8 clear and its load's mode (+0xDC) none of
    // 1 (continue), 2 (rebirth), 4 (a reload before dying): black at once
    if (const GameFlow* flow = GameFlow::instance())
        if (!flow->loadFlagD8() && flow->mode() != kLoadModeRebirth && flow->mode() != kLoadModeReloadBeforeDying &&
            flow->mode() != kLoadModeContinue)
            fade({kFadeWayToColor, 0.0f, kFadeColorBlack, -1});

    // The pistol's and the shotgun's materials without a loaded template take the generic table's
    // (the reference and its +4)
    auto loaded = [](u32 key) { return key != 0 && g_ai_EngineInterface->objectGet(key) != nullptr; };
    for (size_t i = 0; i < size_t(kMaterialCount); i++) {
        if (!loaded(m_PistolSFX.byMat[i])) m_PistolSFX.byMat[i] = m_GenericSFX.byMat[i];
        if (!loaded(m_ShotgunSFX.byMat[i])) m_ShotgunSFX.byMat[i] = m_GenericSFX.byMat[i];
    }
}

void SFXManager::fade(const FadeParams& params) {
    // 0x1028E960
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (params.way == kFadeWayNone) {
        if (fadeStart_ <= 0.0f) return;
        if (ai.TIME_Elapsed(fadeStart_, fade_.duration) != 0) return;
        fadeStart_ = 0;
        return;
    }

    fade_ = params;
    fadeStart_ = ai.TIME_Get();

    // The worlds' render-parameter blocks (class 0x28) of ID 10 (black) or 11 (white), in every world
    i64 blockId = -1;
    if (params.color == kFadeColorBlack)
        blockId = kRenderParametersBlackId;
    else if (params.color == kFadeColorWhite)
        blockId = kRenderParametersWhiteId;

    for (i64 world = 0; blockId >= 0 && world < ai.WOR_CountGet(); ++world) {
        for (i64 index = 0; MDF* block = ai.WOR_MDFGetByIndex(world, kRenderParametersClass, index); ++index) {
            if (ai.MDF_IDGet(block) != blockId) continue;
            if (params.way == kFadeWayFromColor) {
                ai.MDF_Setf(block, kParamFadeOut, 0, params.duration);
            } else {
                ai.MDF_Setf(block, kParamFadeIn, 0, params.duration);
                if (params.duration == 0.0f) ai.MDF_Setf(block, kParamFadeOut, 0, kDefaultFadeOutDuration);
            }

            ai.MDF_ControlApplySet(block, params.way == kFadeWayToColor ? 1 : 0);
        }
    }

    // The sound
    if (params.smx != -1) {
        sounds_.play(fadeList_, params.smx, object, 0, false, kSoundPlayAllFlags, -1, -1, 0);  // 0x10039F00
        return;
    }

    if (params.way == kFadeWayToColor && params.duration > 0.0f) {
        if (MDF* kit = ai.OBJ_MDFGet(object, kSoundKitClass, 0))
            fadeOutInstance_ = ai.SND_InstanceRqPlay(kit, kFadeOutSoundItem);

        return;
    }

    if (params.way != kFadeWayFromColor) return;
    if (ai.SND_InstanceIsPlaying(fadeOutInstance_) != 0) {
        ai.SND_InstanceStop(fadeOutInstance_);
        return;
    }

    sounds_.play(fadeList_, kFadeInSoundItem, object, 0, false, kSoundPlayAllFlags, -1, -1, 0);
}

void SFXManager::fadeCheck() {
    // 0x1028EC70
    if (fadeStart_ > 0.0f && g_AIFunctionTable->TIME_Elapsed(fadeStart_, fade_.duration) == 0) fadeStart_ = 0;
}

bool SFXManager::fadeOver() const {
    // (0x1014E160's reads of +0x94C and +0x940)
    return !(fadeStart_ > 0.0f) || g_AIFunctionTable->TIME_Elapsed(fadeStart_, fade_.duration) != 0;
}

u32 SFXManager::lookup(const WeaponSFX& table, i32 material) const {
    // 0x1028E610
    if (material < 0 || kMaterialCount <= material) return 0;
    auto loaded = [](u32 key) { return key != 0 && g_ai_EngineInterface->objectGet(key) != nullptr; };
    if (loaded(table.byMat[size_t(material)])) return table.byMat[size_t(material)];
    if (loaded(table.byDefault)) return table.byDefault;

    return loaded(m_GenericSFX.byDefault) ? m_GenericSFX.byDefault : 0;
}

void SFXManager::impact(OBJ* object, Gear::Vec3 position, Gear::Vec3 normal, i32 material, i32 weaponType) {
    // 0x1028E1F0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (object && (ai.OBJ_CustomBitsGet(object) & kObjectNoImpactBit)) return;
    const WeaponSFX* table = &m_GenericSFX;
    bool melee = false;

    switch (weaponType) {
        case kPistolWeaponType1:
        case kPistolWeaponType0D:
        case kPistolWeaponType0E:
        case kPistolWeaponType11:
        case kPistolWeaponType12:
            table = &m_PistolSFX;
            break;
        case kShotgunWeaponType2:
        case kShotgunWeaponType0F:
        case kShotgunWeaponType10:
            table = &m_ShotgunSFX;
            break;
        case kWeaponTypeCrossbow:
            table = &m_PistolSFX;
            break;
        case kWeaponTypeBat:
        case kMeleeWeaponType8:
        case kMeleeWeaponType15:
        case kMeleeWeaponType16:
            table = &m_MeleeSFX;
            melee = true;
            break;
        case kWeaponTypeBoots:
            table = &m_FootSFX;
            break;
        case kOptimizedWeaponType0A:
        case kOptimizedWeaponType0B:
        case kOptimizedWeaponType0C:
        case kOptimizedWeaponType13:
        case kOptimizedWeaponType14:
            table = &m_ImpactOptimized;
            break;
        default:
            break;
    }

    const u32 key = lookup(*table, material);
    OBJ* templateObject = key ? g_ai_EngineInterface->objectGet(key) : nullptr;
    OBJ* soundObject = nullptr;
    GoreEvent event;  // (tools: the impact recorded for ZOMBI --headless --gore)

    event.kind = GoreEvent::kImpact;
    event.position = position;
    event.axisZ = normal;
    event.material = material;
    event.weaponType = weaponType;
    if (!templateObject) {
        if (!melee) {
            event.count = count_;
            goreLogAdd(event);
            return;
        }

        soundObject = this->object;  // +0x1C: the manager's own object
    } else if (weaponType == kWeaponTypeCrossbow || weaponType == kWeaponTypeBoots ||
               (kMovedMaterialAbove < material && material < kMovedMaterialBelow)) {
        templateObject->posSet(&position);  // vt+0x1C
        soundObject = templateObject;
    } else {
        soundObject = spawn(templateObject, position, normal);
    }

    event.object = soundObject;
    event.templateKey = key;
    event.count = count_;
    goreLogAdd(event);

    // 0x102A4F10 on the AI manager's +0x40 (no null check)
    if (SoundManager* soundManager = AIManager::instance() ? AIManager::instance()->sound() : nullptr)
        soundManager->impactSoundPlay(material, soundObject, weaponType);
}

OBJ* SFXManager::spawn(OBJ* model, Gear::Vec3 position, Gear::Vec3 normal) {
    // 0x1028E430
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* copy = ai.OBJ_DuplicatePosSet(model, &position);
    const Gear::Vec3 sight = model->sightGet();  // the template's (vt+0x2C)

    ai.OBJ_BankingSet(copy, &normal, &sight);
    ai.OBJ_ControlRenderSet(copy, 1);
    ai.OBJ_ControlApplySet(copy, 1);
    cap(ai.OBJ_ObjRefGet(copy));

    return copy;
}

void SFXManager::cap(OBJRef* ref) {
    // 0x1028ECC0
    count_++;
    list_.push_back(ref);
    if (maximumDisplay_ <= count_) {
        if (OBJRef* oldest = list_.front()) {
            if (OBJ* oldestObject = g_AIFunctionTable->SCR_ObjRefResolve(oldest)) {
                if (SFX_ParticuleAutoDestroy* effect = instanceOf<SFX_ParticuleAutoDestroy>(oldestObject)) {
                    effect->retiredSet();
                    GoreEvent event;  // (tools)
                    event.kind = GoreEvent::kRetire;
                    event.object = oldestObject;
                    event.count = count_;
                    goreLogAdd(event);
                }
            }
        }

        list_.erase(list_.begin());
    }
}

SFX_MaterialSetup::SFX_MaterialSetup(const reflx::View& values) {
    m_GetVisualFromTBL = values.boolField("m_GetVisualFromTBL").value_or(false);
    m_BoneHavingVisualInTBL = values.i32Field("m_BoneHavingVisualInTBL").value_or(0);
    m_BoneChannelId = values.i32Field("m_BoneChannelId").value_or(0);

    for (size_t v = 0, nv = values.arraySize("m_Visual"); v < nv; v++) {
        const reflx::View visual = values.element("m_Visual", v);
        std::vector<std::vector<u8>> levels;
        for (size_t l = 0, nl = visual.arraySize("m_Level"); l < nl; l++) {
            const reflx::View level = visual.element("m_Level", l);
            std::vector<u8> subs;
            for (size_t s = 0, ns = level.arraySize("m_Sub"); s < ns; s++)
                subs.push_back(level.byteElement("m_Sub", s).value_or(0));

            levels.push_back(std::move(subs));
        }

        m_Visual.push_back(std::move(levels));
    }
}

void SFX_MaterialSetup::update(f32) {
    // 0x1011ECE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* target = object;
    if (m_GetVisualFromTBL) {
        // The object linked to the bone of the table
        MDF* table = ai.OBJ_MDFGet(object, kTableClass, 0);
        if (!table) return;
        target = ai.TBL_ObjGetById(table, m_BoneHavingVisualInTBL, m_BoneChannelId);
    }

    if (!target) return;

    for (size_t v = 0; v < m_Visual.size(); v++) {
        MDF* visual = ai.OBJ_MDFGet(target, kVisualClass, i64(v));
        if (!visual) return;
        for (size_t l = 0; l < m_Visual[v].size(); l++) {
            // The instance of the `.mat` entry (made on the first call), its layers on or off
            const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, i64(l));
            const std::vector<u8>& subs = m_Visual[v][l];
            for (size_t layer = 0; layer < subs.size(); layer++)
                ai.MATANIM_SetInt(instance, i32(layer), kLayerActive, subs[layer]);
        }
    }
}

i32 matAnimGroupApply(OBJ* object, i64 index, i64 group, const std::vector<MatAnimCall>& calls, bool first) {
    // 0x1005C470
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 matched = 0;
    i64 visualIndex = index < 0 ? 0 : index;
    MDF* visual = ai.OBJ_MDFGet(object, kVisualClass, visualIndex);
    bool stop = false;
    while (visual) {
        const i64 subs = ai.MAT_SubCountGet(ai.VIS_MaterialGet(visual));
        for (i64 sub = 0; sub < subs; sub++) {
            const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, sub);
            const i64 levels = ai.MATANIM_GetInt(instance, 0, kLayerCount);  // (-1 without an instance: none)
            for (i64 level = 0; !stop && level < levels; level++) {
                if (ai.MATANIM_CustomBitsGet(visual, sub, level) != group) continue;
                for (const MatAnimCall& call : calls) call(instance, level);  // the list's vt+4, 0x1005CC60
                matched++;
                if (first) stop = true;
            }

            if (stop) break;
        }

        if (index >= 0) break;  // one visual
        visual = ai.OBJ_MDFGet(object, kVisualClass, ++visualIndex);
        if (stop) break;
    }

    return matched;
}

i32 matAnimGroupEnable(OBJ* object, i64 index, i64 group, bool on, bool first) {
    // 0x10010E20: 0x1005C470's walk with the switch in place of the calls
    return matAnimGroupApply(object, index, group, {matAnimSetIntCall(kLayerActive, on ? 1 : 0)}, first);
}

MatAnimCall matAnimSetIntCall(i64 param, i32 value) {
    // 0x1005CC30: the level as 32-bit, as the DLL pushes it
    return [param, value](i64 instance, i64 level) {
        g_AIFunctionTable->MATANIM_SetInt(instance, i32(level), param, value);
    };
}

MatAnimCall matAnimSetFloatCall(i64 param, f32 value) {
    // 0x1005CBF0
    return
        [param, value](i64 instance, i64 level) { g_AIFunctionTable->MATANIM_SetFloat(instance, level, param, value); };
}

}  // namespace Rabbids
