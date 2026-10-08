#include "rabbids/player/pad_rumble.h"

#include <algorithm>
#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

PadRumbleDescriptor PadRumbleDescriptor::read(const reflx::View& owner, const char* field) {
    const reflx::View v = owner.structField(field);
    Tuning t(v, field);
    PadRumbleDescriptor d;
    d.priority = t.i("m_Priority");
    d.mode = t.i("m_Mode");
    d.curve = curveGet(t.key("m_Curve"));
    d.force = t.f("m_Force");
    d.duration = t.f("m_Duration");
    return d;
}

PadRumble& PadRumble::instance() {
    static PadRumble manager;
    return manager;
}

void PadRumble::queue(const PadRumbleDescriptor& descriptor) {
    // 0x102BE6B0: an absent curve makes mode 0 a no-op; its duration is the curve's max x.
    PadRumbleDescriptor d = descriptor;
    if (d.mode == 0) {
        if (!d.curve) return;
        d.duration = g_AIFunctionTable->MTH_FloatCurveMaxXGet(d.curve);
    }
    if (d.mode != 0 && d.mode != 1) return;
    PadRumble& manager = instance();
    manager.events_.push_back({d, 0, manager.next_++});
}

void PadRumble::update(f32 dt) {
    PadRumble& manager = instance();
    Event* chosen = nullptr;
    // 0x102BE600: retain the current event unless a live one has higher priority. Among equal
    // candidates, the first queued wins.
    for (Event& e : manager.events_) {
        if (e.elapsed >= e.descriptor.duration) continue;
        if (!chosen || e.descriptor.priority > chosen->descriptor.priority ||
            (e.descriptor.priority == chosen->descriptor.priority && e.id == manager.current_))
            chosen = &e;
    }
    if (chosen && g_io_Interface) {
        // PC's io::Interface vt+0x18 returns -1. 0x102BE490/560 falls back to vt+0x20 (Xbox
        // pad 0) and multiplies the force by 0.3, then sends motor 0 through vt+0xBC.
        const i32 pad = g_io_Interface->zd_XboxPadIndex();
        if (pad >= 0 && (chosen->descriptor.mode == 0 || chosen->id != manager.current_)) {
            const f32 force = chosen->descriptor.mode == 0
                                  ? evalCurve(chosen->descriptor.curve, chosen->elapsed, 0)
                                  : chosen->descriptor.force;
            const f32 duration = chosen->descriptor.mode == 0 ? 0.1f : chosen->descriptor.duration - chosen->elapsed;
            g_io_Interface->zd_PadVibrate(pad, 0, std::clamp(force * 0.3f, 0.0f, 1.0f), duration);
        }
        manager.current_ = chosen->id;
    }
    // 0x102BE750 advances elapsed, then 0x102BE330 removes expired descriptors.
    for (Event& e : manager.events_) e.elapsed += dt;
    std::erase_if(manager.events_, [](const Event& e) { return e.elapsed >= e.descriptor.duration; });
    if (std::none_of(manager.events_.begin(), manager.events_.end(), [&](const Event& e) { return e.id == manager.current_; }))
        manager.current_ = 0;
}

void PadRumble::reset() {
    PadRumble& manager = instance();
    manager.events_.clear();
    manager.current_ = 0;
}

}  // namespace rabbids
