#pragma once

#include <vector>
#include <atomic>
#include <chrono>
#include <span>

#include "Gear/Types.h"

// Mixer (header): MixerKernel, MixerStats, MixerCommand, MixerCommandBatch.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   kernel.h                           MixerKernel
//   stats.h                            MixerStats
//   commands.h                         MixerCommand, MixerCommandBatch

namespace LyN::Sound {

constexpr int kHalfTaps = 8;          // zero crossings each side
constexpr int kTaps = 2 * kHalfTaps;  // input frames per output frame
constexpr int kPhases = 128;          // table rows; linear interpolation between rows

// Windowed-sinc interpolation kernel (Blackman window), one row per fractional phase. Each row is normalised
// to unit DC gain.
struct MixerKernel {
    f32 cutoff = 1;         // relative to the source's Nyquist frequency
    std::vector<f32> rows;  // (kPhases + 1) x kTaps

    explicit MixerKernel(f32 fc);
};

// The kernels a voice can use. A source played faster than the output rate needs a lower cutoff against
// aliasing; cutoffs are rounded to 1/64, so there are 64 of them and a pitch change picks one of them. They
// are all made once (the first mixer of the process), so a pitch change on the audio thread never has to
// compute one.
const MixerKernel& mixerKernelForStep(f64 step);

// ZD_AUDIO_STATS=1 (off by default): how the mixer's render callback is doing, for a check of crackle on
// the player's own machine. The callback costs `render`'s time against the time its block lasts (frames /
// rate: the budget before CoreAudio runs dry); a callback over the whole budget is a dropout. The numbers
// are kept with atomics by the audio thread, and printed from the game thread's calls (every
// ZD_AUDIO_STATS seconds when the value is more than 1, else every 10) and when the mixer ends:
//   ZD_AUDIO_STATS callbacks N, max X ms (of Y ms), max lock wait Z us, over half the budget K, over it J
// Nothing here is the game's: the mixer's output doesn't depend on it.
class MixerStats {
public:
    using Clock = std::chrono::steady_clock;

    MixerStats();
    ~MixerStats();

    bool enabled() const { return enabled_; }

    // Audio thread: one finished callback
    void record(u32 frames, u32 outputRate, Clock::duration duration, Clock::duration lockWait);

    // Game thread: prints (and restarts the maxima) when the period has passed
    void report(bool final = false);

private:
    bool enabled_ = false;
    Clock::duration period_ = std::chrono::seconds(10);
    Clock::time_point lastReport_;
    std::atomic<u64> callbacks_{0};
    std::atomic<i64> maxNs_{0};
    std::atomic<i64> maxLockNs_{0};
    std::atomic<i64> budgetNs_{0};  // the block of the longest callback
    std::atomic<u64> overHalf_{0};
    std::atomic<u64> overBudget_{0};
    u64 totalCallbacks_ = 0;        // the periods before this one (game thread)
    i64 totalMaxNs_ = 0;
    i64 totalMaxLockNs_ = 0;
    u64 totalOverHalf_ = 0;
    u64 totalOverBudget_ = 0;
};

// What the game thread asks of a voice (Mixer's setters), kept in order until the audio thread applies them
// between two render blocks. The mixer used to apply each one at once under the lock the audio thread held for
// the whole block; the order and the moment each takes effect (before the next block) are the same.
struct MixerCommand {
    enum class Kind : u8 { Gain, Matrix, Pitch, Filter, ReverbSend, EchoSend, Stop, Pause };
    Kind kind = Kind::Stop;
    bool flag = false;     // Pause: paused
    u32 voice = 0;
    f32 a = 0, b = 0, c = 0;  // Gain: left, right. Pitch: pitch. Filter: low, high, 1/Q. A send: gain
    u32 matrixAt = 0;      // Matrix: where its gains are in the batch's float list, and how many
    u32 matrixCount = 0;
};

// Two lists the game thread and the audio thread swap (under the mixer's small lock), so neither side
// allocates once the capacities have settled: the game thread appends to one, the audio thread reads the other,
// and both are cleared without freeing.
struct MixerCommandBatch {
    std::vector<MixerCommand> commands;
    std::vector<f32> matrices;  // the Matrix commands' gains, one run after the other

    MixerCommandBatch() {
        commands.reserve(4096);
        matrices.reserve(16384);
    }

    void add(const MixerCommand& command) { commands.push_back(command); }
    void addMatrix(MixerCommand command, std::span<const f32> gains) {
        command.matrixAt = u32(matrices.size());
        command.matrixCount = u32(gains.size());
        matrices.insert(matrices.end(), gains.begin(), gains.end());
        commands.push_back(command);
    }

    void clear() {
        commands.clear();
        matrices.clear();
    }

    void swap(MixerCommandBatch& other) {
        commands.swap(other.commands);
        matrices.swap(other.matrices);
    }

    bool empty() const { return commands.empty(); }
};

}  // namespace LyN::Sound
