#pragma once

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::MissionRecap (hash 0xDDB1F074, size 0x190, registration 0x1020FB80, constructor
// 0x1020DE90, vtable 0x1033DD08; DRC_AppMissionRecap.obj, the DRC manager's application 21, of group
// 1: one of the backpack's carousel): the GamePad's mission recap (the objectives,
// AddMissionRecapItemEvent, displayRecapEvent, …). Mirrored: its base, rabbids::DRCApplication (its
// name, vt+0x68 0x101CED20, the carousel's title; the base's parts of its on, update and readiness).
// [I] Its own update (vt+0x1C 0x1020EF20), on (vt+0x70 0x1020EC30), readiness (vt+0x80
// 0x1020E330), reset (vt+0x10 0x1020FAD0), closing phase (vt+0x94 0x1020E310) and screen
// (dps_missionRecap) aren't (docs/deviations.md T160).
namespace rabbids {

class MissionRecap final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::MissionRecap";

    explicit MissionRecap(const reflx::View& values) : DRCApplication(values) {}
};

}  // namespace rabbids
