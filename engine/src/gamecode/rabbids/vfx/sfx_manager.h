#pragma once

#include <array>
#include <vector>

#include "abi/ai_model.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::SFXManager (hash 0x5CDB4C07, size 0x998, registration 0x1028F060, constructor 0x1028DC20,
// vtable 0x10348BF8; Mng_SFX.obj in the kit world _kit_interne, the AI manager's +0x4C): the
// impacts' effects on the environment, by weapon type and game material, and the cap on their
// decals (docs/gameplay/gore.md 6.2; the [I]s: docs/deviations.md T43). Its update (vt+0x1C, and
// the AI manager's vt+0x4C) does nothing.
namespace rabbids {

class SFXManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SFXManager";

    // 0x1028DC20, the fields of 0x1028F060: m_DecalImpact_DestroyAfterMaxDisplay (+0x30),
    // m_DecalImpact_MaximumDisplay (+0x34) and the tables (rabbids::SFXManager::WeaponSFX, 0x168
    // bytes: m_SfxByMat, 44 template keys by game material, m_SfxDefault +0x160), and m_SFXTemplates
    // (+0x8A8, rabbids::SFXManager::SFXTemplate {m_SFXType, m_SFXObject}: the effects by type the
    // zombie puppet's signals ask for, 0x10086280)
    explicit SFXManager(const reflx::View& values);
    ~SFXManager() override;

    // vt+0x0C (0x1028ED80): the attach, the AI manager's +0x4C; then its vt+0x48 (0x1028E7F0), which
    // the AI manager's init runs (0x10284DB0): [I] here at the manager's own init, as the others'
    void zd_Init() override;

    // [I] Through the AI manager's +0x4C; null without one
    static SFXManager* instance();

    // 0x1028E1F0: an impact on the environment at `position` with the surface's normal and game
    // material, from a weapon of that type, on `object` (null: none; one with custom bit 0x40000000
    // takes none). The table by weapon type, its template for the material (0x1028E610); none: only
    // a melee weapon's sound, on the manager's own object; weapon types 4 and 9 and materials 37..40:
    // the template itself moved there (vt+0x1C); else a copy made there (0x1028E430). Then the
    // impact's sound (the sound manager's 0x102A4F10).
    void impact(zd_OBJ* object, core::Vec3 position, core::Vec3 normal, i32 material, i32 weaponType);

    // 0x1028E7A0: the template of that type (the first record of m_SFXTemplates with it, +0x8AC /
    // +0x8B0, 12 bytes each), 0 without one. [I] Its reference's load test is the key's resolution
    // (Puppet::effectSpawn)
    u32 templateGet(i32 type) const;

    // +0x30: an impact's decal (an effect with m_DestroyAfterLife 0) stays until the cap retires it
    // (rabbids::SFX_ParticuleAutoDestroy's decay)
    bool decalImpactDestroyAfterMaxDisplay() const { return destroyAfterMaxDisplay_; }

private:
    // rabbids::SFXManager::WeaponSFX
    struct WeaponSFX {
        std::array<u32, 44> byMat{};  // m_SfxByMat
        u32 byDefault = 0;            // m_SfxDefault (+0x160)
    };
    static WeaponSFX tableRead(const reflx::View& table);
    // 0x1028E610: the material's template (0..43), else the table's default, else the generic
    // table's (+0x198); none (0) for a material out of range. A template counts when its reference
    // is loaded (+8 > 0, +4 its object): [I] its key resolves to the kit's model. Its key.
    u32 lookup(const WeaponSFX& table, i32 material) const;
    // 0x1028E430: the template copied at the position (OBJ_DuplicatePosSet), its axes from the
    // normal as banking and the template's sight (OBJ_BankingSet), rendered and applied, its
    // reference counted by the cap
    zd_OBJ* spawn(zd_OBJ* model, core::Vec3 position, core::Vec3 normal);
    // 0x1028ECC0: the count (+0x8B8) one more, the reference appended to the list (+0x8BC); once the
    // count reaches m_DecalImpact_MaximumDisplay the oldest is retired (its effect's +0x65) and
    // dropped from the list. The count is never decremented (known-bugs.md #55).
    void cap(zd_OBJRef* ref);
    // vt+0x48 (0x1028E7F0): the count 0, the list emptied, the sound helper on its object (+0x8D8 for
    // +0x924, [I] not kept: nothing plays through it here), the pistol's and the shotgun's tables'
    // empty materials taken from the generic table's. [I] The fade's switch (+0x94C, and 0x1028E960's
    // fade from the game flags' +0xD8 / +0xDC, the render parameters' modifiers 10 and 11) isn't
    // mirrored.
    void reset();

    bool destroyAfterMaxDisplay_ = true;  // +0x30
    i32 maximumDisplay_ = 20;             // +0x34
    WeaponSFX generic_;    // +0x38 m_GenericSFX
    WeaponSFX pistol_;     // +0x1A0 m_PistolSFX
    WeaponSFX shotgun_;    // +0x308 m_ShotgunSFX
    WeaponSFX melee_;      // +0x470 m_MeleeSFX
    WeaponSFX foot_;       // +0x5D8 m_FootSFX
    WeaponSFX optimized_;  // +0x740 m_ImpactOptimized
    struct Template {
        i32 type = 0;   // m_SFXType
        u32 object = 0; // m_SFXObject
    };
    std::vector<Template> templates_;  // +0x8A8 m_SFXTemplates
    i32 count_ = 0;                  // +0x8B8
    std::vector<zd_OBJRef*> list_;   // +0x8BC
};

}  // namespace rabbids
