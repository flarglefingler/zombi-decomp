#include "rabbids/drc/app_slider.h"

#include "rabbids/tuning.h"

namespace rabbids {

AppSlider::AppSlider(const reflx::View& values) : DRCApplication(values) {
    // 0x10206190 with the reflected fields (0x10206200). ([I] m_templates isn't read: the slides
    // aren't mirrored)
    Tuning t(values, kClassName);
    zombieMode_ = t.b("m_ZombieMode");
    timeToDisplayZombie_ = t.f("m_TimeToDisplayZombie");
    timeToWaitDisplaying_ = t.f("m_TimeToWaitDisplayingZombie");
}

}  // namespace rabbids
