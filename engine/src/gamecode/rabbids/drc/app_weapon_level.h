#pragma once

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::APPWeaponLevel (hash 0x13222034, size 0xF8, registration 0x10210450, the factory
// 0x10210420: the base 0x101CE120, +0xDC 0; vtable 0x1033DF20; DRC_AppWeaponLevel.obj, the DRC
// manager's application 23, of group 1: one of the backpack's carousel): the GamePad's weapons'
// upgrade levels. Mirrored: its base, rabbids::DRCApplication (its name, vt+0x68 0x101CED20, the
// carousel's title; the base's parts of its on, update and readiness). [I] Its own update (vt+0x1C
// 0x102102F0), on (vt+0x70 0x10210040), readiness (vt+0x80 0x1020FD50), reset (vt+0x10 0x10210400)
// and screen (dps_application_weapon_level's events) aren't (docs/deviations.md T160).
namespace rabbids {

class APPWeaponLevel final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPWeaponLevel";

    explicit APPWeaponLevel(const reflx::View& values) : DRCApplication(values) {}
};

}  // namespace rabbids
