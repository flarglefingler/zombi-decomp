#include "Sound/SLib/Mixer/SLibMixer.h"

#include <algorithm>
#include <cmath>

#include "Sound/SLib/Mixer/Voice.h"

namespace LyN::Sound {

namespace {
constexpr f32 kStopSeconds = 0.006f;     // de-click ramp when a voice is cut

// What the audio thread's lists hold before they would have to grow (the first block is the largest allocation)
constexpr size_t kVoiceReserve = 512;
constexpr size_t kRetiredReserve = 256;
constexpr u32 kBlockReserve = 16384;     // output frames of the aux send buffers
}  // namespace

Mixer::Mixer(u32 outputRate) : outputRate_(outputRate), reverb_(outputRate), echo_(outputRate) {
    newVoices_.reserve(kVoiceReserve);
    published_.reserve(kVoiceReserve);
    taken_.reserve(kVoiceReserve);
    retired_.reserve(kRetiredReserve);
    voices_.reserve(kVoiceReserve);
    incoming_.reserve(kVoiceReserve);
    snapshot_.reserve(kVoiceReserve);
    retiring_.reserve(kRetiredReserve);
    reaped_.reserve(kRetiredReserve);
    reverbSends_.assign(size_t(kBlockReserve) * 2, 0.0f);
    echoSends_.assign(size_t(kBlockReserve) * 2, 0.0f);
}

Mixer::~Mixer() = default;

void Mixer::setRenderOnAudioThread(bool on) {
    if (on == onAudioThread()) return;
    if (on) {
        // What the offline path made is what the game thread reads back until the first block
        snapshot_.clear();
        for (const auto& v : voices_) snapshot_.push_back({v->id, v->playedFrames()});
        std::lock_guard<std::mutex> lock(mutex_);
        published_.swap(snapshot_);
        audioThread_.store(true, std::memory_order_relaxed);

        return;
    }

    // Back to the game thread's own calls: what is queued goes in first, as the next block would take it
    audioThread_.store(false, std::memory_order_relaxed);
    MixerStats::Clock::duration lockWait{};
    takeQueued(lockWait);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        published_.clear();
        taken_.clear();
    }
}

void Mixer::reap() {
    std::lock_guard<std::mutex> reaping(reapMutex_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (retired_.empty()) return;
        reaped_.swap(retired_);
    }

    reaped_.clear();  // the voices (and their sources) are freed here, outside the lock; the capacity stays
}

MixerVoice* Mixer::find(VoiceId id) const {
    // (the ids go up with every play, and the list keeps the order they were played in)
    const auto it = std::lower_bound(voices_.begin(), voices_.end(), id,
                                     [](const auto& v, VoiceId wanted) { return v->id < wanted; });
    return it != voices_.end() && (*it)->id == id ? it->get() : nullptr;
}

Mixer::VoiceId Mixer::play(std::shared_ptr<Source> source, f32 gainLeft, f32 gainRight, f32 delay) {
    if (!source || source->channels() == 0 || source->sampleRate() == 0) return 0;
    stats_.report();
    if (onAudioThread()) reap();
    auto v = std::make_unique<MixerVoice>(std::move(source), gainLeft, gainRight, delay, outputRate_);
    if (!onAudioThread()) {
        v->id = nextId_++;
        if (nextId_ == 0) nextId_ = 1;
        const VoiceId id = v->id;
        voices_.push_back(std::move(v));

        return id;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    v->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;
    const VoiceId id = v->id;
    newVoices_.push_back(std::move(v));

    return id;
}

void Mixer::submit(const MixerCommand& command, std::span<const f32> matrix) {
    if (!onAudioThread()) {
        apply(command, matrix);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (command.kind == MixerCommand::Kind::Matrix)
        queued_.addMatrix(command, matrix);
    else
        queued_.add(command);
}

// What each setter does to its voice
void Mixer::apply(const MixerCommand& command, std::span<const f32> matrix) {
    MixerVoice* v = find(command.voice);
    if (!v) return;
    switch (command.kind) {
        case MixerCommand::Kind::Gain:
            if (!v->stopping) {
                std::fill(v->target.begin(), v->target.end(), 0.0f);
                if (v->channels() == 1) {
                    v->target[0] = command.a;
                    v->target[1] = command.b;
                } else {
                    for (u32 c = 0; c < v->channels(); c++)
                        v->target[size_t(c) * 2 + (c & 1)] = (c & 1) ? command.b : command.a;
                }
            }

            break;
        case MixerCommand::Kind::Matrix:
            if (!v->stopping && matrix.size() == v->target.size())
                std::copy(matrix.begin(), matrix.end(), v->target.begin());
            break;
        case MixerCommand::Kind::Pitch:
            v->applyPitch(command.a, outputRate_);
            break;
        case MixerCommand::Kind::Filter:
            v->lowpassHz = command.a;
            v->highpassHz = command.b;
            v->oneOverQ = command.c;
            break;
        case MixerCommand::Kind::ReverbSend:
            v->reverbSend = command.a;

            break;
        case MixerCommand::Kind::EchoSend:
            v->echoSend = command.a;
            break;
        case MixerCommand::Kind::Stop:
            v->stopping = true;
            break;
        case MixerCommand::Kind::Pause:
            v->paused = command.flag;
            break;
    }
}

void Mixer::setGain(VoiceId id, f32 left, f32 right) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Gain;
    command.voice = id;
    command.a = left;
    command.b = right;
    submit(command);
}

void Mixer::setMatrix(VoiceId id, std::span<const f32> gains) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Matrix;
    command.voice = id;
    submit(command, gains);
}

void Mixer::setPitch(VoiceId id, f32 pitch) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Pitch;
    command.voice = id;
    command.a = std::clamp(pitch, 0.001f, 20.0f);
    submit(command);
}

void Mixer::setFilter(VoiceId id, f32 lowHz, f32 highHz, f32 oneOverQ) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Filter;
    command.voice = id;
    command.a = std::clamp(lowHz, 0.0f, 20000.0f);
    command.b = std::clamp(highHz, 0.0f, 20000.0f);
    command.c = std::clamp(oneOverQ, 0.7f, 10.0f);
    submit(command);
}

void Mixer::setReverbSend(VoiceId id, f32 gain) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::ReverbSend;
    command.voice = id;
    command.a = std::max(0.0f, gain);
    submit(command);
}

void Mixer::setEchoSend(VoiceId id, f32 gain) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::EchoSend;
    command.voice = id;
    command.a = std::max(0.0f, gain);
    submit(command);
}

void Mixer::setReverb(const ReverbSettings& settings) {
    if (!onAudioThread()) {
        reverb_.set(settings);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    queuedReverb_ = settings;
}

void Mixer::setEcho(const EchoSettings& settings) {
    if (!onAudioThread()) {
        echo_.set(settings);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    queuedEcho_ = settings;
}

void Mixer::stop(VoiceId id) {
    if (onAudioThread()) reap();
    MixerCommand command;
    command.kind = MixerCommand::Kind::Stop;
    command.voice = id;
    submit(command);
}

void Mixer::setPaused(VoiceId id, bool paused) {
    MixerCommand command;
    command.kind = MixerCommand::Kind::Pause;
    command.voice = id;
    command.flag = paused;
    submit(command);
}

bool Mixer::playing(VoiceId id) const {
    if (!onAudioThread()) {
        const MixerVoice* v = find(id);
        return v && !v->done;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (const VoicePosition& p : published_)
        if (p.id == id) return true;
    for (VoiceId t : taken_)
        if (t == id) return true;
    for (const auto& v : newVoices_)
        if (v->id == id) return true;

    return false;
}

f64 Mixer::playedFrames(VoiceId id) const {
    if (!onAudioThread()) {
        const MixerVoice* v = find(id);
        return v ? v->playedFrames() : 0;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (const VoicePosition& p : published_)
        if (p.id == id) return p.played;
    return 0;
}

size_t Mixer::voiceCount() const {
    if (!onAudioThread()) return voices_.size();
    std::lock_guard<std::mutex> lock(mutex_);
    return published_.size() + taken_.size() + newVoices_.size();
}

// The start of a block: the voices played and the changes made since the last one, in the order they were made
void Mixer::takeQueued(MixerStats::Clock::duration& lockWait) {
    bool reverbChanged = false, echoChanged = false;
    ReverbSettings reverb;
    EchoSettings echo;

    {
        const auto asked = stats_.enabled() ? MixerStats::Clock::now() : MixerStats::Clock::time_point{};
        std::lock_guard<std::mutex> lock(mutex_);
        if (stats_.enabled()) lockWait += MixerStats::Clock::now() - asked;
        queued_.swap(batch_);
        incoming_.swap(newVoices_);
        for (const auto& v : incoming_) taken_.push_back(v->id);
        if (queuedReverb_) {
            reverb = *queuedReverb_;
            queuedReverb_.reset();
            reverbChanged = true;
        }

        if (queuedEcho_) {
            echo = *queuedEcho_;
            queuedEcho_.reset();
            echoChanged = true;
        }
    }

    for (auto& v : incoming_) voices_.push_back(std::move(v));
    incoming_.clear();
    if (reverbChanged) reverb_.set(reverb);
    if (echoChanged) echo_.set(echo);
    for (const MixerCommand& command : batch_.commands) {
        const std::span<const f32> matrix =
            command.kind == MixerCommand::Kind::Matrix
                ? std::span<const f32>(batch_.matrices.data() + command.matrixAt, command.matrixCount)
                : std::span<const f32>();

        apply(command, matrix);
    }

    batch_.clear();
}

// The end of a block: what the game thread may read, and the voices to free
void Mixer::publish(MixerStats::Clock::duration& lockWait) {
    snapshot_.clear();
    for (const auto& v : voices_) snapshot_.push_back({v->id, v->playedFrames()});
    const auto asked = stats_.enabled() ? MixerStats::Clock::now() : MixerStats::Clock::time_point{};
    std::lock_guard<std::mutex> lock(mutex_);
    if (stats_.enabled()) lockWait += MixerStats::Clock::now() - asked;
    published_.swap(snapshot_);
    taken_.clear();
    if (!retiring_.empty()) {
        if (retired_.empty()) {
            retired_.swap(retiring_);
        } else {
            for (auto& v : retiring_) retired_.push_back(std::move(v));
            retiring_.clear();
        }
    }
}

void Mixer::render(f32* out, u32 frames) {
    const bool timed = stats_.enabled();
    const auto begun = timed ? MixerStats::Clock::now() : MixerStats::Clock::time_point{};
    MixerStats::Clock::duration lockWait{};
    const bool onAudio = onAudioThread();

    std::fill_n(out, size_t(frames) * 2, 0.0f);
    if (onAudio) takeQueued(lockWait);

    // (a block longer than the reserve grows the buffers once)
    if (reverbSends_.size() < size_t(frames) * 2) reverbSends_.resize(size_t(frames) * 2);
    if (echoSends_.size() < size_t(frames) * 2) echoSends_.resize(size_t(frames) * 2);
    std::fill_n(reverbSends_.begin(), size_t(frames) * 2, 0.0f);
    std::fill_n(echoSends_.begin(), size_t(frames) * 2, 0.0f);
    MixerBlock block{out,    reverbSends_.data(), echoSends_.data(),
                     frames, outputRate_,         1.0f / (kStopSeconds * outputRate_)};
    for (auto& vp : voices_) vp->render(block);

    // Finished voices are dropped here; the game thread sees them as not playing. On the audio thread they are
    // handed over to be freed there (a free can take the allocator's lock).
    size_t kept = 0;
    for (size_t i = 0; i < voices_.size(); i++) {
        if (voices_[i]->done) {
            if (onAudio)
                retiring_.push_back(std::move(voices_[i]));
            else
                voices_[i].reset();
        } else {
            if (kept != i) voices_[kept] = std::move(voices_[i]);
            kept++;
        }
    }

    voices_.erase(voices_.begin() + std::ptrdiff_t(kept), voices_.end());
    reverb_.process(out, reverbSends_.data(), frames);
    echo_.process(out, echoSends_.data(), frames);
    const f32 master = masterGain_.load(std::memory_order_relaxed);
    if (master != 1.0f)
        for (size_t i = 0; i < size_t(frames) * 2; ++i) out[i] *= master;
    if (onAudio) publish(lockWait);
    if (timed) stats_.record(frames, outputRate_, MixerStats::Clock::now() - begun, lockWait);
}

}  // namespace LyN::Sound
