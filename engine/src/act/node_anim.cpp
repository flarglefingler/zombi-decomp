#include "act/node_anim.h"

#include "act/tree.h"

namespace act {

void NodeAnim::trackListSet(const anim::TrackList* trackList, f32 rangeStart, f32 rangeEnd) {
    // 0x782640
    trl = trackList;
    if (!trl) return;
    start = rangeStart < 0.0f ? 0.0f : rangeStart;
    end = 0.0f <= rangeEnd ? rangeEnd : trl->duration();
    averageSpeed = trl->speed();
    playTime = start;
    ratio = 0;
    resync = true;
}

void NodeAnim::reset() {
    // 0x782500
    if (!trl) return;
    playTime = start;
    ratio = 0;
    resync = true;
}

f32 NodeAnim::time() const { return trl ? playTime - start : -1.0f; }

f32 NodeAnim::length() const { return trl ? end - start : -1.0f; }

f32 NodeAnim::totalPlayTime() {
    // 0x781F70: none while frozen
    if (flags & kFrozen) return -1.0f;
    return trl ? (end - start) / speed : -1.0f;
}

void NodeAnim::setRatio(f32 r) {
    // 0x7828D0
    ratio = r - 0.0f < 0.0f ? 0.0f : (1.0f - r < 0.0f ? 1.0f : r);
    resync = true;
    if (trl) playTime = (end - start) * ratio + start;
}

f32 NodeAnim::advance(f32 d) {
    // 0x6E3940
    if (!trl) return -1.0f;
    if (d == 0.0f) return 0.0f;
    playTime = playTime + d;
    f32 left = 0.0f;
    const f32 duration = trl->duration();
    if (duration < playTime) {
        left = playTime - duration;
        playTime = duration;
    }
    return left;
}

f32 NodeAnim::goForward(f32 dt, u32 goFlags) {
    // 0x781FE0: the advance is cut at the range's end, the rest returned
    if (frozenFor(goFlags) || !trl) return 0.0f;
    resync = false;  // (0x6E3AA0, the signals' restart, and the wait for the skeleton's job)
    f32 d = dt, left = 0.0f;
    const f32 t = time(), total = totalPlayTime();
    if (total < t + d) {
        d = total - t;
        left = dt - d;
    }
    advance(d);
    ratio = time() / length();
    return left;
}

f32 NodeAnim::goForwardRatio(f32 dRatio, u32 goFlags) {
    // 0x7821E0: the same by ratio, the time advancing by the total play time × dRatio × speed
    if (frozenFor(goFlags) || !trl) return 0.0f;
    resync = false;
    f32 d = dRatio, left = 0.0f;
    const f32 r = ratio;
    if (1.0f < r + dRatio) {
        d = 1.0f - r;
        left = dRatio - d;
    }
    advance(totalPlayTime() * d * speed);
    ratio = time() / length();
    return left;
}

u16 NodeAnim::generateEdgeTree() {
    // 0x781D20: a leaf {the animation, its header size, flags 0, the player's time}
    if (!trl || !trl->hasAnimation()) return 0;
    const edge::Animation& a = trl->animation();
    tree->leaves.push_back({&a, a.headerSize(), 0, playTime});
    return u16((tree->leaves.size() - 1) | edge::kLeaf);
}

}  // namespace act
