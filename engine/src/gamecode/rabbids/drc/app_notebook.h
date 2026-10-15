#pragma once

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::APPNotebook (hash 0xDE54F9BA, size 0x200, registration 0x1021CE10, constructor 0x10219060,
// vtable 0x10340B48; DRC_APPNotebook.obj, the DRC manager's application 25, of group 1: one of the
// backpack's carousel): the GamePad's notebook (its pages, rabbids::APPNotebook::PageNotebook).
// Mirrored: its base, rabbids::DRCApplication (its name, vt+0x68 0x101CED20, the carousel's title;
// the base's parts of its on, update and readiness). [I] Its own update (vt+0x1C 0x1021B700), on
// (vt+0x70 0x1021A5C0), readiness (vt+0x80 0x1021A2D0), reset (vt+0x10 0x1021CD70), key guide
// (vt+0x64 0x1021B3D0), pages and screen (dps_notebook_application, dps_mc_notebook) aren't
// (docs/deviations.md T160).
namespace rabbids {

class APPNotebook final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPNotebook";

    explicit APPNotebook(const reflx::View& values) : DRCApplication(values) {}
};

}  // namespace rabbids
