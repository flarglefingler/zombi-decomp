#pragma once

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <vector>

#include "core/types.h"

namespace devconsole {

struct LabelBox { f32 x, y, w, h; };

// Host debug labels only. Place directly above the current projected world anchor, never in
// another screen-space slot. Keep priority/width only; IDs expire after a frame absent.
class LabelLayout {
public:
    size_t priority(u64 id) const {
        const auto it = previous_.find(id);
        return it == previous_.end() ? std::numeric_limits<size_t>::max() : it->second.order;
    }
    bool visible(u64 id) const { return previous_.count(id) != 0; }
    void clear() { previous_.clear(); next_.clear(); }
    void begin(LabelBox bounds, std::vector<LabelBox> obstacles, f32 gap) {
        bounds_ = bounds;
        occupied_ = std::move(obstacles);
        gap_ = gap;
        next_.clear();
    }
    std::optional<LabelBox> place(u64 id, f32 ax, f32 ay, f32 width, f32 height) {
        const auto old = previous_.find(id);
        // A changing HP/target string must not shrink and expand the collision rectangle.
        if (old != previous_.end()) width = std::max(width, old->second.width);
        width = std::min(width, bounds_.w);
        if (width <= 0 || height <= 0 || height > bounds_.h) return {};
        const LabelBox box{ax - width * .5f, ay - height - gap_, width, height};
        // Clamping would slide the label away from its world anchor at screen edges. Hide it
        // until it fits instead; its bottom centre always remains directly above the anchor.
        if (box.x < bounds_.x || box.y < bounds_.y ||
            box.x + box.w > bounds_.x + bounds_.w || box.y + box.h > bounds_.y + bounds_.h) return {};
        for (const auto& b : occupied_)
            if (box.x < b.x + b.w + gap_ && box.x + box.w + gap_ > b.x &&
                box.y < b.y + b.h + gap_ && box.y + box.h + gap_ > b.y) return {};
        next_[id] = {width, next_.size()};
        occupied_.push_back(box);
        return box;
    }
    void end() { previous_ = std::move(next_); }

private:
    struct Placement { f32 width; size_t order; };
    std::map<u64, Placement> previous_, next_;
    std::vector<LabelBox> occupied_;
    LabelBox bounds_{};
    f32 gap_ = 0;
};

}  // namespace devconsole
