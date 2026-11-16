#pragma once

#include "Gear/Core/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::Dismemberment (hash 0xAC1FF0F9, size 0x18, registration 0x1026C810): a stump or a flesh
// pendulum for the limbs it's flagged for (CharacterVFX's m_Dismemberment_Templates,
// docs/gameplay/gore.md 2.2, 5.1).
namespace rabbids {

struct Dismemberment {
    u32 sfxTemplate = 0;        // +0: SFXTemplate (a template's reference: [I] its key, T42 (1))
    u32 sfxTemplateJapan = 0;   // +8: SFXTemplate_JAPAN
    bool leftLeg = false, rightLeg = false, leftArm = false, rightArm = false;  // +0x10..+0x13
    bool pendulum = false;      // +0x14: bPendulum

    static Dismemberment read(const reflx::View& v) {
        Dismemberment d;
        d.sfxTemplate = v.keyField("SFXTemplate").value_or(0);
        d.sfxTemplateJapan = v.keyField("SFXTemplate_JAPAN").value_or(0);
        d.leftLeg = v.boolField("bLeftLeg").value_or(false);
        d.rightLeg = v.boolField("bRightLeg").value_or(false);
        d.leftArm = v.boolField("bLeftArm").value_or(false);
        d.rightArm = v.boolField("bRightArm").value_or(false);
        d.pendulum = v.boolField("bPendulum").value_or(false);

        return d;
    }
};

}  // namespace rabbids
