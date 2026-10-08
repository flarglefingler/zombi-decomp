#include "rabbids/vfx/sfx_manager.h"

#include "rabbids/managers/ai_manager.h"
#include "rabbids/class_registration.h"
#include "rabbids/vfx/gore_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/vfx/sfx_particule_auto_destroy.h"
#include "rabbids/sound/sound_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

SFXManager::SFXManager(const reflx::View& values) {
    const Tuning t(values, kClassName);
    destroyAfterMaxDisplay_ = t.b("m_DecalImpact_DestroyAfterMaxDisplay");
    maximumDisplay_ = t.i("m_DecalImpact_MaximumDisplay");
    generic_ = tableRead(values.structField("m_GenericSFX"));
    pistol_ = tableRead(values.structField("m_PistolSFX"));
    shotgun_ = tableRead(values.structField("m_ShotgunSFX"));
    melee_ = tableRead(values.structField("m_MeleeSFX"));
    foot_ = tableRead(values.structField("m_FootSFX"));
    optimized_ = tableRead(values.structField("m_ImpactOptimized"));
    for (size_t i = 0, n = values.arraySize("m_SFXTemplates"); i < n; i++) {
        const Tuning e(values.element("m_SFXTemplates", i), "rabbids::SFXManager::SFXTemplate");
        templates_.push_back({e.i("m_SFXType"), e.key("m_SFXObject")});
    }
}

u32 SFXManager::templateGet(i32 type) const {
    // 0x1028E7A0
    for (const Template& t : templates_)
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

void SFXManager::zd_Init() {
    // 0x1028ED80 (no null check)
    if (AIManager* m = AIManager::instance()) m->sfxSet(this);
    reset();
}

SFXManager* SFXManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->sfx() : nullptr;
}

void SFXManager::reset() {
    // 0x1028E7F0
    count_ = 0;
    list_.clear();
    // The pistol's and the shotgun's materials without a loaded template take the generic table's
    // (the reference and its +4)
    auto loaded = [](u32 key) { return key != 0 && g_ai_EngineInterface->zd_ObjectGet(key) != nullptr; };
    for (size_t i = 0; i < 44; i++) {
        if (!loaded(pistol_.byMat[i])) pistol_.byMat[i] = generic_.byMat[i];
        if (!loaded(shotgun_.byMat[i])) shotgun_.byMat[i] = generic_.byMat[i];
    }
}

u32 SFXManager::lookup(const WeaponSFX& table, i32 material) const {
    // 0x1028E610
    if (material < 0 || 44 <= material) return 0;
    auto loaded = [](u32 key) { return key != 0 && g_ai_EngineInterface->zd_ObjectGet(key) != nullptr; };
    if (loaded(table.byMat[size_t(material)])) return table.byMat[size_t(material)];
    if (loaded(table.byDefault)) return table.byDefault;
    return loaded(generic_.byDefault) ? generic_.byDefault : 0;
}

void SFXManager::impact(zd_OBJ* object, core::Vec3 position, core::Vec3 normal, i32 material, i32 weaponType) {
    // 0x1028E1F0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (object && (ai.OBJ_CustomBitsGet(object) & 0x40000000)) return;
    const WeaponSFX* table = &generic_;
    bool melee = false;
    switch (weaponType) {
        case 1: case 0xD: case 0xE: case 0x11: case 0x12: table = &pistol_; break;
        case 2: case 0xF: case 0x10: table = &shotgun_; break;
        case 4: table = &pistol_; break;
        case 6: case 8: case 0x15: case 0x16:
            table = &melee_;
            melee = true;
            break;
        case 9: table = &foot_; break;
        case 0xA: case 0xB: case 0xC: case 0x13: case 0x14: table = &optimized_; break;
        default: break;
    }
    const u32 key = lookup(*table, material);
    zd_OBJ* t = key ? g_ai_EngineInterface->zd_ObjectGet(key) : nullptr;
    zd_OBJ* soundObject = nullptr;
    zd_GoreEvent e;  // (tools: the impact recorded for zd_player --gore)
    e.kind = zd_GoreEvent::kImpact;
    e.position = position;
    e.axisZ = normal;
    e.material = material;
    e.weaponType = weaponType;
    if (!t) {
        if (!melee) {
            e.count = count_;
            zd_GoreLogAdd(e);
            return;
        }
        soundObject = this->object;  // +0x1C: the manager's own object
    } else if (weaponType == 4 || weaponType == 9 || (0x24 < material && material < 0x29)) {
        t->zd_PosSet(&position);  // vt+0x1C
        soundObject = t;
    } else {
        soundObject = spawn(t, position, normal);
    }
    e.object = soundObject;
    e.templateKey = key;
    e.count = count_;
    zd_GoreLogAdd(e);
    // 0x102A4F10 on the AI manager's +0x40 (no null check)
    if (SoundManager* s = AIManager::instance() ? AIManager::instance()->sound() : nullptr)
        s->impactSoundPlay(material, soundObject, weaponType);
}

zd_OBJ* SFXManager::spawn(zd_OBJ* model, core::Vec3 position, core::Vec3 normal) {
    // 0x1028E430
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* o = ai.OBJ_DuplicatePosSet(model, &position);
    const core::Vec3 sight = model->zd_SightGet();  // the template's (vt+0x2C)
    ai.OBJ_BankingSet(o, &normal, &sight);
    ai.OBJ_ControlRenderSet(o, 1);
    ai.OBJ_ControlApplySet(o, 1);
    cap(ai.OBJ_ObjRefGet(o));
    return o;
}

void SFXManager::cap(zd_OBJRef* ref) {
    // 0x1028ECC0
    count_++;
    list_.push_back(ref);
    if (maximumDisplay_ <= count_) {
        if (zd_OBJRef* first = list_.front()) {
            if (zd_OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(first)) {
                if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(o)) {
                    fx->retiredSet();
                    zd_GoreEvent e;  // (tools)
                    e.kind = zd_GoreEvent::kRetire;
                    e.object = o;
                    e.count = count_;
                    zd_GoreLogAdd(e);
                }
            }
        }
        list_.erase(list_.begin());
    }
}

}  // namespace rabbids
