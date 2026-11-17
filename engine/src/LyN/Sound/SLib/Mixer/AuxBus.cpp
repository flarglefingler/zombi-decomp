#include "Sound/SLib/Mixer/AuxBus.h"

#include <algorithm>
#include <bit>
#include <cmath>

// AuxBus (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AuxBus.cpp                         (no class of its own)
//   Echo.cpp                           (no class of its own)
//   Reverb.cpp                         (no class of its own)

namespace LyN::Sound {

namespace {

using Preset = SceneMix::ReverbPreset;

// 0x5ECC90: wet mB round away from zero; unsigned delay and packed bytes truncate;
// the last eight words are floats, not integers (0x5ED0A7..0x5ED178).
Preset blendPreset(const Preset& a, f32 wa, const Preset& b, f32 wb) {
    Preset result;
    result.defined = true;
    result.type = a.type;
    if (a.type == 0) {
        // 0x5EC690, the echo: the level rounded away from zero, the delay and the feedback weighted
        result.words[0] = u32(roundAway(f32(a.echoLevel()) * wa + f32(b.echoLevel()) * wb));
        result.words[1] = std::bit_cast<u32>(a.echoDelay() * wa + b.echoDelay() * wb);
        result.words[2] = std::bit_cast<u32>(a.echoFeedback() * wa + b.echoFeedback() * wb);

        return result;
    }

    result.words[0] = u32(roundAway(f32(a.wetLevel()) * wa + f32(b.wetLevel()) * wb));
    result.words[1] = u32(f32(a.words[1]) * wa + f32(b.words[1]) * wb);
    for (size_t word = 2; word < 5; ++word) {
        for (u32 shift = 0; shift < 32; shift += 8) {
            const f32 x = f32((a.words[word] >> shift) & 255);
            const f32 y = f32((b.words[word] >> shift) & 255);
            result.words[word] |= u32(u8(x * wa + y * wb)) << shift;
        }
    }

    for (size_t word = 5; word < result.words.size(); ++word) {
        const f32 x = std::bit_cast<f32>(a.words[word]);
        const f32 y = std::bit_cast<f32>(b.words[word]);
        result.words[word] = std::bit_cast<u32>(x * wa + y * wb);
    }

    return result;
}

// 0x5ED330: exact integer/byte comparison, 1e-7 tolerance for the floats.
bool equalPreset(const Preset& a, const Preset& b) {
    if (a.type != b.type) return false;
    if (a.type == 3) return true;  // 0x5F7860: the no-effect class has nothing to compare
    if (a.type == 0)  // 0x5EC7A0
        return a.words[0] == b.words[0] && !(1e-07f < std::fabs(a.echoDelay() - b.echoDelay())) &&
               !(1e-07f < std::fabs(a.echoFeedback() - b.echoFeedback()));
    for (size_t word = 0; word < 5; ++word)
        if (a.words[word] != b.words[word]) return false;
    for (size_t word = 5; word < a.words.size(); ++word)
        if (std::fabs(std::bit_cast<f32>(a.words[word]) - std::bit_cast<f32>(b.words[word])) > 1e-7f) return false;

    return true;
}

ReverbSettings settings(const Preset& p, f32 gain) {
    ReverbSettings room;
    room.enabled = p.defined && p.type == 1;

    // 0x5ED500 / 0x5DE920 / 0x5DDE20: interpolate wet levels in mB, then add the
    // effect-instance fade (0x5DDF90). The DSP itself remains deviation 11.
    room.wetGain = mbToLinear(clampMb(i64(std::clamp(p.wetLevel(), kSilence, 0)) + linearToMb(gain)));
    room.reflectionsDelayMs = p.reflectionsDelay();
    room.reverbDelayMs = u8(p.words[2]);
    room.roomFilterHz = p.roomFilterFreq();
    room.roomMainDb = p.roomFilterMain();
    room.roomHFDb = p.roomFilterHF();
    room.reflectionsDb = p.reflectionsGain();
    room.reverbDb = p.reverbGain();
    room.decaySec = p.decayTime();
    room.density = p.density();
    room.roomSize = p.roomSize();

    return room;
}

}  // namespace

EchoSettings AuxBus::echo() const {
    // 0x5D73B0: the feedback 0..1 and the delay (seconds × 1000) 1..2000 ms, the wet/dry mix 1; the level is
    // the aux voice's volume (0x5DE920 keeps it in −10000..0), with the effect's fade added
    EchoSettings e;
    e.enabled = output_.defined && output_.type == 0;
    if (!e.enabled) return e;
    e.wetGain = mbToLinear(clampMb(i64(std::clamp(output_.echoLevel(), kSilence, 0)) + linearToMb(gain_)));
    e.delayMs = std::clamp(output_.echoDelay() * 1000.0f, 1.0f, 2000.0f);
    e.feedback = std::clamp(output_.echoFeedback(), 0.0f, 1.0f);

    return e;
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
        value.level = roundAway(f32(i64(value.level) + (value.flags & 2 ? 0 : group.level)) * weight);
        if (!(send.value.flags & 1) && !(value.flags & 1)) {
            send.value.level += value.level;
            send.value.flags = 0;
        } else if ((value.flags & 1) && (!(send.value.flags & 1) || mix.priority > send.priority)) {
            send.value = value;
            send.priority = mix.priority;
        }
    }

    // 0x5DE740: the first preset is copied unscaled. Equal-priority presets
    // accumulate their weighted parameter blocks, normalized once at resolution.
    const Preset& preset = mix.reverb[slot_];
    if (!preset.defined || std::fabs(weight) <= 1e-5f || mix.priority < priority_) return;
    weight = std::clamp(weight, 1e-5f, 1.0f);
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
    for (u32 depth = 0; depth < 64; ++depth) {
        if (const auto it = sends_.find(group); it != sends_.end()) {
            const Send& send = it->second;
            if (send.value.flags & 1) {
                if (send.priority > priority) {
                    result = send.value;
                    priority = send.priority;
                }
            } else if (!(result.flags & 1)) {
                result.level += send.value.level;
                result.flags = 0;
                result.present = true;
            }
        }

        const auto* parent = base.find(group);
        if (!parent || parent->output >= 0x80000000u || parent->output == group) break;
        group = parent->output;
    }

    result.level = clampMb(result.level);
    return result;
}

ReverbSettings AuxBus::update(f32 dt, const SceneMix& base, const CurveGet& curveGet) {
    // 0x5DDF90: use the project's preset if no snapshot supplied one; if neither
    // supplies a preset, retain the current effect and continue its transition.
    if (candidate_ && count_ > 1) candidate_ = blendPreset(*candidate_, 0, *candidate_, 1.0f / weight_);
    const Preset* chosen = candidate_ ? &*candidate_ : base.reverb[slot_].defined ? &base.reverb[slot_] : nullptr;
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
            const auto in = curveGet(mix.fadeInCurve);
            const f32 duration = key ? (mix.inTime != 0 ? mix.inTime : in ? in->maxX : 0) : 0;
            curveScale_ = curve_ && duration != 0 ? curve_->maxX / duration : 1;

            return true;
        };

        if (!candidateMix_ || !takeCurve(*candidateMix_)) takeCurve(base);
    }

    // 0x5DE5A0 / 0x5DE6B0: the no-curve fallback really is 0.1 per update,
    // rather than dt. Curved transitions sample the old time, then advance it.
    if (state_ == State::FadeOut) {
        // 0x5DE620: the gain falls as one minus the curve (or by 0.1); at 0 the effect is swapped
        gain_ = curve_ ? 1.0f - curve_->evaluate(time_ * curveScale_) : gain_ - 0.1f;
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
        if (time_ < 1e-07f) {
            current_ = next_;
            next_.reset();
        } else {
            time_ = 0;
            state_ = State::FadeIn;
        }

        time_ += dt;
    } else if (state_ == State::FadeIn) {
        gain_ = curve_ ? curve_->evaluate(time_ * curveScale_) : gain_ + 0.1f;
        time_ += dt;
        if (gain_ >= 1) {
            gain_ = 1;
            state_ = State::Idle;
        }
    } else if (state_ == State::Blend) {
        blend_ = curve_ ? curve_->evaluate(time_ * curveScale_) : blend_ + 0.1f;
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
    return settings(output_, gain_);
}

Echo::Echo(u32 sampleRate) : sampleRate_(sampleRate) {
    // FXEcho's longest delay is 2000 ms
    for (std::vector<f32>& l : line_) l.assign(size_t(sampleRate) * 2 + 2, 0.0f);
}

void Echo::process(f32* output, const f32* sends, u32 frames) {
    const size_t size = line_[0].size();

    // The repeat of an input is the input `delay` ago, plus the feedback times the repeat `delay` ago:
    // out[n] = in[n − D] + feedback · out[n − D]. The line holds in[n] + feedback · out[n] (what the
    // delayed read returns), so the wet signal is the line's value D samples back.
    const f32 delayMs = std::clamp(settings_.delayMs, 1.0f, 2000.0f);
    const size_t delay = std::clamp<size_t>(size_t(delayMs * 0.001f * f32(sampleRate_) + 0.5f), 1, size - 1);
    const f32 feedback = std::clamp(settings_.feedback, 0.0f, 1.0f);
    const bool on = settings_.enabled;

    for (u32 f = 0; f < frames; f++) {
        // `delay` behind the cursor (the cursor is below size and the delay at most size - 1: one subtraction wraps)
        const size_t behind = cursor_ + size - delay;
        const size_t readAt = behind >= size ? behind - size : behind;
        for (int c = 0; c < 2; c++) {
            const f32 in = sends[size_t(f) * 2 + size_t(c)];
            f32& slot = line_[c][cursor_];
            const f32 delayed = line_[c][readAt];

            slot = in + feedback * delayed;
            if (on) output[size_t(f) * 2 + size_t(c)] += delayed * settings_.wetGain;
        }

        cursor_ = cursor_ + 1 == size ? 0 : cursor_ + 1;
    }
}

namespace {
f32 dbToGain(f32 db) { return std::pow(10.0f, db * 0.05f); }

// The index `count` samples behind the cursor in a ring of `size` (the cursor is below size and the count at most
// size - 1, so one subtraction wraps it: the same index as the modulo's, without a division per sample)
size_t behind(size_t cursor, size_t count, size_t size) {
    const size_t at = cursor + size - std::min(count, size - 1);
    return at >= size ? at - size : at;
}

// The next index of a ring
size_t advance(size_t cursor, size_t size) { return cursor + 1 == size ? 0 : cursor + 1; }
}  // namespace

Reverb::Reverb(u32 sampleRate) : sampleRate_(sampleRate), predelay_(size_t(sampleRate) / 2 + 1, 0.0f) {
    for (Comb& c : combs_) c.delay.assign(size_t(sampleRate) / 4 + 1, 0.0f);
}

void Reverb::process(f32* output, const f32* sends, u32 frames) {
    if (!settings_.enabled || settings_.wetGain <= 0) return;
    const f32 size = std::clamp(settings_.roomSize, 1.0f, 100.0f) / 70.0f;
    const f32 density = std::clamp(settings_.density, 0.0f, 100.0f) * 0.01f;
    const f32 decay = std::clamp(settings_.decaySec, 0.1f, 20.0f);
    const f32 main = dbToGain(std::clamp(settings_.roomMainDb, -100.0f, 0.0f));
    const f32 early = settings_.wetGain * main * dbToGain(std::clamp(settings_.reflectionsDb, -100.0f, 20.0f));
    const f32 late = settings_.wetGain * main * dbToGain(std::clamp(settings_.reverbDb, -100.0f, 20.0f));
    const f32 hz = std::clamp(settings_.roomFilterHz, 20.0f, 20000.0f);
    const f32 hfGain = dbToGain(std::clamp(settings_.roomHFDb, -100.0f, 0.0f));
    const f32 damp = std::clamp((1.0f - std::exp(-2.0f * f32(M_PI) * hz / sampleRate_)) * hfGain, 0.01f, 1.0f);
    const size_t reflectionTap = size_t(std::clamp(settings_.reflectionsDelayMs, 0u, 300u) * sampleRate_ / 1000u);
    const size_t lateTap = reflectionTap + size_t(std::min<u32>(settings_.reverbDelayMs, 85u) * sampleRate_ / 1000u);
    constexpr f32 delays[4] = {0.031f, 0.037f, 0.041f, 0.047f};
    size_t taps[4];
    f32 feedback[4];

    for (int c = 0; c < 4; c++) {
        taps[c] = std::clamp<size_t>(size_t(delays[c] * size * sampleRate_), 1, combs_[c].delay.size() - 1);
        feedback[c] = std::pow(0.001f, f32(taps[c]) / (sampleRate_ * decay)) * (0.75f + 0.25f * density);
    }

    for (u32 f = 0; f < frames; f++) {
        const f32 input = 0.5f * (sends[size_t(f) * 2] + sends[size_t(f) * 2 + 1]);
        predelay_[preCursor_] = input;
        const f32 reflected = predelay_[behind(preCursor_, reflectionTap, predelay_.size())];
        const f32 reverbed = predelay_[behind(preCursor_, lateTap, predelay_.size())];
        preCursor_ = advance(preCursor_, predelay_.size());
        f32 sides[2] = {};
        for (int c = 0; c < 4; c++) {
            Comb& comb = combs_[c];
            const f32 tap = comb.delay[behind(comb.cursor, taps[c], comb.delay.size())];
            comb.damped += (tap - comb.damped) * damp;
            comb.delay[comb.cursor] = reverbed + comb.damped * feedback[c];
            comb.cursor = advance(comb.cursor, comb.delay.size());
            sides[c & 1] += tap;
        }

        output[size_t(f) * 2] += early * reflected * 0.7f + late * sides[0] * 0.25f;
        output[size_t(f) * 2 + 1] += early * reflected * 0.7f + late * sides[1] * 0.25f;
    }
}

}  // namespace LyN::Sound
