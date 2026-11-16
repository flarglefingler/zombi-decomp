#include "Sound/Snl/SnlInterface.h"

#include "Sound/Snl/SnlModifier.h"

namespace LyN::Sound {

namespace {
SnlModifier* music(MDF* handle) { return LyN::Objects::modifierOf<SnlModifier>(handle, kComponentMusic); }
}  // namespace

bool SnlInterface::start(MDF* snl, u32 name) {
    SnlModifier* m = music(snl);
    return m && m->startRq(name) != 0;
}

void SnlInterface::stop(MDF* snl) {
    if (SnlModifier* m = music(snl)) m->stopRq();
}

i32 SnlInterface::statusGet(MDF* snl) {
    // 0x6E58F0: +0x5C or +0x68
    SnlModifier* m = music(snl);
    return m ? m->status() : 0;
}

void SnlInterface::posSet(MDF* snl, const Gear::Vec3* position) {
    if (SnlModifier* m = music(snl); m && position) m->soundPositionSet(*position);
}

}  // namespace LyN::Sound
