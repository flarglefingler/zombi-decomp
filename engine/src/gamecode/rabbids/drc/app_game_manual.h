#pragma once

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::APPGameManual (hash 0xE2D0F83A, size 0x1A8, registration 0x10235EA0, constructor
// 0x10233AE0, vtable 0x10342D48; DRC_APPGameManual.obj, the DRC manager's application 32, of group
// 1: one of the backpack's carousel): the GamePad's game manual (its pages,
// rabbids::APPGameManual::PageGameManual). Mirrored: its base, rabbids::DRCApplication (its name,
// vt+0x68 0x101CED20, the carousel's title; the base's parts of its on, update and readiness). [I]
// Its own update (vt+0x1C 0x102351A0), on (vt+0x70 0x102346D0), readiness (vt+0x80 0x102343F0),
// reset (vt+0x10 0x10235E00), key guide (vt+0x64 0x10235030), pages and screen aren't
// (docs/deviations.md T160).
namespace rabbids {

class APPGameManual final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPGameManual";

    explicit APPGameManual(const reflx::View& values) : DRCApplication(values) {}
};

}  // namespace rabbids
