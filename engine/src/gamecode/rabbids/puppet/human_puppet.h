#pragma once

#include "rabbids/puppet/puppet.h"

// rabbids::HumanPuppet (hash 0xFF9082F9, size 0x300, registration 0x10072FF0, constructor
// 0x10072FD0; base rabbids::Puppet): a survivor's body, the base of the first-person puppet
// (rabbids::HumanPuppetFPS) and the third-person one. Its reflected fields (m_SlavePuppetTemplate,
// m_BackpackTemplate, m_SyringeTemplate, m_HammerTemplate) aren't read here: nothing mirrored uses
// them. docs/player.md, Objects and frame order.
namespace rabbids {

class HumanPuppet : public Puppet {
public:
    // vt+0x1A4 (0x10072490): the gait, 1 running (+0x2B0)
    int gait() const { return gait_; }

protected:
    int gait_ = 0;  // +0x2B0
};

}  // namespace rabbids
