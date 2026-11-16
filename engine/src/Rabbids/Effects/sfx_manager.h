#pragma once

#include <array>
#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"
#include "Rabbids/Effects/fade_params.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::SFXManager (hash 0x5CDB4C07, size 0x998, registration 0x1028F060, constructor 0x1028DC20,
// vtable 0x10348BF8; Mng_SFX.obj in the kit world _kit_interne, the AI manager's +0x4C): the
// impacts' effects on the environment, by weapon type and game material, and the cap on their
// decals (docs/gameplay/gore.md 6.2; the [I]s: docs/deviations.md T43); and the screen's fades to and
// from black or white (fade, docs/formats/postprocess.md, Timed cross-fades). Its update (vt+0x1C,
// and the AI manager's vt+0x4C) does nothing.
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

    // vt+0x0C (0x1028ED80): the attach, the AI manager's +0x4C
    void init() override;

    // vt+0x48 (0x1028E7F0), which the AI manager's init runs (0x10284DB0, at the boot and every world
    // reinit): the impacts' count 0, the list emptied, the sound helper on its object (+0x8D8) and the
    // fades' list (+0x924) untracked, the fade's clock (+0x94C) 0; a load that isn't a continue, a rebirth
    // or a reload before dying, without the game flow's +0xD8 (a direct start's), goes black at once
    // (fade {2, 0, black, -1}); the pistol's and the shotgun's tables' empty materials taken from the
    // generic table's.
    void managerReset();

    // 0x1028E960: a fade. Way 0 stops the clock of one still running (+0x94C). Otherwise its
    // parameters kept (+0x93C..+0x948) and the clock started (TIME_Get); the worlds' render-parameter
    // blocks of ID 10 (black) or 11 (white), every world's, cross-fade over the duration: way 1 sets
    // their fade out (MDF_Setf 0x68) and switches them off, way 2 their fade in (0x67; with no duration,
    // a fade out of 0.5 s too) and on. The sound: an SMX ID other than -1 plays that item of the
    // manager's kit (Mng_SFX's: 0 Map_FadeOut_Standard_ 2S.smx, 1 Map_FadeIn_Standard_ 2S.smx); with -1, a
    // timed fade to the colour plays item 0 of its kit of rank 0 (+0x938), and a fade from it stops
    // that one when it still plays, else plays item 1.
    void fade(const FadeParams& p);

    // 0x1028EC70: a fade's clock (+0x94C) still running is stopped (0)
    void fadeCheck();

    // rabbids::ActivatorEvent's fade guard (0x1014E160): no fade's clock running (+0x94C not above
    // 0), or its duration (+0x940) passed (TIME_Elapsed)
    bool fadeOver() const;

    // [I] Through the AI manager's +0x4C; null without one
    static SFXManager* instance();

    // 0x1028E1F0: an impact on the environment at `position` with the surface's normal and game
    // material, from a weapon of that type, on `object` (null: none; one with custom bit 0x40000000
    // takes none). The table by weapon type, its template for the material (0x1028E610); none: only
    // a melee weapon's sound, on the manager's own object; weapon types 4 and 9 and materials 37..40:
    // the template itself moved there (vt+0x1C); else a copy made there (0x1028E430). Then the
    // impact's sound (the sound manager's 0x102A4F10).
    void impact(OBJ* object, core::Vec3 position, core::Vec3 normal, i32 material, i32 weaponType);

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
    OBJ* spawn(OBJ* model, core::Vec3 position, core::Vec3 normal);

    // 0x1028ECC0: the count (+0x8B8) one more, the reference appended to the list (+0x8BC); once the
    // count reaches m_DecalImpact_MaximumDisplay the oldest is retired (its effect's +0x65) and
    // dropped from the list. The count is never decremented (known-bugs.md #55).
    void cap(OBJRef* ref);
    bool destroyAfterMaxDisplay_ = true;  // +0x30
    i32 maximumDisplay_ = 20;             // +0x34
    WeaponSFX m_GenericSFX;    // +0x38 m_GenericSFX
    WeaponSFX m_PistolSFX;     // +0x1A0 m_PistolSFX
    WeaponSFX m_ShotgunSFX;    // +0x308 m_ShotgunSFX
    WeaponSFX m_MeleeSFX;      // +0x470 m_MeleeSFX
    WeaponSFX m_FootSFX;       // +0x5D8 m_FootSFX
    WeaponSFX m_ImpactOptimized;  // +0x740 m_ImpactOptimized
    struct Template {
        i32 type = 0;   // m_SFXType
        u32 object = 0; // m_SFXObject
    };

    std::vector<Template> m_SFXTemplates;  // +0x8A8 m_SFXTemplates
    i32 count_ = 0;                  // +0x8B8
    std::vector<OBJRef*> list_;   // +0x8BC
    SoundKitPlayer sounds_;       // +0x8D8
    SoundInstanceList fadeList_;  // +0x924
    i64 fadeOutInstance_ = 0;        // +0x938: the timed fade to the colour's sound
    FadeParams fade_;                // +0x93C
    f32 fadeStart_ = 0;              // +0x94C: the fade's clock (TIME_Get at its start), 0 none
};

}  // namespace rabbids
