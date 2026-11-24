#include "Sound/SLib/Mixer/AuxBus.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>

#include "Gear/Logging/DebugSwitches.h"

// SLib's auxiliary buses (AuxBus.h): the preset blending and comparison, the bus (snapshot selection, group sends and
// the effect transition, 0x5DDF90) and the two effect models.
//   AuxBus         begin / contribute / groupSend / update: the bus of one aux slot, and the type-0 echo it leaves.
//   Echo           a feedback delay line (the FXEcho model).
//   Reverb         a pre-delay and four damped feedback combs per side (the room reverb model).
// Was: AuxBus.cpp (AuxBus), Echo.cpp (Echo), Reverb.cpp (Reverb).
// Docs: docs/deviations.md (11: the effects are functional models), docs/formats/sound.md (Environmental processing).

namespace LyN::Sound {

namespace {

using Preset = SceneMix::ReverbPreset;

// The effect classes of a preset (Preset::type: the slot's effect class, 0x5EBE20)
constexpr u32 kEffectEcho = 0;    // 0x5EC5B0, XAPOFX's FXEcho
constexpr u32 kEffectReverb = 1;  // the room reverb
constexpr u32 kEffectNone = 3;    // 0x5F7860: the project mix's class, no effect

// The preset's words (SceneMix::ReverbPreset::words): 0 and 1 are integers (the level in mB, the reflections delay),
// 2..4 pack twelve byte parameters, 5..12 are floats (0x5ED0A7..0x5ED178)
constexpr size_t kFirstPackedWord = 2;
constexpr size_t kFirstFloatWord = 5;
constexpr u32 kBitsPerByte = 8;
constexpr u32 kBitsPerWord = 32;
constexpr u32 kByteMask = 255;

// The tolerance of 0x5ED330's float comparisons
constexpr f32 kPresetFloatTolerance = 1e-07f;

// The weight below which a snapshot adds no preset (0x5DE740) and the one the weight is held to
constexpr f32 kMinPresetWeight = 1e-5f;

// A group send's flag bits (0x5DFB20, 0x5DFEA0): bit 0, an override that replaces the sends below it by priority
// instead of adding; bit 1 [I], the send's own level without the group's (the "relative" sends of
// the comment in contribute)
constexpr u32 kSendOverride = 1;
constexpr u32 kSendRelative = 2;

// The deepest group tree groupSend walks, and the output id from which a group's output is the device, not a group
constexpr u32 kMaxGroupDepth = 64;
constexpr u32 kDeviceOutputBase = 0x80000000u;

// An update without a transition curve moves its fade or its blend by this much (0x5DE5A0 / 0x5DE6B0 / 0x5DE620:
// "really is 0.1 per update, rather than dt")
constexpr f32 kFallbackStepPerUpdate = 0.1f;

// The time below which the swap state counts as its first update
constexpr f32 kSwapFirstUpdateLimit = 1e-07f;

// The echo (0x5D73B0): the delay in seconds goes to ms, clamped to 1..2000 ms, the feedback to 0..1
constexpr f32 kEchoMillisecondsPerSecond = 1000.0f;
constexpr f32 kEchoMinDelayMs = 1.0f;
constexpr f32 kEchoMaxDelayMs = 2000.0f;
constexpr f32 kSecondsPerMillisecond = 0.001f;

// The reverb model's parameter ranges and constants. The mapping from the preset's parameters to a delay network is
// ours (docs/deviations.md 11), so the constants of the network are [I]; the ranges are what the model accepts.
// A bound given to std::clamp is written f32(kName): the reference parameters would otherwise take the constant's
// address (a select between two constants in memory) and the compiled code changes.
constexpr f32 kRoomSizeMin = 1.0f;
constexpr f32 kRoomSizeMax = 100.0f;
constexpr f32 kRoomSizeReference = 70.0f;  // a room of this size has the comb delays as listed
constexpr f32 kDensityMax = 100.0f;
constexpr f32 kDensityPerCent = 0.01f;
constexpr f32 kDecayMin = 0.1f;
constexpr f32 kDecayMax = 20.0f;
constexpr f32 kRoomLevelDbMin = -100.0f;  // the main level and the high-frequency level (up to 0 dB)
constexpr f32 kRoomLevelDbMax = 0.0f;
constexpr f32 kRoomGainDbMax = 20.0f;  // the reflections' and the reverb's gains (down to the same -100 dB)
constexpr f32 kFilterHzMin = 20.0f;
constexpr f32 kFilterHzMax = 20000.0f;
constexpr f32 kDampMin = 0.01f;
constexpr f32 kDampMax = 1.0f;
constexpr u32 kReflectionDelayMaxMs = 300;  // the preset's reflections delay, clamped
constexpr u32 kReverbDelayMaxMs = 85;       // the preset's reverb delay, clamped
constexpr u32 kMillisecondsPerSecond = 1000;
constexpr f32 kDecayEndGain = 0.001f;         // a comb falls to this (-60 dB) over the decay time
constexpr f32 kFeedbackBase = 0.75f;          // the comb feedback's share that does not depend on the density
constexpr f32 kFeedbackDensityShare = 0.25f;  // and the share that follows it
constexpr f32 kReflectionOutputGain = 0.7f;   // the reflections' share of an output sample
constexpr f32 kLateOutputGain = 0.25f;        // the late reverb's share of an output sample
constexpr f32 kDbToLogGain = 0.05f;           // dB / 20: the exponent of a gain of ten per twenty dB

// The comb delays, in seconds at the reference room size
constexpr f32 kCombDelaySeconds[4] = {0.031f, 0.037f, 0.041f, 0.047f};

// The pre-delay line holds half a second and each comb a quarter of a second
constexpr size_t kPredelayDivisor = 2;
constexpr size_t kCombDelayDivisor = 4;

f32 dbToGain(f32 db) { return std::pow(10.0f, db * kDbToLogGain); }

// The room reverb model's output level, raised by this many dB (the level is ours, not the exe's: XAudio2's reverb
// arithmetic is not in the exe). [I] Set by ear against the retail game on 2026-11-24: +12 first matched (+6, +18, +24 and
// +60 were tried); after longer play +12 was a little too loud, so the default is the middle value, +10 (docs/deviations.md
// 11 and 25; docs/sound_audit/gaps.md SA-024). 0 restores the level the model had before.
constexpr f32 kReverbOutputBoostDb = 10.0f;

// ZD_REVERB_BOOST_DB replaces it (a test or a comparison with another level)
f32 reverbBoostGain() {
    static const f32 gain = [] {
        const char* boost = Gear::switchGet("ZD_REVERB_BOOST_DB");

        return dbToGain(boost ? f32(std::atof(boost)) : kReverbOutputBoostDb);
    }();

    return gain;
}

// The index `count` samples behind the cursor in a ring of `size` (the cursor is below size and the count at most
// size - 1, so one subtraction wraps it: the same index as the modulo's, without a division per sample)
size_t ringBehind(size_t cursor, size_t count, size_t size) {
    const size_t at = cursor + size - std::min(count, size - 1);
    return at >= size ? at - size : at;
}

// The next index of a ring
size_t ringAdvance(size_t cursor, size_t size) { return cursor + 1 == size ? 0 : cursor + 1; }

// 0x5ECC90: wet mB round away from zero; unsigned delay and packed bytes truncate;
// the last eight words are floats, not integers (0x5ED0A7..0x5ED178).
Preset blendPreset(const Preset& first, f32 firstWeight, const Preset& second, f32 secondWeight) {
    Preset result;
    result.defined = true;
    result.type = first.type;
    if (first.type == kEffectEcho) {
        // 0x5EC690, the echo: the level rounded away from zero, the delay and the feedback weighted
        result.words[0] = u32(roundAway(f32(first.echoLevel()) * firstWeight + f32(second.echoLevel()) * secondWeight));
        result.words[1] = std::bit_cast<u32>(first.echoDelay() * firstWeight + second.echoDelay() * secondWeight);
        result.words[2] = std::bit_cast<u32>(first.echoFeedback() * firstWeight + second.echoFeedback() * secondWeight);

        return result;
    }

    result.words[0] = u32(roundAway(f32(first.wetLevel()) * firstWeight + f32(second.wetLevel()) * secondWeight));
    result.words[1] = u32(f32(first.words[1]) * firstWeight + f32(second.words[1]) * secondWeight);
    for (size_t word = kFirstPackedWord; word < kFirstFloatWord; ++word) {
        for (u32 shift = 0; shift < kBitsPerWord; shift += kBitsPerByte) {
            const f32 firstByte = f32((first.words[word] >> shift) & kByteMask);
            const f32 secondByte = f32((second.words[word] >> shift) & kByteMask);
            result.words[word] |= u32(u8(firstByte * firstWeight + secondByte * secondWeight)) << shift;
        }
    }

    for (size_t word = kFirstFloatWord; word < result.words.size(); ++word) {
        const f32 firstValue = std::bit_cast<f32>(first.words[word]);
        const f32 secondValue = std::bit_cast<f32>(second.words[word]);
        result.words[word] = std::bit_cast<u32>(firstValue * firstWeight + secondValue * secondWeight);
    }

    return result;
}

// 0x5ED330: exact integer/byte comparison, 1e-7 tolerance for the floats.
bool equalPreset(const Preset& first, const Preset& second) {
    if (first.type != second.type) return false;
    if (first.type == kEffectNone) return true;  // 0x5F7860: the no-effect class has nothing to compare
    if (first.type == kEffectEcho)               // 0x5EC7A0
        return first.words[0] == second.words[0] &&
               !(kPresetFloatTolerance < std::fabs(first.echoDelay() - second.echoDelay())) &&
               !(kPresetFloatTolerance < std::fabs(first.echoFeedback() - second.echoFeedback()));
    for (size_t word = 0; word < kFirstFloatWord; ++word)
        if (first.words[word] != second.words[word]) return false;
    for (size_t word = kFirstFloatWord; word < first.words.size(); ++word)
        if (std::fabs(std::bit_cast<f32>(first.words[word]) - std::bit_cast<f32>(second.words[word])) >
            kPresetFloatTolerance)
            return false;

    return true;
}

ReverbSettings roomSettings(const Preset& preset, f32 gain) {
    ReverbSettings room;
    room.enabled = preset.defined && preset.type == kEffectReverb;

    // 0x5ED500 / 0x5DE920 / 0x5DDE20: interpolate wet levels in mB, then add the
    // effect-instance fade (0x5DDF90). The DSP itself remains deviation 11.
    room.wetGain = mbToLinear(clampMb(i64(std::clamp(preset.wetLevel(), kSilence, 0)) + linearToMb(gain)));
    room.reflectionsDelayMs = preset.reflectionsDelay();
    room.reverbDelayMs = u8(preset.words[2]);  // the first packed byte of word 2
    room.roomFilterHz = preset.roomFilterFreq();
    room.roomMainDb = preset.roomFilterMain();
    room.roomHFDb = preset.roomFilterHF();
    room.reflectionsDb = preset.reflectionsGain();
    room.reverbDb = preset.reverbGain();
    room.decaySec = preset.decayTime();
    room.density = preset.density();
    room.roomSize = preset.roomSize();

    return room;
}

}  // namespace

EchoSettings AuxBus::echo() const {
    // 0x5D73B0: the feedback 0..1 and the delay (seconds × 1000) 1..2000 ms, the wet/dry mix 1; the level is
    // the aux voice's volume (0x5DE920 keeps it in −10000..0), with the effect's fade added
    EchoSettings echoSettings;
    echoSettings.enabled = output_.defined && output_.type == kEffectEcho;
    if (!echoSettings.enabled) return echoSettings;

    echoSettings.wetGain = mbToLinear(clampMb(i64(std::clamp(output_.echoLevel(), kSilence, 0)) + linearToMb(gain_)));
    echoSettings.delayMs =
        std::clamp(output_.echoDelay() * kEchoMillisecondsPerSecond, f32(kEchoMinDelayMs), f32(kEchoMaxDelayMs));
    echoSettings.feedback = std::clamp(output_.echoFeedback(), 0.0f, 1.0f);

    return echoSettings;
}

void AuxBus::begin(const SceneMix& base) {
    candidate_.reset();
    candidateMix_ = nullptr;
    priority_ = count_ = 0;
    weight_ = 0;
    sends_.clear();

    // The working group tree starts as the project mix (0x5DFA50 / 0x5DED60).
    for (const auto& group : base.groups) {
        if (group.defined && group.auxSends[slot_].present) sends_[group.id].value = group.auxSends[slot_];
    }
}

void AuxBus::contribute(const SceneMix& mix, f32 weight) {
    // 0x5DFB20. A first send is copied with its weighted level. Subsequent
    // non-relative sends include their group's level before weighting.
    for (const auto& group : mix.groups) {
        if (!group.defined || !group.auxSends[slot_].present) continue;

        const auto& incoming = group.auxSends[slot_];
        auto [it, added] = sends_.try_emplace(group.id);
        Send& send = it->second;

        if (added) {
            send.value = incoming;
            send.value.level = roundAway(f32(incoming.level) * weight);
            send.priority = mix.priority;
            continue;
        }

        auto value = incoming;
        value.level = roundAway(f32(i64(value.level) + (value.flags & kSendRelative ? 0 : group.level)) * weight);
        if (!(send.value.flags & kSendOverride) && !(value.flags & kSendOverride)) {
            send.value.level += value.level;
            send.value.flags = 0;
        } else if ((value.flags & kSendOverride) &&
                   (!(send.value.flags & kSendOverride) || mix.priority > send.priority)) {
            send.value = value;
            send.priority = mix.priority;
        }
    }

    // 0x5DE740: the first preset is copied unscaled. Equal-priority presets
    // accumulate their weighted parameter blocks, normalized once at resolution.
    const Preset& preset = mix.reverb[slot_];
    if (!preset.defined || std::fabs(weight) <= kMinPresetWeight || mix.priority < priority_) return;

    weight = std::clamp(weight, kMinPresetWeight, 1.0f);
    if (!candidate_ || mix.priority > priority_) {
        priority_ = mix.priority;
        candidate_ = preset;
        candidateMix_ = mix.blendCurve ? &mix : nullptr;
        weight_ = weight;
        count_ = 1;
    } else {
        candidate_ = blendPreset(*candidate_, count_ == 1 ? weight_ : 1.0f, preset, weight);
        weight_ += weight;
        ++count_;
        candidateMix_ = nullptr;
    }
}

SceneMix::Group::AuxSend AuxBus::groupSend(const SceneMix& base, u32 group) const {
    // 0x5DFEA0 / 0x5DF210: traverse leaf to root. Additive sends sum in mB;
    // an override replaces the result only at strictly higher priority.
    SceneMix::Group::AuxSend result;
    result.level = 0;
    u32 priority = 0;
    for (u32 depth = 0; depth < kMaxGroupDepth; ++depth) {
        if (const auto it = sends_.find(group); it != sends_.end()) {
            const Send& send = it->second;
            if (send.value.flags & kSendOverride) {
                if (send.priority > priority) {
                    result = send.value;
                    priority = send.priority;
                }
            } else if (!(result.flags & kSendOverride)) {
                result.level += send.value.level;
                result.flags = 0;
                result.present = true;
            }
        }

        const auto* parent = base.find(group);
        if (!parent || parent->output >= kDeviceOutputBase || parent->output == group) break;
        group = parent->output;
    }

    result.level = clampMb(result.level);
    return result;
}

ReverbSettings AuxBus::update(f32 dt, const SceneMix& base, const CurveGet& curveGet) {
    // 0x5DDF90: use the project's preset if no snapshot supplied one; if neither
    // supplies a preset, retain the current effect and continue its transition.
    if (candidate_ && count_ > 1) candidate_ = blendPreset(*candidate_, 0, *candidate_, 1.0f / weight_);

    // The candidate, else the project mix's preset, else none
    const Preset* chosen = nullptr;
    if (candidate_)
        chosen = &*candidate_;
    else if (base.reverb[slot_].defined)
        chosen = &base.reverb[slot_];

    if (chosen && (!current_ || (!equalPreset(*current_, *chosen) && (!next_ || !equalPreset(*next_, *chosen))))) {
        if (current_) {
            // A pending effect of the same class is folded into the current one by how far its blend got; one of
            // another class (a fade-out in progress) is dropped, and the new one goes in its place
            if (next_ && state_ == State::Blend) current_ = blendPreset(*current_, 1.0f - blend_, *next_, blend_);
            next_ = *chosen;
            blend_ = 0;
            gain_ = 1;
            state_ = next_->type == current_->type ? State::Blend : State::FadeOut;  // 0x5DDF90 picks the state
        } else {
            current_ = *chosen;
            gain_ = 0;
            state_ = State::FadeIn;
        }

        time_ = 0;

        // 0x5D6C30 / 0x5D69B0: a blend curve is usable only when an in curve
        // also exists. The base mix supplies the fallback transition.
        auto takeCurve = [&](const SceneMix& mix) {
            const u32 key = mix.fadeInCurve ? mix.blendCurve : 0;
            if (key == curveKey_) return false;

            curveKey_ = key;
            curve_ = curveGet(key);
            const auto inCurve = curveGet(mix.fadeInCurve);

            // The snapshot's in time, else the in curve's end, else 0
            f32 duration = 0;
            if (key) {
                if (mix.inTime != 0)
                    duration = mix.inTime;
                else if (inCurve)
                    duration = inCurve->maxX;
            }

            curveScale_ = curve_ && duration != 0 ? curve_->maxX / duration : 1;

            return true;
        };

        if (!candidateMix_ || !takeCurve(*candidateMix_)) takeCurve(base);
    }

    // 0x5DE5A0 / 0x5DE6B0: the no-curve fallback really is 0.1 per update,
    // rather than dt. Curved transitions sample the old time, then advance it.
    if (state_ == State::FadeOut) {
        // 0x5DE620: the gain falls as one minus the curve (or by 0.1); at 0 the effect is swapped
        gain_ = curve_ ? 1.0f - curve_->evaluate(time_ * curveScale_) : gain_ - kFallbackStepPerUpdate;
        time_ += dt;
        if (gain_ <= 0) {
            gain_ = 0;
            time_ = 0;
            state_ = State::Swap;
        }
    } else if (state_ == State::Swap) {
        // 0x5DE520: the first update destroys the old effect and takes the pending one (+0x28 = +0x2C); the
        // next starts the fade-in from a time of one frame
        gain_ = 0;
        if (time_ < kSwapFirstUpdateLimit) {
            current_ = next_;
            next_.reset();
        } else {
            time_ = 0;
            state_ = State::FadeIn;
        }

        time_ += dt;
    } else if (state_ == State::FadeIn) {
        gain_ = curve_ ? curve_->evaluate(time_ * curveScale_) : gain_ + kFallbackStepPerUpdate;
        time_ += dt;
        if (gain_ >= 1) {
            gain_ = 1;
            state_ = State::Idle;
        }
    } else if (state_ == State::Blend) {
        blend_ = curve_ ? curve_->evaluate(time_ * curveScale_) : blend_ + kFallbackStepPerUpdate;
        time_ += dt;
        if (blend_ >= 1) {
            current_ = next_;
            next_.reset();
            blend_ = 0;
            state_ = State::Idle;
        }
    }

    output_ = current_ ? *current_ : Preset{};
    if (next_ && state_ == State::Blend) output_ = blendPreset(output_, 1.0f - blend_, *next_, blend_);
    return roomSettings(output_, gain_);
}

Echo::Echo(u32 sampleRate) : sampleRate_(sampleRate) {
    // FXEcho's longest delay is 2000 ms
    for (std::vector<f32>& channelLine : line_) channelLine.assign(size_t(sampleRate) * 2 + 2, 0.0f);
}

void Echo::process(f32* output, const f32* sends, u32 frames) {
    const size_t size = line_[0].size();

    // The repeat of an input is the input `delay` ago, plus the feedback times the repeat `delay` ago:
    // out[n] = in[n − D] + feedback · out[n − D]. The line holds in[n] + feedback · out[n] (what the
    // delayed read returns), so the wet signal is the line's value D samples back.
    const f32 delayMs = std::clamp(settings_.delayMs, f32(kEchoMinDelayMs), f32(kEchoMaxDelayMs));
    const size_t delay =
        std::clamp<size_t>(size_t(delayMs * kSecondsPerMillisecond * f32(sampleRate_) + 0.5f), 1, size - 1);
    const f32 feedback = std::clamp(settings_.feedback, 0.0f, 1.0f);
    const bool on = settings_.enabled;

    for (u32 frame = 0; frame < frames; frame++) {
        // `delay` behind the cursor (the cursor is below size and the delay at most size - 1: one subtraction wraps)
        const size_t behindCursor = cursor_ + size - delay;
        const size_t readAt = behindCursor >= size ? behindCursor - size : behindCursor;

        for (int channel = 0; channel < 2; channel++) {
            const f32 in = sends[size_t(frame) * 2 + size_t(channel)];
            f32& slot = line_[channel][cursor_];
            const f32 delayed = line_[channel][readAt];

            slot = in + feedback * delayed;
            if (on) output[size_t(frame) * 2 + size_t(channel)] += delayed * settings_.wetGain;
        }

        cursor_ = cursor_ + 1 == size ? 0 : cursor_ + 1;
    }
}

Reverb::Reverb(u32 sampleRate) : sampleRate_(sampleRate), predelay_(size_t(sampleRate) / kPredelayDivisor + 1, 0.0f) {
    for (Comb& comb : combs_) comb.delay.assign(size_t(sampleRate) / kCombDelayDivisor + 1, 0.0f);
}

void Reverb::process(f32* output, const f32* sends, u32 frames) {
    if (!settings_.enabled || settings_.wetGain <= 0) return;

    // The preset's parameters as the network uses them (clamped to the ranges above)
    const f32 size = std::clamp(settings_.roomSize, f32(kRoomSizeMin), f32(kRoomSizeMax)) / kRoomSizeReference;
    const f32 density = std::clamp(settings_.density, 0.0f, f32(kDensityMax)) * kDensityPerCent;
    const f32 decay = std::clamp(settings_.decaySec, f32(kDecayMin), f32(kDecayMax));
    const f32 main = dbToGain(std::clamp(settings_.roomMainDb, f32(kRoomLevelDbMin), f32(kRoomLevelDbMax)));
    const f32 boost = reverbBoostGain();
    const f32 early = boost * settings_.wetGain * main *
                      dbToGain(std::clamp(settings_.reflectionsDb, f32(kRoomLevelDbMin), f32(kRoomGainDbMax)));
    const f32 late = boost * settings_.wetGain * main *
                     dbToGain(std::clamp(settings_.reverbDb, f32(kRoomLevelDbMin), f32(kRoomGainDbMax)));
    const f32 hz = std::clamp(settings_.roomFilterHz, f32(kFilterHzMin), f32(kFilterHzMax));
    const f32 hfGain = dbToGain(std::clamp(settings_.roomHFDb, f32(kRoomLevelDbMin), f32(kRoomLevelDbMax)));
    const f32 damp =
        std::clamp((1.0f - std::exp(-2.0f * f32(M_PI) * hz / sampleRate_)) * hfGain, f32(kDampMin), f32(kDampMax));
    const size_t reflectionTap = size_t(std::clamp(settings_.reflectionsDelayMs, 0u, u32(kReflectionDelayMaxMs)) *
                                        sampleRate_ / kMillisecondsPerSecond);
    const size_t lateTap = reflectionTap + size_t(std::min<u32>(settings_.reverbDelayMs, kReverbDelayMaxMs) *
                                                  sampleRate_ / kMillisecondsPerSecond);
    size_t taps[kCombCount];
    f32 feedback[kCombCount];

    for (int c = 0; c < kCombCount; c++) {
        taps[c] = std::clamp<size_t>(size_t(kCombDelaySeconds[c] * size * sampleRate_), 1, combs_[c].delay.size() - 1);
        feedback[c] = std::pow(kDecayEndGain, f32(taps[c]) / (sampleRate_ * decay)) *
                      (kFeedbackBase + kFeedbackDensityShare * density);
    }

    for (u32 frame = 0; frame < frames; frame++) {
        const f32 input = 0.5f * (sends[size_t(frame) * 2] + sends[size_t(frame) * 2 + 1]);
        predelay_[preCursor_] = input;

        const f32 reflected = predelay_[ringBehind(preCursor_, reflectionTap, predelay_.size())];
        const f32 reverbed = predelay_[ringBehind(preCursor_, lateTap, predelay_.size())];
        preCursor_ = ringAdvance(preCursor_, predelay_.size());

        f32 sides[2] = {};
        for (int c = 0; c < kCombCount; c++) {
            Comb& comb = combs_[c];
            const f32 tap = comb.delay[ringBehind(comb.cursor, taps[c], comb.delay.size())];

            comb.damped += (tap - comb.damped) * damp;
            comb.delay[comb.cursor] = reverbed + comb.damped * feedback[c];
            comb.cursor = ringAdvance(comb.cursor, comb.delay.size());
            sides[c & 1] += tap;
        }

        output[size_t(frame) * 2] += early * reflected * kReflectionOutputGain + late * sides[0] * kLateOutputGain;
        output[size_t(frame) * 2 + 1] += early * reflected * kReflectionOutputGain + late * sides[1] * kLateOutputGain;
    }
}

}  // namespace LyN::Sound
