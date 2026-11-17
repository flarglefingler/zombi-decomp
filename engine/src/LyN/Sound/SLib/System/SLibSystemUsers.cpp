#include "Sound/SLib/System/SLibSystem.h"

#include <functional>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <sstream>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/SystemState.h"

// SLibSystemUsers (source): the inserts of a set play: fades, the user sources, Doppler, cone and the signals.
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 1340 to 1718 of the old file.

namespace LyN::Sound {

// ---- Inserts ----

// Fade in / out inserts (types 3 and 4): a curve over the insert's duration giving dB
// (In_FastExp.crv / Out_FastExp.crv: x 0..1, y -100..0 dB; 2 s), added as round(y * 100) mB.
// Without its curve a fade is linear in dB.
Millibel System::fade(const Instance& inst, const SetPlay& sp) const {
    if (!sp.set) return 0;
    i64 mb = 0;
    auto dbAt = [&](const Insert& in, f32 t, bool out) {
        t = std::clamp(t, 0.0f, 1.0f);
        auto it = curves_.find(in.curveKey);
        if (it == curves_.end() || !it->second) return out ? -100.0f * t : -100.0f * (1 - t);
        const LyN::K3D::Curve& c = *it->second;

        return c.evaluate(c.minX + (c.maxX - c.minX) * t);
    };

    if (const Insert* fi = sp.set->insert(Insert::kFadeIn); fi && fi->duration > 0 && inst.age < fi->duration) {
        mb += roundAway(dbAt(*fi, inst.age / fi->duration, false) * 100.0f);
    }

    if ((inst.stopping && inst.stopDuration > 0) || (sp.groupStopping && sp.groupStopDuration > 0)) {
        if (const Insert* fo = sp.set->insert(Insert::kFadeOut); fo && fo->duration > 0) {
            const f32 age = inst.stopping ? inst.stopAge : sp.groupStopAge;
            mb += roundAway(dbAt(*fo, age / fo->duration, true) * 100.0f);
        }
    }

    return clampMb(mb);
}

// User inserts (types 8..23, "RTPC"). The source's value (flags byte 0): 1 time since the
// start (accumulated per update), 2 the speed of the instance (|+0x78|, its position's change
// per second: an instance following the player moves with it), 0x33 the distance to the
// listener, 3..18 instance parameter 0..15 (+0xDC), 0x13..0x32 global parameter 0..31.
f32 System::userSource(const Instance& inst, const SetPlay& sp, const UserState& u) const {
    const u32 source = u.in->userSource();
    if (source == 2) return Gear::length(sp.velocity);
    if (source == 0x33)
        return inst.params.positioned ? Gear::length(soundPosition(inst, sp) - listener_.position) : 0.0f;
    if (source - 3 < 16) return inst.instanceParams[source - 3];
    if (source - 0x13 < 32) return gameParams_[source - 0x13];

    return 0.0f;
}

// 0x5CB710: the value onto its target. 1 volume (+0x24 += round(y * 100) mB), 2 pitch (+0x28
// *= y), 0x11 the low-pass frequency (+0x30 = the lower of it and round(y)), 9 the high-pass
// frequency (+0x34 = the higher; +0x30 no higher than 20 kHz). They also set the filter's mode
// (+0x2C, 0 low-pass or 1 high-pass) when no insert has yet: [I] not kept, the mixer runs both
// cutoffs (every one in the data is a zombie voice's low-pass: its set's filter insert, when it has
// one, a low-pass too; docs/deviations.md T66 (5)).
// 5..8 the four aux sends' levels (+0x150..+0x15C; round(y x 100) mB, added to the set's and its bus's send).
// Not applied: 3 / 4 (the two pan coordinates, 5E1DF0 / 5E1E20) and 0x12 (a crossfade of source channels 0 and 2).
void System::userApply(SetPlay& sp, const UserState& u) {
    switch (u.in->userTarget()) {
        case 1: {
            const Millibel change = roundAway(u.y * 100.0f);
            const u32 mask = u.in->insertFlag & 0x1FFu;

            // 0x5CB710: channel count >= 2 and a nonzero insert mask sends
            // the gain to 0x5E1B70 once per selected channel. The unmasked
            // branch adds to the set's common +0x24 instead.
            if (!sp.tracks.empty() && sp.tracks.front().channels >= 2 && mask) {
                for (u32 c = 0; c < sp.userChannelMb.size(); ++c)
                    if (mask & (1u << c)) sp.userChannelMb[c] += change;
            } else {
                sp.userMb += change;
            }

            break;
        }
        case 2:
            sp.pitch *= u.y;
            break;
        case 3: {
            // 0x5CB710: pan coordinate 0. Unmasked, every source channel's value (0x5E1DF0: clamped by the pan
            // code); with a mask on a multichannel source, the masked channels' own (0x5E1D30, clamped to -1..1)
            const u32 mask = u.in->insertFlag & 0x1FFu;
            if (!sp.tracks.empty() && sp.tracks.front().channels >= 2 && mask) {
                for (u32 c = 0; c < sp.userPanChannel.size(); ++c)
                    if (mask & (1u << c)) sp.userPanChannel[c] = std::clamp(u.y, -1.0f, 1.0f);
            } else {
                sp.userPanAll = u.y;
            }

            break;
        }
        case 5:
        case 6:
        case 7:
        case 8:
            // The four aux sends' levels (+0x150..+0x15C, round(y x 100) mB): only for an unmasked insert (or a
            // single channel); a masked one on several channels has no case for them in 0x5CB710
            if (!(sp.tracks.size() && sp.tracks.front().channels >= 2 && (u.in->insertFlag & 0x1FFu)))
                sp.userSendMb[u.in->userTarget() - 5] += roundAway(u.y * 100.0f);

            break;
        case 0x11:
            sp.userLowCut = std::min(sp.userLowCut, u32(i64(std::nearbyint(u.y))));
            break;
        case 9:
            sp.userLowCut = std::min(sp.userLowCut, 20000u);
            sp.userHighCut = std::max(sp.userHighCut, u32(i64(std::nearbyint(u.y))));
            break;
        default:
            break;
    }
}

// The insert's events (0x5CC0D0): 0 init (0x5CC160), 1 update, 2 stop (0x5CC320), 4 start
// (0x5CC2F0); then the state's step: 1 live (0x5CBF30), 2 moving (0x5CBED0), 3 held (apply
// only), 0 / 4 nothing.
void System::userEvent(Instance& inst, SetPlay& sp, UserState& u, int event) {
    const Insert& in = *u.in;
    auto cit = curves_.find(in.curveKey);
    if (cit == curves_.end() || !cit->second) return;
    const LyN::K3D::Curve& c = *cit->second;

    // 0x5CC650: y from v (smoothed) within the curve's x range; out of range by the flags.
    auto evaluate = [&](f32& v) {
        const f32 lo = c.minX, hi = c.maxX, span = hi - lo;
        if (v <= hi && lo <= v) {
            u.y = c.evaluate(v);
            return;
        }

        const f32 bound = v <= hi ? lo : hi;
        if (in.flags & Insert::kUserClamp) {
            v = bound;
            u.y = c.evaluate(v);
            return;
        }

        if ((in.flags & Insert::kUserWrap) && span > 0) {
            if (v < lo) {
                do v += span;
                while (v < lo);
            } else {
                do v -= span;
                while (v > hi);
            }

            u.y = c.evaluate(v);
            return;
        }

        if (in.flags & Insert::kUserHold) {
            v = bound;
            u.y = c.evaluate(v);
            u.state = 3;
            return;
        }

        if (!(in.flags & Insert::kUserMove)) {
            u.state = 0;
            return;
        }

        v = (in.goal - u.y) / in.rate;
        u.state = 2;
    };

    switch (event) {
        case 0: {  // init: the source's value, clamped to the curve, and its y
            const u32 source = in.userSource();
            u.x = source == 1 ? 0.0f : userSource(inst, sp, u);
            u.x = std::min(std::max(u.x, c.minX), c.maxX);
            u.y = c.evaluate(u.x);

            break;
        }
        case 2:  // stop
            if (in.flags & Insert::kUserStopReset) {
                u.state = 0;
                if (in.flags & Insert::kUserStopToMin) {
                    u.x = c.minX;
                    u.y = c.evaluate(c.minX);
                }

                if (in.flags & Insert::kUserStopState4) {
                    u.state = 4;
                    return;
                }
            } else if ((in.flags & Insert::kUserLiveOnStop) && (u.state == 0 || u.state == 2 || u.state == 3)) {
                u.state = 1;
            }

            break;
        case 4:  // start
            if ((in.flags & Insert::kUserLiveOnStart) && (u.state == 0 || u.state == 2 || u.state == 3)) u.state = 1;
            break;
        default:
            break;
    }

    switch (u.state) {
        case 1: {  // live (0x5CBF30)
            if (in.userSource() == 0x33) {
                // 0x5CC3A0: the distance to each micro, unsmoothed; one micro here.
                u.x = userSource(inst, sp, u);
                evaluate(u.x);
                userApply(sp, u);

                break;
            }

            u.x = in.userSource() == 1 ? u.x + dt_ : userSource(inst, sp, u);
            u.s += (u.x - u.s) * in.smooth;
            evaluate(u.s);
            if (u.state != 0) userApply(sp, u);

            break;
        }
        case 2:  // moving to the goal at `rate` per second (0x5CBED0)
            u.y += dt_ * in.rate;
            if ((in.rate > 0 && in.goal <= u.y) || (in.rate < 0 && u.y <= in.goal)) {
                u.state = 3;
                u.y = in.goal;
            }

            userApply(sp, u);
            break;
        case 3:
            userApply(sp, u);
            break;
        default:
            break;
    }
}

// 0x5F6C10 (random_draws.cpp): the last draw belongs to the resource, not to a playing voice
f32 System::resourcePitchDraw(const Insert& in) {
    f32& last = pitchLast_.try_emplace(&in, 1.0f).first->second;  // 0x5F6AD0
    const f32 value = pitchDraw(in, last, Gear::randomTable());
    last = value;
    return in.pitchRatio * value;
}

// 0x5F44E0 for the one micro: the instance's pitch moves by the Doppler factor of the micro's and the source's
// velocities along the line between them, and the relative speed may add a volume (a curve in dB).
//   d = source - micro; L = |d|; rel = micro velocity - source velocity; dot = rel . d
//   factor = clamp(F x dot / (300 L - micro velocity . d) x SND_Doppler + 1, min, max)
//   or, with the radial curve, factor = curve(dot / L)
//   volume += round(100 x curve(+-|rel|)) mB, the sign that of dot
void System::applyDoppler(Instance& inst, SetPlay& sp, const Insert& in) {
    // The exe takes the instance's +0x3C as the source whatever it is; an instance without a position (a sound of
    // the menus) is [I] taken to have none to move relative to
    if (!inst.params.positioned) return;
    const Gear::Vec3 d = soundPosition(inst, sp) - listener_.position;
    const f32 length = Gear::length(d);
    f32 factor = 1.0f;
    f32 speed = 0.0f;

    if (length >= 1e-5f) {
        const Gear::Vec3 rel = micVelocity_ - sp.velocity;
        const f32 along = Gear::dot(rel, d);
        speed = Gear::length(rel);
        if (along < 0.0f) speed = -speed;
        if (!in.dopplerCurve) {
            const f32 denominator = length * 300.0f - Gear::dot(micVelocity_, d);
            const f32 ratio = denominator != 0.0f ? along / denominator : 1.0f;
            factor = in.dopplerFactor * ratio * config_.doppler + 1.0f;
            if (factor < in.dopplerMin) factor = in.dopplerMin;
            if (in.dopplerMax < factor) factor = in.dopplerMax;
        } else if (const auto c = curve(in.dopplerCurve)) {
            factor = c->evaluate(along / length);
        }
    }

    sp.pitch = std::clamp(factor * sp.pitch, 0.001f, 20.0f);
    if (in.dopplerVolumeCurve) {
        if (const auto c = curve(in.dopplerVolumeCurve))
            sp.userMb += std::max<Millibel>(kSilence, roundAway(c->evaluate(speed) * 100.0f));
    }
}

// 0x5F5890 and 0x5F5AD0 for the one micro: the cone's axis is the insert's orientation in the emitter's rotation
// (normalised); the cosine of the angle between it and the direction to the micro goes through 0x5F5E30:
//   inside the inner cosine the curves' first values (0 mB, 20 kHz without curves), outside the outer one their last
//   (-10000 mB, 50 Hz), between them the curves at the fraction of the way out (-10000 t mB, (1 - t) x 20 kHz)
// The volume is added to the voice; a filter curve sets the low-pass (the lower wins).
void System::applyCone(Instance& inst, SetPlay& sp, const Insert& in) {
    if (!inst.params.positioned) return;  // [I] as applyDoppler
    const auto& axes = inst.params.axes;
    const Gear::Vec3 o{in.coneOrientation[0], in.coneOrientation[1], in.coneOrientation[2]};
    Gear::Vec3 axis = axes[0] * o.x + axes[1] * o.y + axes[2] * o.z;
    const f32 axisLength = Gear::length(axis);

    axis = axisLength != 0.0f ? axis * (1.0f / axisLength) : Gear::Vec3{};
    const Gear::Vec3 toMicro = listener_.position - soundPosition(inst, sp);
    const f32 length = Gear::length(toMicro);
    const f32 cosine = length > 1e-7f ? Gear::dot(axis, toMicro * (1.0f / length)) : 1.0f;
    const auto volumeCurve = in.coneVolumeCurve ? curve(in.coneVolumeCurve) : nullptr;
    const auto filterCurve = in.coneFilterCurve ? curve(in.coneFilterCurve) : nullptr;
    auto atMb = [](const LyN::K3D::Curve& c, f32 x) { return roundAway(c.evaluate(x) * 100.0f); };
    auto atHz = [](const LyN::K3D::Curve& c, f32 x) { return i32(std::nearbyint(c.evaluate(x))); };
    auto held = [](const LyN::K3D::Curve& c, f32 x) { return std::min(std::max(x, c.minX), c.maxX); };
    Millibel volume;
    i32 frequency;
    const f32 inside = cosine - in.coneInner;

    if (inside >= 0.0f) {
        volume = volumeCurve ? atMb(*volumeCurve, volumeCurve->minX) : 0;
        frequency = filterCurve ? atHz(*filterCurve, filterCurve->minX) : 20000;
    } else if (cosine < in.coneOuter) {
        volume = volumeCurve ? atMb(*volumeCurve, volumeCurve->maxX) : -10000;
        frequency = filterCurve ? atHz(*filterCurve, filterCurve->maxX) : 50;
    } else {
        const f32 t = inside / (in.coneOuter - in.coneInner);
        volume = volumeCurve ? atMb(*volumeCurve, held(*volumeCurve, t)) : roundAway(t * -10000.0f);
        frequency =
            filterCurve ? atHz(*filterCurve, held(*filterCurve, t)) : i32(std::nearbyint((1.0f - t) * 20000.0f));
    }

    sp.userMb += volume;
    if (filterCurve) sp.userLowCut = std::min(sp.userLowCut, u32(std::max(frequency, 0)));
}

void System::updateUsers(Instance& inst, SetPlay& sp, int event) {
    // +0x24 / +0x28 and the cutoffs +0x30 / +0x34 are rebuilt every update (0x5D5390 resets them to
    // 0, 1, 20 kHz and 50 Hz; the high-pass's 50 counts only in a high-pass mode, so 0 here)
    sp.userMb = 0;
    sp.userChannelMb.fill(0);
    sp.userSendMb.fill(0);
    sp.userPanAll.reset();
    sp.userPanChannel.fill(std::nullopt);
    sp.pitch = 1;
    sp.userLowCut = 20000;
    sp.userHighCut = 0;
    if (!sp.set) return;
    if (event == 0) sp.pitchDraws.clear();
    size_t userIndex = 0, pitchIndex = 0;

    for (const Insert& in : sp.set->inserts) {
        // 0x5C81A0 dispatches in resource order. Type 1 accepts only events 0/1
        // (0x5F6AA0 flags 3); 0x5F6B90 stores once, then multiplies and clamps.
        if (in.type == Insert::kPitch) {
            if (event == 0)
                sp.pitchDraws.push_back(resourcePitchDraw(in));
            else if (event == 1 && pitchIndex < sp.pitchDraws.size())
                sp.pitch = std::clamp(sp.pitch * sp.pitchDraws[pitchIndex], 0.001f, 20.0f);
            ++pitchIndex;
        } else if (in.type == Insert::kDoppler) {
            if (event == 1) applyDoppler(inst, sp, in);
        } else if (in.type == Insert::kCone) {
            if (event == 1) applyCone(inst, sp, in);
        } else if (in.type == Insert::kPan) {
            if (event == 0) panDraw(sp, in);
        } else if (userIndex < sp.users.size() && sp.users[userIndex].in == &in) {
            userEvent(inst, sp, sp.users[userIndex++], event);
        }
    }
}

void System::signalsStart(SetPlay& sp) {
    // 0x5F6DA0 event 4: each signal insert's id is raised on its mask's tracks
    if (!sp.set) return;
    for (size_t i = 0; i < sp.set->inserts.size(); ++i) {
        const Insert& in = sp.set->inserts[i];
        if (in.type == Insert::kSignal) signals_.add({&sp, i}, in.signalTracks, in.signalId);
    }

    sp.signalsRaised = true;
}

void System::signalsEnd(SetPlay& sp) {
    // 0x5F6DA0 event 5, sent by the set instance's release 0x5C83C0 (to the inserts whose flags take bit 5):
    // when the instance finishes (0x5C87A0 moves it to state 2), is destroyed (0x5C72B0), is stopped at once
    // (0x5C7900) or is started again (0x5C7980)
    if (!sp.signalsRaised || !sp.set) return;
    for (size_t i = 0; i < sp.set->inserts.size(); ++i) {
        const Insert& in = sp.set->inserts[i];
        if (in.type == Insert::kSignal) signals_.remove({&sp, i}, in.signalTracks, in.signalId);
    }

    sp.signalsRaised = false;
}

}  // namespace LyN::Sound
