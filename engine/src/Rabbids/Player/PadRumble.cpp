#include "Rabbids/Player/PadRumble.h"

#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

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
    // 0x102BE6B0: (the manager's +0x44, which turns it off: [I] its writer isn't traced, clear) mode 0
    // without a curve isn't queued, with one its duration is the curve's last x (MTH_FloatCurveMaxXGet);
    // appended with nothing elapsed (0x102BEA10)
    PadRumbleDescriptor d = descriptor;
    if (d.mode == 0) {
        if (!d.curve) return;
        d.duration = g_AIFunctionTable->MTH_FloatCurveMaxXGet(d.curve);
    }

    instance().events_.push_back({d, 0.0f});
}

void PadRumble::send(const Event& e) {
    // 0x102BE490 (mode 1) / 0x102BE560 (the others): the force (+0x10) to motor 0 of the pad. On PC
    // the DRC pad's index (io::Interface vt+0x18) is −1, so the Xbox pad's (vt+0x20) with the force
    // × 0.3 (mode 1's RTS branch, the game flags' bit 6 with +0x118: [I] the flags are 0), clamped to
    // [0, 1]; mode 1 for the time it has left (+0x14 − +0x18), the others for 0.1 s; sent through
    // vt+0xBC unless the game flags' +0x10D2 is set (0x102BE490).
    if (!g_io_Interface) return;
    if (const Universe* u = Universe::instance())
        if (u->saves().optionBool("noVibration", false)) return;
    const i32 pad = g_io_Interface->xboxPadIndex();
    f32 force = e.descriptor.force * 0.3f;
    if (force < 0.0f) force = 0.0f;
    if (1.0f - force < 0.0f) force = 1.0f;
    const f32 duration = e.descriptor.mode == 1 ? e.descriptor.duration - e.elapsed : 0.1f;  // 0x3DCCCCCD
    g_io_Interface->padVibrate(pad, 0, force, duration);
}

void PadRumble::update(f32 dt) {
    // 0x102BE720: (nothing while +0x44 is set: [I] clear) the pick, the time, the expiry
    PadRumble& m = instance();

    // 0x102BE600: without a current descriptor the last one queued; with one, the last one queued
    // whose priority is above the current's, or the last one when the current has run its time (never
    // here: the expiry below removes those in the same update); none: nothing sent. Mode 1 is sent
    // when it becomes the current one; the others each time they're picked.
    i32 chosen = -1;
    for (i32 i = 0; i < i32(m.events_.size()); i++) {
        if (m.current_ == -1) {
            chosen = i;
        } else {
            const Event& c = m.events_[size_t(m.current_)];
            if (c.descriptor.duration <= c.elapsed || c.descriptor.priority < m.events_[size_t(i)].descriptor.priority)
                chosen = i;
        }
    }

    if (chosen != -1) {
        const Event& e = m.events_[size_t(chosen)];
        if (e.descriptor.mode == 1) {
            if (m.current_ != chosen) {
                m.current_ = chosen;
                send(e);
            }
        } else {
            m.current_ = chosen;
            send(e);
        }
    }

    // 0x102BE750: each one's time + dt; a mode-0 one's force (+0x10) its curve at that time (0x10011490)
    for (Event& e : m.events_) {
        e.elapsed = e.elapsed + dt;
        if (e.descriptor.mode == 0)
            e.descriptor.force = g_AIFunctionTable->MTH_FloatCurve(e.descriptor.curve, e.elapsed);
    }

    // 0x102BE330: from the last, each one whose time has run (+0x14 <= +0x18) removed, the current
    // index lowered by one when it was at or after it: an ended current one leaves the one queued
    // before it as the current one (without sending it), or none
    for (i32 i = i32(m.events_.size()) - 1; i >= 0; i--) {
        const Event& e = m.events_[size_t(i)];
        if (e.descriptor.duration <= e.elapsed) {
            if (i <= m.current_) m.current_ = m.current_ - 1;
            m.events_.erase(m.events_.begin() + i);
        }
    }
}

void PadRumble::reset() {
    // 0x102BE470
    PadRumble& m = instance();
    m.events_.clear();
    m.current_ = -1;
}

}  // namespace Rabbids
