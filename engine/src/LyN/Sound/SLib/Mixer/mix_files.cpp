#include "Sound/SLib/Mixer/mix_files.h"

namespace LyN::Sound {

void MixFiles::begin() {
    registered_ = nullptr;
    excluded_.clear();
    records_.clear();
}

bool MixFiles::registerExcluded(const SceneMix& mix) {
    if (!registered_) {
        registered_ = &mix;
        excluded_.insert(mix.excludedKeys.begin(), mix.excludedKeys.end());  // zd_AIRegistry_Register
        return true;
    }

    return registered_ == &mix;
}

bool MixFiles::excludes(u32 setKey) const { return registered_ && excluded_.count(setKey) != 0; }

void MixFiles::add(const SceneMix& mix, f32 weight) {
    for (const SceneMix::MixFile& file : mix.mixFileLevels) {
        if (records_.size() >= kRecords) return;  // the table is full: the rest of the list is not looked at
        Record& record = records_[file.key];      // a new record starts at zero
        if (!mix.overriding) {
            record.sum += roundAway(f32(file.level) * weight);
            continue;
        }

        // The two highest priorities keep their level and weight; an equal priority does not replace
        if (record.priority[0] < mix.priority) {
            record.priority[1] = record.priority[0];
            record.level[1] = record.level[0];
            record.weight[1] = record.weight[0];
            record.priority[0] = mix.priority;
            record.level[0] = file.level;
            record.weight[0] = weight;
        } else if (record.priority[1] < mix.priority) {
            record.priority[1] = mix.priority;
            record.level[1] = file.level;
            record.weight[1] = weight;
        }
    }
}

Millibel MixFiles::level(u32 setKey, Millibel base) const {
    const auto it = records_.find(setKey);
    if (it == records_.end()) return base;
    const Record& record = it->second;
    if (record.priority[0] == 0) return base + record.sum;

    // Overriding: the lower priority first, then the higher one on that result, each moving the level
    // toward its own by its weight, rounded away from zero
    f32 value = f32(base);
    if (record.priority[1] == 0) {
        value = f32(record.level[0]) - value;
        value = value * record.weight[0] + f32(base);
    } else {
        value = (f32(record.level[1]) - value) * record.weight[1] + value;
        value = f32(roundAway(value));
        value = (f32(record.level[0]) - value) * record.weight[0] + value;
    }

    return clampMb(roundAway(value));
}

}  // namespace LyN::Sound
