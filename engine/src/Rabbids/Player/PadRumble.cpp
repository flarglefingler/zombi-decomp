#include "Rabbids/Player/PadRumble.h"

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Reflection/Reflection.h"

// PadRumble: the campaign's rumble manager (class comment in PadRumble.h) and the reflected descriptor it
// queues. Gameplay queues a descriptor (queue), every update picks one by its place in the queue and its priority
// (update), sends its force to the pad's first motor (send) and lets the ended ones expire; reset empties the
// queue. The "noVibration" option and the PC's Xbox pad index apply at the send. docs/player.md, The pad.

namespace Rabbids {

namespace {

// PadRumbleDescriptor::mode (m_Mode, 0x102BE6B0).
constexpr i32 kModeCurve = 0;       // the force follows the descriptor's curve, sent for 0.1 s each pick
constexpr i32 kModeFixedForce = 1;  // a fixed force for the descriptor's duration

// The force scale of the original's RTS branch (the game flags' bit 6 with +0x118, [I] the flags are 0): 0x102BE490.
constexpr f32 kForceScale = 0.3f;

// How long a mode-0 descriptor's force is sent each time it is picked: 0.1 s (0x3DCCCCCD in 0x102BE560).
constexpr f32 kCurveSendDuration = 0.1f;

// The pad's motor that receives the force (motor 0, 0x102BE490).
constexpr i32 kPadMotor = 0;

}  // namespace

PadRumbleDescriptor PadRumbleDescriptor::read(const reflx::View& owner, const char* field) {
    const reflx::View fieldView = owner.structField(field);
    Tuning tuning(fieldView, field);
    PadRumbleDescriptor descriptor;

    descriptor.priority = tuning.readInt("m_Priority");
    descriptor.mode = tuning.readInt("m_Mode");
    descriptor.curve = curveGet(tuning.readKey("m_Curve"));
    descriptor.force = tuning.readFloat("m_Force");
    descriptor.duration = tuning.readFloat("m_Duration");

    return descriptor;
}

PadRumble& PadRumble::instance() {
    static PadRumble manager;

    return manager;
}

void PadRumble::queue(const PadRumbleDescriptor& descriptor) {
    // 0x102BE6B0: (the manager's +0x44, which turns it off: [I] its writer isn't traced, clear) mode 0
    // without a curve isn't queued, with one its duration is the curve's last x (MTH_FloatCurveMaxXGet);
    // appended with nothing elapsed (0x102BEA10)
    PadRumbleDescriptor queued = descriptor;

    if (queued.mode == kModeCurve) {
        if (!queued.curve) return;

        queued.duration = g_AIFunctionTable->MTH_FloatCurveMaxXGet(queued.curve);
    }

    instance().events_.push_back({queued, 0.0f});
}

void PadRumble::send(const Event& event) {
    // 0x102BE490 (mode 1) / 0x102BE560 (the others): the force (+0x10) to motor 0 of the pad. On PC
    // the DRC pad's index (io::Interface vt+0x18) is −1, so the Xbox pad's (vt+0x20) with the force
    // × 0.3 (mode 1's RTS branch, the game flags' bit 6 with +0x118: [I] the flags are 0), clamped to
    // [0, 1]; mode 1 for the time it has left (+0x14 − +0x18), the others for 0.1 s; sent through
    // vt+0xBC unless the game flags' +0x10D2 is set (0x102BE490).
    if (!g_io_Interface) return;

    if (const Universe* universe = Universe::instance())
        if (universe->saves().optionBool("noVibration", false)) return;

    const i32 pad = g_io_Interface->xboxPadIndex();

    f32 force = event.descriptor.force * kForceScale;
    if (force < 0.0f) force = 0.0f;
    if (1.0f - force < 0.0f) force = 1.0f;

    const f32 duration =
        event.descriptor.mode == kModeFixedForce ? event.descriptor.duration - event.elapsed : kCurveSendDuration;

    g_io_Interface->padVibrate(pad, kPadMotor, force, duration);
}

void PadRumble::update(f32 dt) {
    // 0x102BE720: (nothing while +0x44 is set: [I] clear) the pick, the time, the expiry
    PadRumble& manager = instance();

    // 0x102BE600: without a current descriptor the last one queued; with one, the last one queued
    // whose priority is above the current's, or the last one when the current has run its time (never
    // here: the expiry below removes those in the same update); none: nothing sent. Mode 1 is sent
    // when it becomes the current one; the others each time they're picked.
    i32 chosen = -1;

    for (i32 i = 0; i < i32(manager.events_.size()); i++) {
        if (manager.current_ == -1) {
            chosen = i;
        } else {
            const Event& current = manager.events_[size_t(manager.current_)];

            if (current.descriptor.duration <= current.elapsed ||
                current.descriptor.priority < manager.events_[size_t(i)].descriptor.priority)
                chosen = i;
        }
    }

    if (chosen != -1) {
        const Event& event = manager.events_[size_t(chosen)];

        if (event.descriptor.mode == kModeFixedForce) {
            if (manager.current_ != chosen) {
                manager.current_ = chosen;
                send(event);
            }
        } else {
            manager.current_ = chosen;
            send(event);
        }
    }

    // 0x102BE750: each one's time + dt; a mode-0 one's force (+0x10) its curve at that time (0x10011490)
    for (Event& event : manager.events_) {
        event.elapsed = event.elapsed + dt;

        if (event.descriptor.mode == kModeCurve)
            event.descriptor.force = g_AIFunctionTable->MTH_FloatCurve(event.descriptor.curve, event.elapsed);
    }

    // 0x102BE330: from the last, each one whose time has run (+0x14 <= +0x18) removed, the current
    // index lowered by one when it was at or after it: an ended current one leaves the one queued
    // before it as the current one (without sending it), or none
    for (i32 i = i32(manager.events_.size()) - 1; i >= 0; i--) {
        const Event& event = manager.events_[size_t(i)];

        if (event.descriptor.duration <= event.elapsed) {
            if (i <= manager.current_) manager.current_ = manager.current_ - 1;

            manager.events_.erase(manager.events_.begin() + i);
        }
    }
}

void PadRumble::reset() {
    // 0x102BE470
    PadRumble& manager = instance();

    manager.events_.clear();
    manager.current_ = -1;
}

}  // namespace Rabbids
