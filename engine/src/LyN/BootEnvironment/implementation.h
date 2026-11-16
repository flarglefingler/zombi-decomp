#pragma once

#include "Abi/BootEnvironment.h"

// The exe's bootEnvironment::Implementation (vtable 0xC8F780, named by the string at
// 0xD11028), the gamecode's bootEnvironment::Interface: it makes the BootSequence (vt+0x28,
// 0xB95AC0 -> 0xBC1B20; BootEnvironment/boot_sequence.h) and answers the gamecode's user wait.
namespace LyN::BootEnvironment {

class BootSequence;

class Implementation final : public ::bootEnvironment::Interface {
public:
    // vt+0x38 (0xB95950), which the user wait (0x1019D2B0) asks: true while the sequence has no
    // player (+0xC) or its table's current entry is the handoff (0xBC1ED0: type 4)
    bool sequenceReady() const override;

    // The BootSequence: the viewer's retail boot sets it; none for a boot without the logos
    // (the headless mode, a given state)
    void sequenceSet(const BootSequence* sequence) { sequence_ = sequence; }

private:
    const BootSequence* sequence_ = nullptr;
};

}  // namespace LyN::BootEnvironment
