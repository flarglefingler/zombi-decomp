#pragma once

#include "abi/handles.h"

// snk::Interface: the sound kits' interface (the name the DLL asks the registry for, string
// 0x1031A138; the exe's snk::Implementation, kept in DAT_00DAC938; the DLL keeps it in
// 0x1039A11C). Slots are the original's; zd_ names because the methods' own aren't known.
namespace snk {

class Interface {
public:
    // vt+0x10 (0x6E5C40): a sound kit modifier's bank of that index (the kit's +0x3C[i] of +0x38),
    // null past the last.
    virtual const zd_SNK_Bank* zd_KitBankGet(zd_MDF* kit, u32 bank) = 0;

protected:
    ~Interface() = default;
};

}  // namespace snk
