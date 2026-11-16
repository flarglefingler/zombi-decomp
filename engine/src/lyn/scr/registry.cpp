#include "scr/registry.h"

#include "cam/natives.h"
#include "k3d/material_anim/material_anim_natives.h"
#include "k3d/visual/natives.h"
#include "mth/natives.h"
#include "obj/natives.h"
#include "scr/natives.h"
#include "snd/natives.h"
#include "str/natives.h"
#include "time/time.h"
#include "vfx/natives.h"
#include "wor/natives.h"

namespace scr {

void Registry::add(u32 word, Native native) { natives_[word] = std::move(native); }

const Native* Registry::find(u32 word) const {
    const auto found = natives_.find(word);
    return found == natives_.end() ? nullptr : &found->second;
}

const Registry& natives() {
    static const Registry table = [] {
        Registry r;

        // 0x657520's natives
        scr::scrRegister(r);
        time_::scrRegister(r);
        str::scrRegister(r);
        mth::scrRegister(r);
        cam::scrRegister(r);

        // 0xB7E6E0's AI native wrappers
        obj::scrRegister(r);
        wor::scrRegister(r);

        // the components' interfaces: visual 3 (0x7D7630), particles 10 (0x7EEA90), sound kits
        // 22 (0x80CDC0)
        k3d::visScrRegister(r);
        k3d::matAnimScrRegister(r);
        vfx::scrRegister(r);
        snd::scrRegister(r);

        return r;
    }();

    return table;
}

}  // namespace scr
