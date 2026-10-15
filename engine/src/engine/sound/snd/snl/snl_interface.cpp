#include "snd/snl/snl_interface.h"

#include "snd/snl/modifier.h"

namespace snd {

namespace {
SnlModifier* music(zd_MDF* handle) { return obj::modifierOf<SnlModifier>(handle, kComponentMusic); }
}  // namespace

bool SnlInterface::zd_Start(zd_MDF* snl, u32 name) {
    SnlModifier* m = music(snl);
    return m && m->startRq(name) != 0;
}

void SnlInterface::zd_Stop(zd_MDF* snl) {
    if (SnlModifier* m = music(snl)) m->stopRq();
}

i32 SnlInterface::zd_StatusGet(zd_MDF* snl) {
    // 0x6E58F0: +0x5C or +0x68
    SnlModifier* m = music(snl);
    return m ? m->status() : 0;
}

void SnlInterface::zd_PosSet(zd_MDF* snl, const core::Vec3* position) {
    if (SnlModifier* m = music(snl); m && position) m->soundPositionSet(*position);
}

}  // namespace snd
