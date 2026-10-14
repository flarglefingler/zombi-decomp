#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <vector>

#include "core/types.h"

namespace devconsole {

struct LabelBox { f32 x, y, w, h; };

// Host debug labels only. Keep a visible label's priority and offset while following its
// anchor. Never store the object itself: IDs are opaque values and expire after a frame absent.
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
        auto attempt = [&](f32 dx, f32 dy) -> std::optional<LabelBox> {
            const LabelBox box{std::clamp(ax + dx, bounds_.x, bounds_.x + bounds_.w - width),
                               std::clamp(ay + dy, bounds_.y, bounds_.y + bounds_.h - height), width, height};
            for (const auto& b : occupied_)
                if (box.x < b.x + b.w + gap_ && box.x + box.w + gap_ > b.x &&
                    box.y < b.y + b.h + gap_ && box.y + box.h + gap_ > b.y) return {};
            next_[id] = {box.x - ax, box.y - ay, width, next_.size()};
            occupied_.push_back(box);
            return box;
        };
        if (old != previous_.end())
            if (auto box = attempt(old->second.dx, old->second.dy)) return box;
        if (auto box = attempt(-width * .5f, -height - gap_)) return box;
        // Search neighbouring slots instead of dropping a label on the first overlap.
        const int rings = int(std::ceil(std::max(bounds_.w / (width + gap_), bounds_.h / (height + gap_)))) + 1;
        for (int r = 1; r <= rings; ++r)
            for (int y = -r; y <= r; ++y)
                for (int x = -r; x <= r; ++x) {
                    if (std::abs(x) != r && std::abs(y) != r) continue;
                    if (auto box = attempt(-width * .5f + x * (width + gap_),
                                           -height - gap_ + y * (height + gap_))) return box;
                }
        return {};
    }
    void end() { previous_ = std::move(next_); }

private:
    struct Placement { f32 dx, dy, width; size_t order; };
    std::map<u64, Placement> previous_, next_;
    std::vector<LabelBox> occupied_;
    LabelBox bounds_{};
    f32 gap_ = 0;
};

}  // namespace devconsole
