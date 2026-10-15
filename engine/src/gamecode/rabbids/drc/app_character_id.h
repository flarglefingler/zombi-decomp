#pragma once

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::APPCharacterID (hash 0x89B8D8DB, size 0xE0, registration 0x1021D770, the factory
// 0x1021D740: the base 0x101CE120, +0xDC 0; vtable 0x103410C8; DRC_APPCharacterID.obj, the DRC
// manager's application 22, of group 1: one of the backpack's carousel): the GamePad's survivor's
// identity card. Mirrored: its base, rabbids::DRCApplication (its name, vt+0x68 0x101CED20, the
// carousel's title; the base's parts of its on, update and readiness). [I] Its own update (vt+0x1C
// 0x1021D5E0), on (vt+0x70 0x1021D4E0), readiness (vt+0x80 0x1021D320), reset (vt+0x10 0x1021D720)
// and screen (dps_character_id's events) aren't (docs/deviations.md T160).
namespace rabbids {

class APPCharacterID final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPCharacterID";

    explicit APPCharacterID(const reflx::View& values) : DRCApplication(values) {}
};

}  // namespace rabbids
