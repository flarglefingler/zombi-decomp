#pragma once

#include "Abi/SnkInterface.h"

// The engine's snk::Interface (Abi/SnkInterface.h; the exe's snk::Implementation): the banks of a
// run-time object's sound kits (Sound/Snk/kit_modifier.h), loaded through the sound system.
namespace LyN::Sound {

class System;

class SnkInterface final : public snk::Interface {
public:
    // The sound system the banks come from; null (no sound: the headless mode, screenshots) gives none.
    void setSystem(System* system) { system_ = system; }

    // 0x6E5C40: the kit's bank of that index (the bank the System caches, as the handle).
    const SnkBank* kitBankGet(MDF* kit, u32 bank) override;
    void kitBankSet(MDF* kit, u32 bank, const SnkBank* merged) override;

private:
    System* system_ = nullptr;
};

}  // namespace LyN::Sound
