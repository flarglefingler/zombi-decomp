#include "rabbids/flow/cheat_gate.h"

#include "rabbids/flow/basic_global.h"
#include "rabbids/flow/universe.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

namespace {
const CheatModes* modes() {
    const Universe* universe = Universe::instance();
    return universe ? &universe->cheats() : nullptr;
}
}  // namespace

bool zd_CheatProtected(const Puppet* firstPerson) {
    // 0x101242B0: the flag, else player 0's first-person puppet ignoring pafs (0x10273FC0)
    const CheatModes* c = modes();
    if (c && c->god) return true;
    return firstPerson && firstPerson->zd_PafImmune();
}

bool zd_CheatBuddha() {
    const CheatModes* c = modes();
    return c && c->buddha;
}

bool zd_CheatSpared(const Puppet* firstPerson) { return zd_CheatProtected(firstPerson) || zd_CheatBuddha(); }

bool zd_CheatAmmoUnlimited() {
    // (DAT_10379DEC != 0 && [DAT_10379DEC + 0x40] != 0) && [DAT_10379E8C + 0x1070]
    const CheatModes* c = modes();
    return c && c->ammoUnlimited && BasicGlobal::instance();
}

bool zd_CheatStaminaUnlimited() {
    const CheatModes* c = modes();
    return c && c->staminaUnlimited;
}

bool zd_CheatFly() {
    const CheatModes* c = modes();
    return c && c->fly;
}

}  // namespace rabbids
