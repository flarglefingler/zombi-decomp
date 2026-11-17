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

// SLibSystemUsers (source): the inserts of a set play, the part of the sound system that changes a set's level,
// pitch and filter while it plays. The groups, in file order:
//   fade                                  the fade-in / fade-out inserts (types 3 and 4) as a level in mB
//   userSource, userApply, userEvent      the user ("RTPC") inserts: the value read, put onto its target, its events
//   resourcePitchDraw                     the pitch insert's draw (type 1), kept with the resource
//   applyDoppler, applyCone               the Doppler insert (type 2) and the cone insert (type 26)
//   updateUsers                           one call of all the inserts of a set, in resource order
//   signalsStart, signalsEnd              the signal inserts (type 29) raised while a set plays
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 1340 to 1718 of the old file.

namespace LyN::Sound {

namespace {

// ---- The user inserts' sources (the flags' byte 0, 0x5CC3A0 and its neighbours) ----
constexpr u32 kUserSourceTime = 1;                 // the time since the start, accumulated per update
constexpr u32 kUserSourceSpeed = 2;                // the instance's speed (its position's change per second)
constexpr u32 kUserSourceInstanceParamFirst = 3;   // 3..18: instance parameter 0..15 (+0xDC)
constexpr u32 kUserSourceInstanceParamCount = 16;  // the instance's parameters
constexpr u32 kUserSourceGlobalParamFirst = 0x13;  // 0x13..0x32: global parameter 0..31
constexpr u32 kUserSourceGlobalParamCount = 32;    // the global parameters
constexpr u32 kUserSourceDistance = 0x33;          // the distance to the listener (0x5CC3A0)

// ---- The user inserts' targets (the flags' byte 1, 0x5CB710) ----
constexpr u32 kUserTargetVolume = 1;         // +0x24 += round(y * 100) mB
constexpr u32 kUserTargetPitch = 2;          // +0x28 *= y
constexpr u32 kUserTargetPan = 3;            // the pan coordinate (0x5E1DF0 / 0x5E1D30)
constexpr u32 kUserTargetAuxSendFirst = 5;   // 5..8: the four aux sends' levels (+0x150..+0x15C)
constexpr u32 kUserTargetAuxSendLast = 8;    // the last of the four aux sends
constexpr u32 kUserTargetHighCut = 9;        // the high-pass frequency (+0x34)
constexpr u32 kUserTargetLowCut = 0x11;      // the low-pass frequency (+0x30)
constexpr u32 kInsertChannelMask = 0x1FF;    // mu_InsertFlag's per-channel mask: the low 9 bits (Set.h)
constexpr u32 kMultichannelMinChannels = 2;  // a mask selects channels only on a source of 2 or more channels

// ---- A user insert's state (+0x08, 0x5CBF30 / 0x5CBED0) ----
constexpr int kUserStateInactive = 0;
constexpr int kUserStateLive = 1;    // 0x5CBF30
constexpr int kUserStateMoving = 2;  // towards the goal at `rate` per second (0x5CBED0)
constexpr int kUserStateHeld = 3;    // the value is applied, nothing else moves
constexpr int kUserStateParked = 4;

// ---- The insert events (0x5CC0D0 and 0x5F6DA0) ----
constexpr int kUserEventInit = 0;    // 0x5CC160
constexpr int kUserEventUpdate = 1;  // once per update
constexpr int kUserEventStop = 2;    // 0x5CC320
constexpr int kUserEventStart = 4;   // 0x5CC2F0

// ---- Levels, pitch and filters ----
constexpr f32 kMillibelPerDecibel = 100.0f;     // curves give dB, the level register counts mB
constexpr f32 kFadeFloorDb = -100.0f;           // a fade without its curve: linear from -100 dB to 0
constexpr f32 kPitchFactorMin = 0.001f;         // the pitch factor's clamp (0x5F6B90, 0x5F44E0)
constexpr f32 kPitchFactorMax = 20.0f;          //   (the same clamp, upper end)
constexpr u32 kFilterOpenHz = 20000;            // the low-pass fully open: 20 kHz
constexpr i32 kFilterClosedHz = 50;             // the cone's outer low-pass: 50 Hz
constexpr f32 kDopplerReferenceSpeed = 300.0f;  // 0x5F44E0: the 300 in `300 L - micro velocity . d`

}  // namespace

// ---- Inserts ----

// Fade in / out inserts (types 3 and 4): a curve over the insert's duration giving dB
// (In_FastExp.crv / Out_FastExp.crv: x 0..1, y -100..0 dB; 2 s), added as round(y * 100) mB.
// Without its curve a fade is linear in dB.
Millibel System::fade(const Instance& inst, const SetPlay& sp) const {
    if (!sp.set) return 0;

    i64 fadeMb = 0;

    auto dbAt = [&](const Insert& insert, f32 t, bool fadingOut) {
        t = std::clamp(t, 0.0f, 1.0f);

        auto curveIt = curves_.find(insert.curveKey);
        if (curveIt == curves_.end() || !curveIt->second) return fadingOut ? kFadeFloorDb * t : kFadeFloorDb * (1 - t);

        const LyN::K3D::Curve& fadeCurve = *curveIt->second;

        return fadeCurve.evaluate(fadeCurve.minX + (fadeCurve.maxX - fadeCurve.minX) * t);
    };

    if (const Insert* fadeIn = sp.set->insert(Insert::kFadeIn);
        fadeIn && fadeIn->duration > 0 && inst.age < fadeIn->duration) {
        fadeMb += roundAway(dbAt(*fadeIn, inst.age / fadeIn->duration, false) * kMillibelPerDecibel);
    }

    if ((inst.stopping && inst.stopDuration > 0) || (sp.groupStopping && sp.groupStopDuration > 0)) {
        if (const Insert* fadeOut = sp.set->insert(Insert::kFadeOut); fadeOut && fadeOut->duration > 0) {
            const f32 age = inst.stopping ? inst.stopAge : sp.groupStopAge;
            fadeMb += roundAway(dbAt(*fadeOut, age / fadeOut->duration, true) * kMillibelPerDecibel);
        }
    }

    return clampMb(fadeMb);
}

// User inserts (types 8..23, "RTPC"). The source's value (flags byte 0): 1 time since the
// start (accumulated per update), 2 the speed of the instance (|+0x78|, its position's change
// per second: an instance following the player moves with it), 0x33 the distance to the
// listener, 3..18 instance parameter 0..15 (+0xDC), 0x13..0x32 global parameter 0..31.
f32 System::userSource(const Instance& inst, const SetPlay& sp, const UserState& user) const {
    const u32 source = user.in->userSource();

    if (source == kUserSourceSpeed) return Gear::length(sp.velocity);

    if (source == kUserSourceDistance)
        return inst.params.positioned ? Gear::length(soundPosition(inst, sp) - listener_.position) : 0.0f;

    if (source - kUserSourceInstanceParamFirst < kUserSourceInstanceParamCount)
        return inst.instanceParams[source - kUserSourceInstanceParamFirst];

    if (source - kUserSourceGlobalParamFirst < kUserSourceGlobalParamCount)
        return gameParams_[source - kUserSourceGlobalParamFirst];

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
void System::userApply(SetPlay& sp, const UserState& user) {
    switch (user.in->userTarget()) {
        case kUserTargetVolume: {
            const Millibel change = roundAway(user.y * kMillibelPerDecibel);
            const u32 mask = user.in->insertFlag & kInsertChannelMask;

            // 0x5CB710: channel count >= 2 and a nonzero insert mask sends
            // the gain to 0x5E1B70 once per selected channel. The unmasked
            // branch adds to the set's common +0x24 instead.
            if (!sp.tracks.empty() && sp.tracks.front().channels >= kMultichannelMinChannels && mask) {
                for (u32 channel = 0; channel < sp.userChannelMb.size(); ++channel) {
                    if (mask & (1u << channel)) sp.userChannelMb[channel] += change;
                }
            } else {
                sp.userMb += change;
            }

            break;
        }
        case kUserTargetPitch:
            sp.pitch *= user.y;
            break;
        case kUserTargetPan: {
            // 0x5CB710: pan coordinate 0. Unmasked, every source channel's value (0x5E1DF0: clamped by the pan
            // code); with a mask on a multichannel source, the masked channels' own (0x5E1D30, clamped to -1..1)
            const u32 mask = user.in->insertFlag & kInsertChannelMask;

            if (!sp.tracks.empty() && sp.tracks.front().channels >= kMultichannelMinChannels && mask) {
                for (u32 channel = 0; channel < sp.userPanChannel.size(); ++channel) {
                    if (mask & (1u << channel)) sp.userPanChannel[channel] = std::clamp(user.y, -1.0f, 1.0f);
                }
            } else {
                sp.userPanAll = user.y;
            }

            break;
        }
        case kUserTargetAuxSendFirst:
        case kUserTargetAuxSendFirst + 1:
        case kUserTargetAuxSendFirst + 2:
        case kUserTargetAuxSendLast:
            // The four aux sends' levels (+0x150..+0x15C, round(y x 100) mB): only for an unmasked insert (or a
            // single channel); a masked one on several channels has no case for them in 0x5CB710
            if (!(sp.tracks.size() && sp.tracks.front().channels >= kMultichannelMinChannels &&
                  (user.in->insertFlag & kInsertChannelMask)))
                sp.userSendMb[user.in->userTarget() - kUserTargetAuxSendFirst] +=
                    roundAway(user.y * kMillibelPerDecibel);

            break;
        case kUserTargetLowCut:
            sp.userLowCut = std::min(sp.userLowCut, u32(i64(std::nearbyint(user.y))));
            break;
        case kUserTargetHighCut:
            sp.userLowCut = std::min(sp.userLowCut, kFilterOpenHz);
            sp.userHighCut = std::max(sp.userHighCut, u32(i64(std::nearbyint(user.y))));
            break;
        default:
            break;
    }
}

// The insert's events (0x5CC0D0): 0 init (0x5CC160), 1 update, 2 stop (0x5CC320), 4 start
// (0x5CC2F0); then the state's step: 1 live (0x5CBF30), 2 moving (0x5CBED0), 3 held (apply
// only), 0 / 4 nothing.
void System::userEvent(Instance& inst, SetPlay& sp, UserState& user, int event) {
    const Insert& insert = *user.in;

    auto curveIt = curves_.find(insert.curveKey);
    if (curveIt == curves_.end() || !curveIt->second) return;

    const LyN::K3D::Curve& valueCurve = *curveIt->second;

    // 0x5CC650: y from the value (smoothed) within the curve's x range; out of range by the flags.
    auto evaluateInRange = [&](f32& value) {
        const f32 low = valueCurve.minX;
        const f32 high = valueCurve.maxX;
        const f32 span = high - low;

        if (value <= high && low <= value) {
            user.y = valueCurve.evaluate(value);
            return;
        }

        const f32 bound = value <= high ? low : high;

        if (insert.flags & Insert::kUserClamp) {
            value = bound;
            user.y = valueCurve.evaluate(value);
            return;
        }

        if ((insert.flags & Insert::kUserWrap) && span > 0) {
            if (value < low) {
                do {
                    value += span;
                } while (value < low);
            } else {
                do {
                    value -= span;
                } while (value > high);
            }

            user.y = valueCurve.evaluate(value);
            return;
        }

        if (insert.flags & Insert::kUserHold) {
            value = bound;
            user.y = valueCurve.evaluate(value);
            user.state = kUserStateHeld;
            return;
        }

        if (!(insert.flags & Insert::kUserMove)) {
            user.state = kUserStateInactive;
            return;
        }

        value = (insert.goal - user.y) / insert.rate;
        user.state = kUserStateMoving;
    };

    switch (event) {
        case kUserEventInit: {  // init: the source's value, clamped to the curve, and its y
            const u32 source = insert.userSource();

            user.x = source == kUserSourceTime ? 0.0f : userSource(inst, sp, user);
            user.x = std::min(std::max(user.x, valueCurve.minX), valueCurve.maxX);
            user.y = valueCurve.evaluate(user.x);

            break;
        }
        case kUserEventStop:  // stop
            if (insert.flags & Insert::kUserStopReset) {
                user.state = kUserStateInactive;

                if (insert.flags & Insert::kUserStopToMin) {
                    user.x = valueCurve.minX;
                    user.y = valueCurve.evaluate(valueCurve.minX);
                }

                if (insert.flags & Insert::kUserStopState4) {
                    user.state = kUserStateParked;
                    return;
                }
            } else if ((insert.flags & Insert::kUserLiveOnStop) &&
                       (user.state == kUserStateInactive || user.state == kUserStateMoving ||
                        user.state == kUserStateHeld)) {
                user.state = kUserStateLive;
            }

            break;
        case kUserEventStart:  // start
            if ((insert.flags & Insert::kUserLiveOnStart) &&
                (user.state == kUserStateInactive || user.state == kUserStateMoving || user.state == kUserStateHeld))
                user.state = kUserStateLive;

            break;
        default:
            break;
    }

    switch (user.state) {
        case kUserStateLive: {  // live (0x5CBF30)
            if (insert.userSource() == kUserSourceDistance) {
                // 0x5CC3A0: the distance to each micro, unsmoothed; one micro here.
                user.x = userSource(inst, sp, user);
                evaluateInRange(user.x);
                userApply(sp, user);

                break;
            }

            user.x = insert.userSource() == kUserSourceTime ? user.x + dt_ : userSource(inst, sp, user);
            user.s += (user.x - user.s) * insert.smooth;
            evaluateInRange(user.s);

            if (user.state != kUserStateInactive) userApply(sp, user);

            break;
        }
        case kUserStateMoving:  // moving to the goal at `rate` per second (0x5CBED0)
            user.y += dt_ * insert.rate;

            if ((insert.rate > 0 && insert.goal <= user.y) || (insert.rate < 0 && user.y <= insert.goal)) {
                user.state = kUserStateHeld;
                user.y = insert.goal;
            }

            userApply(sp, user);
            break;
        case kUserStateHeld:
            userApply(sp, user);
            break;
        default:
            break;
    }
}

// 0x5F6C10 (random_draws.cpp): the last draw belongs to the resource, not to a playing voice
f32 System::resourcePitchDraw(const Insert& insert) {
    f32& last = pitchLast_.try_emplace(&insert, 1.0f).first->second;  // 0x5F6AD0
    const f32 value = pitchDraw(insert, last, Gear::randomTable());

    last = value;

    return insert.pitchRatio * value;
}

// 0x5F44E0 for the one micro: the instance's pitch moves by the Doppler factor of the micro's and the source's
// velocities along the line between them, and the relative speed may add a volume (a curve in dB).
//   d = source - micro; L = |d|; rel = micro velocity - source velocity; dot = rel . d
//   factor = clamp(F x dot / (300 L - micro velocity . d) x SND_Doppler + 1, min, max)
//   or, with the radial curve, factor = curve(dot / L)
//   volume += round(100 x curve(+-|rel|)) mB, the sign that of dot
// In the code: d is sourceOffset, L is length, rel is relativeVelocity, dot is along, F is insert.dopplerFactor.
void System::applyDoppler(Instance& inst, SetPlay& sp, const Insert& insert) {
    // The exe takes the instance's +0x3C as the source whatever it is; an instance without a position (a sound of
    // the menus) is [I] taken to have none to move relative to
    if (!inst.params.positioned) return;

    const Gear::Vec3 sourceOffset = soundPosition(inst, sp) - listener_.position;
    const f32 length = Gear::length(sourceOffset);
    f32 factor = 1.0f;
    f32 speed = 0.0f;

    if (length >= 1e-5f) {
        const Gear::Vec3 relativeVelocity = micVelocity_ - sp.velocity;
        const f32 along = Gear::dot(relativeVelocity, sourceOffset);

        speed = Gear::length(relativeVelocity);
        if (along < 0.0f) speed = -speed;

        if (!insert.dopplerCurve) {
            const f32 denominator = length * kDopplerReferenceSpeed - Gear::dot(micVelocity_, sourceOffset);
            const f32 ratio = denominator != 0.0f ? along / denominator : 1.0f;

            factor = insert.dopplerFactor * ratio * config_.doppler + 1.0f;
            if (factor < insert.dopplerMin) factor = insert.dopplerMin;
            if (insert.dopplerMax < factor) factor = insert.dopplerMax;
        } else if (const auto radialCurve = curve(insert.dopplerCurve)) {
            factor = radialCurve->evaluate(along / length);
        }
    }

    sp.pitch = std::clamp(factor * sp.pitch, kPitchFactorMin, kPitchFactorMax);

    if (insert.dopplerVolumeCurve) {
        if (const auto volumeCurve = curve(insert.dopplerVolumeCurve))
            sp.userMb += std::max<Millibel>(kSilence, roundAway(volumeCurve->evaluate(speed) * kMillibelPerDecibel));
    }
}

// 0x5F5890 and 0x5F5AD0 for the one micro: the cone's axis is the insert's orientation in the emitter's rotation
// (normalised); the cosine of the angle between it and the direction to the micro goes through 0x5F5E30:
//   inside the inner cosine the curves' first values (0 mB, 20 kHz without curves), outside the outer one their last
//   (-10000 mB, 50 Hz), between them the curves at the fraction of the way out (-10000 t mB, (1 - t) x 20 kHz)
// The volume is added to the voice; a filter curve sets the low-pass (the lower wins).
void System::applyCone(Instance& inst, SetPlay& sp, const Insert& insert) {
    if (!inst.params.positioned) return;  // [I] as applyDoppler

    const auto& axes = inst.params.axes;
    const Gear::Vec3 orientation{insert.coneOrientation[0], insert.coneOrientation[1], insert.coneOrientation[2]};
    Gear::Vec3 axis = axes[0] * orientation.x + axes[1] * orientation.y + axes[2] * orientation.z;
    const f32 axisLength = Gear::length(axis);

    axis = axisLength != 0.0f ? axis * (1.0f / axisLength) : Gear::Vec3{};

    const Gear::Vec3 toMicro = listener_.position - soundPosition(inst, sp);
    const f32 length = Gear::length(toMicro);
    const f32 cosine = length > 1e-7f ? Gear::dot(axis, toMicro * (1.0f / length)) : 1.0f;
    const auto volumeCurve = insert.coneVolumeCurve ? curve(insert.coneVolumeCurve) : nullptr;
    const auto filterCurve = insert.coneFilterCurve ? curve(insert.coneFilterCurve) : nullptr;

    auto atMb = [](const LyN::K3D::Curve& coneCurve, f32 x) {
        return roundAway(coneCurve.evaluate(x) * kMillibelPerDecibel);
    };

    auto atHz = [](const LyN::K3D::Curve& coneCurve, f32 x) { return i32(std::nearbyint(coneCurve.evaluate(x))); };
    auto held = [](const LyN::K3D::Curve& coneCurve, f32 x) {
        return std::min(std::max(x, coneCurve.minX), coneCurve.maxX);
    };

    Millibel volume;
    i32 frequency;
    const f32 inside = cosine - insert.coneInner;

    if (inside >= 0.0f) {
        volume = volumeCurve ? atMb(*volumeCurve, volumeCurve->minX) : 0;
        frequency = filterCurve ? atHz(*filterCurve, filterCurve->minX) : i32(kFilterOpenHz);
    } else if (cosine < insert.coneOuter) {
        volume = volumeCurve ? atMb(*volumeCurve, volumeCurve->maxX) : kSilence;
        frequency = filterCurve ? atHz(*filterCurve, filterCurve->maxX) : kFilterClosedHz;
    } else {
        const f32 t = inside / (insert.coneOuter - insert.coneInner);

        volume = volumeCurve ? atMb(*volumeCurve, held(*volumeCurve, t)) : roundAway(t * f32(kSilence));
        frequency = filterCurve ? atHz(*filterCurve, held(*filterCurve, t))
                                : i32(std::nearbyint((1.0f - t) * f32(kFilterOpenHz)));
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
    sp.userLowCut = kFilterOpenHz;
    sp.userHighCut = 0;

    if (!sp.set) return;

    if (event == kUserEventInit) sp.pitchDraws.clear();

    size_t userIndex = 0;
    size_t pitchIndex = 0;

    for (const Insert& insert : sp.set->inserts) {
        // 0x5C81A0 dispatches in resource order. Type 1 accepts only events 0/1
        // (0x5F6AA0 flags 3); 0x5F6B90 stores once, then multiplies and clamps.
        if (insert.type == Insert::kPitch) {
            if (event == kUserEventInit)
                sp.pitchDraws.push_back(resourcePitchDraw(insert));
            else if (event == kUserEventUpdate && pitchIndex < sp.pitchDraws.size())
                sp.pitch = std::clamp(sp.pitch * sp.pitchDraws[pitchIndex], kPitchFactorMin, kPitchFactorMax);

            ++pitchIndex;
        } else if (insert.type == Insert::kDoppler) {
            if (event == kUserEventUpdate) applyDoppler(inst, sp, insert);
        } else if (insert.type == Insert::kCone) {
            if (event == kUserEventUpdate) applyCone(inst, sp, insert);
        } else if (insert.type == Insert::kPan) {
            if (event == kUserEventInit) panDraw(sp, insert);
        } else if (userIndex < sp.users.size() && sp.users[userIndex].in == &insert) {
            userEvent(inst, sp, sp.users[userIndex++], event);
        }
    }
}

void System::signalsStart(SetPlay& sp) {
    // 0x5F6DA0 event 4: each signal insert's id is raised on its mask's tracks
    if (!sp.set) return;

    for (size_t i = 0; i < sp.set->inserts.size(); ++i) {
        const Insert& insert = sp.set->inserts[i];
        if (insert.type == Insert::kSignal) signals_.add({&sp, i}, insert.signalTracks, insert.signalId);
    }

    sp.signalsRaised = true;
}

void System::signalsEnd(SetPlay& sp) {
    // 0x5F6DA0 event 5, sent by the set instance's release 0x5C83C0 (to the inserts whose flags take bit 5):
    // when the instance finishes (0x5C87A0 moves it to state 2), is destroyed (0x5C72B0), is stopped at once
    // (0x5C7900) or is started again (0x5C7980)
    if (!sp.signalsRaised || !sp.set) return;

    for (size_t i = 0; i < sp.set->inserts.size(); ++i) {
        const Insert& insert = sp.set->inserts[i];
        if (insert.type == Insert::kSignal) signals_.remove({&sp, i}, insert.signalTracks, insert.signalId);
    }

    sp.signalsRaised = false;
}

}  // namespace LyN::Sound
