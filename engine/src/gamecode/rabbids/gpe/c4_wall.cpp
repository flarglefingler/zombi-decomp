#include "rabbids/gpe/c4_wall.h"

#include "rabbids/class_registration.h"
#include "rabbids/gpe/minimap/minimap_danger.h"
#include "rabbids/interfaces.h"

namespace rabbids {

void C4_Wall::zd_Init() {
    // 0x10184350 -> 0x10183C90(0x101BDF10): whichever the saved state, its danger (0x10140F10) off
    // and retired, before any apply pass: the danger's instance doesn't start (its vt+0x18 runs at its
    // modifier's first apply, 0x702FA0) until the charge applies it (0x10184240)
    if (MiniMap_Danger* danger = instanceOf<MiniMap_Danger>(object)) {
        g_AIFunctionTable->MDF_ControlApplySet(danger->modifier, 0);
        danger->goneSet();  // 0x101F0EC0
    }
}

}  // namespace rabbids
