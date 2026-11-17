#include "Sound/SLib/Mixer/Mix.h"

#include <functional>

// The scene-mix tables of Mix.h: MixFiles' per-file records, the tag-19 volume of a game value (startParamVolume,
// stepParamVolume) and the category file's reader (parseCategories). MixDucking and GroupInserts are inline in the
// header. The spec of the snapshots is docs/formats/sound.md.
// Was: mix_files.cpp, mix_param_volume.cpp, Category.cpp.

namespace LyN::Sound {

namespace {

// 0x5EF840: the sources a tag-19 object can name (source 0 is the time)
constexpr u32 kLastInstanceSource = 0x10;  // sources 1..16 are the instance parameters 0..15
constexpr u32 kFirstGlobalSource = 0x11;   // sources 0x11..0x30 are the global parameters 0..31
constexpr u32 kLastGlobalSource = 0x30;    // the last source that names a parameter

// 0x5EF6D0: the states of a tag-19 object (ParamVolumeState::state)
constexpr int kStateFollowing = 0;  // follows the source and reads the curve
constexpr int kStateHeld = 1;       // holds the curve's last value
constexpr int kStateMoving = 2;     // moves to the object's target

// 0x5EF8B0: what the object does when the smoothed x leaves the curve's range (SceneMix::ParamVolume::mode)
constexpr u32 kModeWrap = 0;          // wraps around
constexpr u32 kModeHold = 1;          // holds the end and stops following
constexpr u32 kModeMoveToTarget = 3;  // moves to the object's target (any other mode clamps)

// The category file (Categories.sca, 0x5CB200)
constexpr u32 kCategoryFileVersion = 5;          // the version word the file starts with
constexpr u16 kCategoryNodeVersion = 1;          // the version word each node starts with
constexpr u32 kMaxCategoryDepth = 16;  // [I] a limit of the reader, not of the exe: it guards a corrupt tree
constexpr size_t kMaxCategories = 256;  // [I] a limit of the reader, not of the exe
constexpr size_t kCategoryEditorNameBytes = 64;  // the node's editor name field
constexpr u32 kPerOwnerBit = 1;  // category +8 bit 0 at 0x5CB200

}  // namespace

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

        Record& record = records_[file.key];  // a new record starts at zero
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
    const auto found = records_.find(setKey);
    if (found == records_.end()) return base;

    const Record& record = found->second;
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

namespace {

// 0x5EF840: the source's value into +4, then +8 moves toward it by the smoothing factor.
void follow(ParamVolumeState& state, const SceneMix::ParamVolume& config, const ParamVolumeSources& sources, f32 dt) {
    const u32 source = config.source;
    if (source == 0) {
        state.source += dt;
    } else if (source <= kLastInstanceSource) {
        state.source = sources.instance ? sources.instance[source - 1] : 0.0f;  // instance +0xD8 + source x 4
    } else if (source <= kLastGlobalSource) {
        state.source = sources.global ? sources.global[source - kFirstGlobalSource] : 0.0f;  // 0xD9C79C + source x 4
    }

    state.smoothed = (state.source - state.smoothed) * config.smooth + state.smoothed;
}

// 0x5EF8B0: the curve at the smoothed x. Beyond the curve's range the object's mode decides.
void evaluate(ParamVolumeState& state, const SceneMix::ParamVolume& config, const LyN::K3D::Curve& curve) {
    f32 x = state.smoothed;
    const f32 lo = curve.minX, hi = curve.maxX;
    if (lo <= x && x <= hi) {
        state.y = curve.evaluate(x);
        return;
    }

    const f32 bound = x < lo ? lo : hi;
    switch (config.mode) {
        case kModeWrap:
            if (x < lo) {
                do x += hi - lo;
                while (x < lo);
            } else {
                do x -= hi - lo;
                while (hi < x);
            }

            state.smoothed = x;
            state.y = curve.evaluate(x);
            return;
        case kModeHold:
            state.smoothed = bound;
            state.y = curve.evaluate(bound);
            state.state = kStateHeld;
            return;
        case kModeMoveToTarget:
            // moves from the value it has to the object's target at a rate of target - y over `rate` s
            state.state = kStateMoving;
            state.smoothed = (config.target - state.y) / config.rate;
            return;
        default:  // clamps
            state.smoothed = bound;
            state.y = curve.evaluate(bound);
            return;
    }
}

// 0x5EF7F0: unless the object is muted, round(y x 100) mB
Millibel apply(const ParamVolumeState& state, const SceneMix::ParamVolume& config) {
    if (config.mute != 0) return 0;

    return roundAway(state.y * 100.0f);
}

}  // namespace

ParamVolumeState startParamVolume(const LyN::K3D::Curve* curve) {
    ParamVolumeState state;
    const f32 start = curve ? curve->minX : 0.0f;
    state.source = start;
    state.smoothed = start;
    state.y = curve ? curve->evaluate(start) : 0.0f;

    return state;
}

Millibel stepParamVolume(ParamVolumeState& state, const SceneMix::ParamVolume& config, const LyN::K3D::Curve* curve,
                         const ParamVolumeSources& sources, f32 dt) {
    switch (state.state) {
        case kStateFollowing:
            if (!curve) return 0;  // the object's curve (+0x18) is 0: nothing happens

            follow(state, config, sources, dt);
            evaluate(state, config, *curve);

            return apply(state, config);
        case kStateHeld:
            return apply(state, config);
        case kStateMoving: {
            const f32 speed = state.smoothed;
            state.y = dt * speed + state.y;
            if ((0.0f < speed && config.target <= state.y) || (speed < 0.0f && state.y <= config.target)) {
                state.state = kStateHeld;
                state.y = config.target;
            }

            return apply(state, config);
        }
        default:
            return 0;
    }
}

std::vector<Category> parseCategories(const LyN::Resource::Resource& resource) {
    resource.expectTag("SCA_");

    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kCategoryFileVersion) throw Gear::LoadError("category file version is not 5");

    const u32 roots = reader.readU32();
    std::vector<Category> categories;

    std::function<void(u32, u32)> readNode = [&](u32 parent, u32 depth) {
        if (depth > kMaxCategoryDepth || categories.size() >= kMaxCategories)
            throw Gear::LoadError("category tree exceeds limits");
        if (reader.readU16() != kCategoryNodeVersion) throw Gear::LoadError("category node version is not 1");

        reader.readFixedString(kCategoryEditorNameBytes);  // editor name, the key below is the run-time identity
        reader.readU32();  // colour

        Category category;
        category.id = reader.readU32();
        category.parent = parent;
        category.maximum = reader.readU32();
        reader.readU32();  // unused field
        category.perOwner = (reader.readU32() & kPerOwnerBit) != 0;
        reader.readU32();  // unused field
        reader.readU32();  // enabled in all shipped nodes
        category.stealEqual = reader.readU32() != 0;

        const u32 children = reader.readU32();
        categories.push_back(category);

        for (u32 i = 0; i < children; i++) readNode(category.id, depth + 1);
    };

    for (u32 i = 0; i < roots; i++) readNode(0, 0);

    if (reader.remaining()) throw Gear::LoadError("category file has trailing data");

    return categories;
}

}  // namespace LyN::Sound
