#pragma once

#include "Gear/Types.h"

// BootEnvironment: the PC bootEnvironment::Interface (EXE vtable 0xC8F780). The game flow's
// user-wait update at 0x1019D2B0 calls vt+0x38, 0xB95950: true when the
// BootSequence has no active player or its current table entry is type 4. The territory
// (the exe's /Region: option) is set by the engine's boot (0x607F40 calls vt+0x14 when the option was given) and read
// by the gamecode (vt+0x18, Universe 0x1018F507).
// The engine's is bootEnvironment::Implementation (base/boot_environment/implementation.h).
// Specified by docs/formats/video.md (the boot sequence).
namespace bootEnvironment {

class Interface {
public:
    // vt+0x14: the territory the boot was given (0x70 EU, 1 US, 2 JP, 0x40 GER; none leaves the default, -1)
    virtual void territorySet(i32 territory) = 0;

    // vt+0x18: the territory, -1 until set
    virtual i32 territory() const = 0;

    virtual bool sequenceReady() const = 0;

protected:
    ~Interface() = default;
};

}  // namespace bootEnvironment
