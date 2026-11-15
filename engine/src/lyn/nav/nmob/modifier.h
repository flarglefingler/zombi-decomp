#pragma once

#include "nav/nmob.h"
#include "nav/nmob/delayed_placement.h"
#include "obj/modifier.h"

namespace big {
class Library;
}
namespace navigation {
class EditorImplementation;
}

namespace nav {

// [I] Test-only: the clock the NMOB's delayed placement reads (0x462670, QueryPerformanceCounter
// seconds since start-up) follows the game clock (TIME_Get) rather than the wall clock, so that a
// headless or offscreen run's navmesh placements come on the same frames whatever the machine's load
// (docs/engine.md, Headless determinism; deviations.md T311). The window keeps the wall clock.
void zd_NmobClockStepped(bool on);

// NMOB object modifier, vtable 0xCA64D8 (constructor 0x76BC90).
class zd_NmobModifier final : public obj::Modifier {
public:
    zd_NmobModifier(u32 key, u32 object, Nmob file);
    ~zd_NmobModifier() override;
    static std::unique_ptr<zd_NmobModifier> load(const big::Library& library, u32 key, u32 object);
    std::unique_ptr<obj::Modifier> copy() const override;
    void enterWorld() override;
    void init() override;
    void stateChange(u32 flags) override;
    void zd_ApplyChanged(bool on, bool flag) override;

private:
    void place();
    Nmob file_;
    navigation::EditorImplementation* editor_ = nullptr;
    bool registered_ = false;
    bool active_ = false;
    core::Mat4 frame_;
    zd_DelayedPlacement delayed_;
    bool hasMeshes_ = false;
};

}  // namespace nav
