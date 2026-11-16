#pragma once

#include "Gear/Core/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::HitEntry (hash 0xF54C690A, size 0x28, registration 0x1026C9B0): one weapon type's hit
// effect on a character (CharacterVFX's m_Hit_SFXTemplates, docs/gameplay/gore.md 2.2, 3.2).
namespace Rabbids {

struct HitEntry {
    i32 weapon = 0;            // +0: Weapon, the weapon type (docs/gameplay/melee.md 2.2)
    u32 sfxTemplate = 0;       // +4: SFXTemplate (a template's reference: [I] its key, T42 (1))
    u32 sfxTemplateFire = 0;   // +0xC: SFXTemplate_Fire (paf type 0x200)
    u32 sfxTemplateArmored = 0;  // +0x14: SFXTemplate_Armored (the armour took the hit)
    bool randomRotate = false;   // +0x1C: RandomRotateSFX
    f32 holeSizeMin = 0, holeSizeMax = 0;  // +0x20, +0x24: HoleSizeMin, HoleSizeMax

    static HitEntry read(const reflx::View& v) {
        HitEntry e;
        e.weapon = v.i32Field("Weapon").value_or(0);
        e.sfxTemplate = v.keyField("SFXTemplate").value_or(0);
        e.sfxTemplateFire = v.keyField("SFXTemplate_Fire").value_or(0);
        e.sfxTemplateArmored = v.keyField("SFXTemplate_Armored").value_or(0);
        e.randomRotate = v.boolField("RandomRotateSFX").value_or(false);
        e.holeSizeMin = v.f32Field("HoleSizeMin").value_or(0.0f);
        e.holeSizeMax = v.f32Field("HoleSizeMax").value_or(0.0f);

        return e;
    }
};

}  // namespace Rabbids
