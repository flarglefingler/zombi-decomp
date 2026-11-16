#pragma once

#include "Rabbids/UserInterface/GamePad/drc_application.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::AppSlider (hash 0xB03866A2, size 0x178, registration 0x10206200, factory 0x10206190, base
// rabbids::DRCApplication; DRC_AppSlider.obj in _kit_interne, the DRC manager's application 16): the
// GamePad's slides (its m_templates: sequences of points to slide through). What's mirrored is its
// presence in the DRC manager's table: a key-card lock's update switches the lock at the use's end
// only with the GamePad application of its type there (0x1016C0C0: 0xE, DRC_AppDoorInteraction,
// which the table's init never fills, else 0x10, this one; docs/gpe/doors.md 11.1). Reflected:
// m_templates (+0xD8), m_ZombieMode (+0xE8), m_TimeToDisplayZombie (+0xEC),
// m_TimeToWaitDisplayingZombie (+0xF0). [I] Its own slots (the slides on the GamePad's touch screen,
// never on PC) aren't mirrored: it keeps the base's.
namespace rabbids {

class AppSlider final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::AppSlider";

    explicit AppSlider(const reflx::View& values);

private:
    bool m_ZombieMode = false;          // +0xE8 m_ZombieMode
    f32 m_TimeToDisplayZombie = 0;      // +0xEC m_TimeToDisplayZombie
    f32 m_TimeToWaitDisplayingZombie = 0;     // +0xF0 m_TimeToWaitDisplayingZombie
};

}  // namespace rabbids
