#include "Rabbids/Effects/sfx_manager.h"

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Effects/gore_log.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Effects/sfx_particule_auto_destroy.h"
#include "Rabbids/Audio/Sound/sound_manager.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

SFXManager::SFXManager(const reflx::View& values) {
    const Tuning t(values, kClassName);
    destroyAfterMaxDisplay_ = t.b("m_DecalImpact_DestroyAfterMaxDisplay");
    maximumDisplay_ = t.i("m_DecalImpact_MaximumDisplay");
    m_GenericSFX = tableRead(values.structField("m_GenericSFX"));
    m_PistolSFX = tableRead(values.structField("m_PistolSFX"));
    m_ShotgunSFX = tableRead(values.structField("m_ShotgunSFX"));
    m_MeleeSFX = tableRead(values.structField("m_MeleeSFX"));
    m_FootSFX = tableRead(values.structField("m_FootSFX"));
    m_ImpactOptimized = tableRead(values.structField("m_ImpactOptimized"));
    for (size_t i = 0, n = values.arraySize("m_SFXTemplates"); i < n; i++) {
        const Tuning e(values.element("m_SFXTemplates", i), "rabbids::SFXManager::SFXTemplate");
        m_SFXTemplates.push_back({e.i("m_SFXType"), e.key("m_SFXObject")});
    }
}

u32 SFXManager::templateGet(i32 type) const {
    // 0x1028E7A0
    for (const Template& t : m_SFXTemplates)
        if (t.type == type) return t.object;
    return 0;
}

SFXManager::~SFXManager() {
    if (AIManager* m = AIManager::instance(); m && m->sfx() == this) m->sfxSet(nullptr);
}

SFXManager::WeaponSFX SFXManager::tableRead(const reflx::View& table) {
    WeaponSFX w;
    for (size_t i = 0; i < w.byMat.size(); i++) w.byMat[i] = table.keyElement("m_SfxByMat", i).value_or(0);
    w.byDefault = table.keyField("m_SfxDefault").value_or(0);
    return w;
}

void SFXManager::init() {
    // 0x1028ED80 (no null check)
    if (AIManager* m = AIManager::instance()) m->sfxSet(this);
}

SFXManager* SFXManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->sfx() : nullptr;
}

void SFXManager::managerReset() {
    // 0x1028E7F0
    count_ = 0;
    list_.clear();
    sounds_.init(object);                       // 0x10039B30
    fadeList_ = SoundInstanceList{{-1}, -1};  // 0x10039B10
    fadeStart_ = 0;

    // The universe's game flow (DAT_10379E8C +0x10CC): its +0xD8 clear and its load's mode (+0xDC) none of
    // 1 (continue), 2 (rebirth), 4 (a reload before dying): black at once
    if (const GameFlow* flow = GameFlow::instance())
        if (!flow->loadFlagD8() && flow->mode() != 2 && flow->mode() != 4 && flow->mode() != 1) fade({2, 0.0f, 0, -1});

    // The pistol's and the shotgun's materials without a loaded template take the generic table's
    // (the reference and its +4)
    auto loaded = [](u32 key) { return key != 0 && g_ai_EngineInterface->objectGet(key) != nullptr; };
    for (size_t i = 0; i < 44; i++) {
        if (!loaded(m_PistolSFX.byMat[i])) m_PistolSFX.byMat[i] = m_GenericSFX.byMat[i];
        if (!loaded(m_ShotgunSFX.byMat[i])) m_ShotgunSFX.byMat[i] = m_GenericSFX.byMat[i];
    }
}

void SFXManager::fade(const FadeParams& p) {
    // 0x1028E960
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (p.way == 0) {
        if (fadeStart_ <= 0.0f) return;
        if (ai.TIME_Elapsed(fadeStart_, fade_.duration) != 0) return;
        fadeStart_ = 0;
        return;
    }

    fade_ = p;
    fadeStart_ = ai.TIME_Get();

    // The worlds' render-parameter blocks (class 0x28) of ID 10 (black) or 11 (white), in every world
    i64 id = -1;
    if (p.color == 0)
        id = 10;
    else if (p.color == 1)
        id = 11;
    for (i64 w = 0; id >= 0 && w < ai.WOR_CountGet(); ++w)
        for (i64 i = 0; MDF* m = ai.WOR_MDFGetByIndex(w, 0x28, i); ++i) {
            if (ai.MDF_IDGet(m) != id) continue;
            if (p.way == 1) {
                ai.MDF_Setf(m, 0x68, 0, p.duration);
            } else {
                ai.MDF_Setf(m, 0x67, 0, p.duration);
                if (p.duration == 0.0f) ai.MDF_Setf(m, 0x68, 0, 0.5f);
            }

            ai.MDF_ControlApplySet(m, p.way == 2 ? 1 : 0);
        }

    // The sound
    if (p.smx != -1) {
        sounds_.play(fadeList_, p.smx, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // 0x10039F00
        return;
    }

    if (p.way == 2 && p.duration > 0.0f) {
        if (MDF* kit = ai.OBJ_MDFGet(object, 0x16, 0)) fadeOutInstance_ = ai.SND_InstanceRqPlay(kit, 0);
        return;
    }

    if (p.way != 1) return;
    if (ai.SND_InstanceIsPlaying(fadeOutInstance_) != 0) {
        ai.SND_InstanceStop(fadeOutInstance_);
        return;
    }

    sounds_.play(fadeList_, 1, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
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
    if (material < 0 || 44 <= material) return 0;
    auto loaded = [](u32 key) { return key != 0 && g_ai_EngineInterface->objectGet(key) != nullptr; };
    if (loaded(table.byMat[size_t(material)])) return table.byMat[size_t(material)];
    if (loaded(table.byDefault)) return table.byDefault;

    return loaded(m_GenericSFX.byDefault) ? m_GenericSFX.byDefault : 0;
}

void SFXManager::impact(OBJ* object, core::Vec3 position, core::Vec3 normal, i32 material, i32 weaponType) {
    // 0x1028E1F0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (object && (ai.OBJ_CustomBitsGet(object) & 0x40000000)) return;
    const WeaponSFX* table = &m_GenericSFX;
    bool melee = false;

    switch (weaponType) {
        case 1:
        case 0xD:
        case 0xE:
        case 0x11:
        case 0x12:
            table = &m_PistolSFX;
            break;
        case 2:
        case 0xF:
        case 0x10:
            table = &m_ShotgunSFX;
            break;
        case 4:
            table = &m_PistolSFX;
            break;
        case 6:
        case 8:
        case 0x15:
        case 0x16:
            table = &m_MeleeSFX;
            melee = true;
            break;
        case 9:
            table = &m_FootSFX;
            break;
        case 0xA:
        case 0xB:
        case 0xC:
        case 0x13:
        case 0x14:
            table = &m_ImpactOptimized;
            break;
        default:
            break;
    }

    const u32 key = lookup(*table, material);
    OBJ* t = key ? g_ai_EngineInterface->objectGet(key) : nullptr;
    OBJ* soundObject = nullptr;
    GoreEvent e;  // (tools: the impact recorded for ZOMBI --headless --gore)

    e.kind = GoreEvent::kImpact;
    e.position = position;
    e.axisZ = normal;
    e.material = material;
    e.weaponType = weaponType;
    if (!t) {
        if (!melee) {
            e.count = count_;
            goreLogAdd(e);
            return;
        }

        soundObject = this->object;  // +0x1C: the manager's own object
    } else if (weaponType == 4 || weaponType == 9 || (0x24 < material && material < 0x29)) {
        t->posSet(&position);  // vt+0x1C
        soundObject = t;
    } else {
        soundObject = spawn(t, position, normal);
    }

    e.object = soundObject;
    e.templateKey = key;
    e.count = count_;
    goreLogAdd(e);

    // 0x102A4F10 on the AI manager's +0x40 (no null check)
    if (SoundManager* s = AIManager::instance() ? AIManager::instance()->sound() : nullptr)
        s->impactSoundPlay(material, soundObject, weaponType);
}

OBJ* SFXManager::spawn(OBJ* model, core::Vec3 position, core::Vec3 normal) {
    // 0x1028E430
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* o = ai.OBJ_DuplicatePosSet(model, &position);
    const core::Vec3 sight = model->sightGet();  // the template's (vt+0x2C)

    ai.OBJ_BankingSet(o, &normal, &sight);
    ai.OBJ_ControlRenderSet(o, 1);
    ai.OBJ_ControlApplySet(o, 1);
    cap(ai.OBJ_ObjRefGet(o));

    return o;
}

void SFXManager::cap(OBJRef* ref) {
    // 0x1028ECC0
    count_++;
    list_.push_back(ref);
    if (maximumDisplay_ <= count_) {
        if (OBJRef* first = list_.front()) {
            if (OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(first)) {
                if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(o)) {
                    fx->retiredSet();
                    GoreEvent e;  // (tools)
                    e.kind = GoreEvent::kRetire;
                    e.object = o;
                    e.count = count_;
                    goreLogAdd(e);
                }
            }
        }

        list_.erase(list_.begin());
    }
}

}  // namespace rabbids
