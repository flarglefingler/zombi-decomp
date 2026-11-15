#pragma once

#include "abi/snk_interface.h"

// The engine's snk::Interface (abi/snk_interface.h; the exe's snk::Implementation): the banks of a
// run-time object's sound kits (snd/snk/kit_modifier.h), loaded through the sound system.
namespace snd {

class System;

class SnkInterface final : public snk::Interface {
public:
    // The sound system the banks come from; null (no sound: the headless mode, screenshots) gives none.
    void setSystem(System* system) { system_ = system; }

    // 0x6E5C40: the kit's bank of that index (the bank the System caches, as the handle).
    const zd_SNK_Bank* zd_KitBankGet(zd_MDF* kit, u32 bank) override;
    void zd_KitBankSet(zd_MDF* kit, u32 bank, const zd_SNK_Bank* merged) override;

private:
    System* system_ = nullptr;
};

}  // namespace snd
