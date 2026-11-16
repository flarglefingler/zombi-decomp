#pragma once

#include "NavigationModifier/Nmob/nmob.h"
#include "NavigationModifier/Nmob/delayed_placement.h"
#include "Objects/modifier.h"

namespace LyN::BigFile {
class Library;
}
namespace LyN::Navigation {
class EditorImplementation;
}

namespace LyN::NavigationModifier {

// [I] Test-only: the clock the NMOB's delayed placement reads (0x462670, QueryPerformanceCounter
// seconds since start-up) follows the game clock (TIME_Get) rather than the wall clock, so that a
// headless or offscreen run's navmesh placements come on the same frames whatever the machine's load
// (docs/engine.md, Headless determinism; deviations.md T311). The window keeps the wall clock.
void nmobClockStepped(bool on);

// NMOB object modifier, vtable 0xCA64D8 (constructor 0x76BC90).
class NmobModifier final : public LyN::Objects::Modifier {
public:
    NmobModifier(u32 key, u32 object, Nmob file);
    ~NmobModifier() override;
    static std::unique_ptr<NmobModifier> load(const LyN::BigFile::Library& library, u32 key, u32 object);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;
    void enterWorld() override;
    void init() override;
    void stateChange(u32 flags) override;
    void applyChanged(bool on, bool flag) override;

private:
    void place();
    Nmob file_;
    LyN::Navigation::EditorImplementation* editor_ = nullptr;
    bool registered_ = false;
    bool active_ = false;
    Gear::Mat4 frame_;
    DelayedPlacement delayed_;
    bool hasMeshes_ = false;
};

}  // namespace LyN::NavigationModifier
