#pragma once

#include <span>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::Sound {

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
