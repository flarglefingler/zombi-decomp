#include "Rabbids/UserInterface/GamePad/app_slider.h"

#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

AppSlider::AppSlider(const reflx::View& values) : DRCApplication(values) {
    // 0x10206190 with the reflected fields (0x10206200). ([I] m_templates isn't read: the slides
    // aren't mirrored)
    Tuning t(values, kClassName);
    m_ZombieMode = t.b("m_ZombieMode");
    m_TimeToDisplayZombie = t.f("m_TimeToDisplayZombie");
    m_TimeToWaitDisplayingZombie = t.f("m_TimeToWaitDisplayingZombie");
}

}  // namespace Rabbids
