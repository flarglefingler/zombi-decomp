#pragma once

#include "Abi/Handles.h"

// snk::Interface: the sound kits' interface (the name the DLL asks the registry for, string
// 0x1031A138; the exe's snk::Implementation, kept in DAT_00DAC938; the DLL keeps it in
// 0x1039A11C). Slots are the original's; the names are ours because the methods' own aren't known.
namespace snk {

class Interface {
public:
    // vt+0x10 (0x6E5C40): a sound kit modifier's bank of that index (the kit's +0x3C[i] of +0x38),
    // null past the last.
    virtual const SnkBank* kitBankGet(MDF* kit, u32 bank) = 0;

    // [I] The kit's bank of that index replaced by a merged one (slib::ai::bankMerge): the exe's merge
    // changes the kit's own bank in place, so it has no such call
    virtual void kitBankSet(MDF* kit, u32 bank, const SnkBank* merged) = 0;

protected:
    ~Interface() = default;
};

}  // namespace snk
