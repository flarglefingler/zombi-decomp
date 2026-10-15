#pragma once

#include "abi/boot_environment.h"

namespace bink {

class Startup;

// The exe's bootEnvironment::Interface (vtable 0xC8F780) over its BootSequence (bink/startup.h): the
// gamecode's user wait (0x1019D2B0) asks vt+0x38 (0xB95950), true while the sequence has no player
// (+0xC) or its table's current entry is the type-4 handoff (0xBC1ED0: 0xD920F0's entry type 4,
// Startup's Done).
class BootEnvironment final : public bootEnvironment::Interface {
public:
    bool zd_SequenceReady() const override;
    // The BootSequence's player (+0xC): the viewer's retail boot sets it; none for a boot without
    // the logos (zd_player, a given state)
    void sequenceSet(const Startup* startup) { sequence_ = startup; }

private:
    const Startup* sequence_ = nullptr;
};

}  // namespace bink
