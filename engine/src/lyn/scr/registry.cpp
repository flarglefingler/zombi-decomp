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
        scr::zd_ScrRegister(r);
        time_::zd_ScrRegister(r);
        str::zd_ScrRegister(r);
        mth::zd_ScrRegister(r);
        cam::zd_ScrRegister(r);

        // 0xB7E6E0's AI native wrappers
        obj::zd_ScrRegister(r);
        wor::zd_ScrRegister(r);

        // the components' interfaces: visual 3 (0x7D7630), particles 10 (0x7EEA90), sound kits
        // 22 (0x80CDC0)
        k3d::zd_VisScrRegister(r);
        k3d::zd_MatAnimScrRegister(r);
        vfx::zd_ScrRegister(r);
        snd::zd_ScrRegister(r);

        return r;
    }();

    return table;
}

}  // namespace scr
