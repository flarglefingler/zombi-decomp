#include "Actions/Tree/NodeAnim.h"

#include "Actions/ActionSignals.h"
#include "Actions/Action.h"
#include "Actions/Tree/Tree.h"

namespace LyN::Actions {

NodeAnim::~NodeAnim() {
    // 0x781740 -> 0x782640 with no track list: 0x796FC0 cuts and deletes the signal map
    if (trl) signalMapDelete();
}

void NodeAnim::trackListSet(const LyN::EdgeAnimation::AnimationTrackList* trackList, f32 rangeStart, f32 rangeEnd) {
    // 0x782640: the old track list's player let go (0x796FC0 -> 0x797040: its signal map cut and
    // deleted); the new one's player state (0x7970C0) has no map until the node's reset or setRatio
    if (trl) signalMapDelete();
    trl = trackList;
    if (!trl) return;
    signalOwner_ = tree ? tree->signals : nullptr;  // +0xB0 = the tree's +0x84
    start = rangeStart < 0.0f ? 0.0f : rangeStart;
    end = 0.0f <= rangeEnd ? rangeEnd : trl->duration();
    averageSpeed = trl->speed();
    playTime = start;
    ratio = 0;
    resync = true;
}

void NodeAnim::signalsCut() {
    // 0x776D00
    for (auto& [key, s] : *signalMap_) {
        s->flags = CurSignal::kOut | CurSignal::kCut;  // 6
        s->animHandle = 0xFFFFFFFF;
    }

    signalMap_->clear();
}

void NodeAnim::signalMapDelete() {
    // 0x797040
    if (!signalMap_) return;
    signalsCut();
    signalMap_.reset();
}

void NodeAnim::reset() {
    // 0x782500: the player restarts (0x797160: with the tree's signal lists, the map cut and made
    // anew)
    if (!trl) return;
    if (signalOwner_) {
        signalMapDelete();
        signalMap_ = std::make_unique<std::map<std::pair<u32, u32>, CurSignal*>>();  // 0x796F90
    }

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
    // 0x7828D0: the player's signals are cut (0x7971F0; the map made when there's none yet)
    ratio = r - 0.0f < 0.0f ? 0.0f : (1.0f - r < 0.0f ? 1.0f : r);
    resync = true;
    if (!trl) return;
    if (signalMap_)
        signalsCut();
    else
        signalMap_ = std::make_unique<std::map<std::pair<u32, u32>, CurSignal*>>();  // 0x796F90
    playTime = (end - start) * ratio + start;
}

void NodeAnim::signalsCarry() {
    // 0x7829B0 (from the goForwards): the weight the visitor gave (+0x90), the action (+0x120), the
    // handle (+0x20)
    carryWeight_ = weight;
    carryAction_ = invokingAction;
    carryHandle_ = handle;
}

void NodeAnim::signalsCross(const LyN::EdgeAnimation::SignalList& list, f32 from, f32 to) {
    // 0x776E50: a signal is crossed when it starts at or before the new time and ends after the
    // old one. One the map holds is updated (0x776F90), another made (0x776B00).
    if (!signalMap_) return;  // (the exe would read a null map: every anim with signals has one)
    for (u32 i = 0; i < list.signals.size(); i++) {
        const LyN::EdgeAnimation::Signal& s = list.signals[i];
        const f32 sEnd = s.time + s.length;
        if (!(s.time <= to) || !(from < sEnd)) continue;
        const std::pair<u32, u32> key{list.id, i};
        auto it = signalMap_->find(key);  // 0x776DC0
        if (it != signalMap_->end()) {
            // 0x776F90: still inside (flags 0), or it ends now (2: no anim, out of the map, 0x776C20)
            CurSignal* c = it->second;
            c->curTime = to;
            c->weight = carryWeight_;
            c->invokingAction = carryAction_;
            c->animHandle = carryHandle_;
            c->flags = 0;
            if (c->signal->time + c->signal->length <= to + 1e-07f) {
                c->flags = CurSignal::kOut;
                c->animHandle = 0xFFFFFFFF;
                signalMap_->erase(it);
            }

            continue;
        }

        // 0x776B00: it begins (1), and ends in the same step (| 2); one that goes on is kept in the
        // map, one that ended has no anim
        if (!signalOwner_) continue;  // (the exe would write through a null list: never happens)
        u32 f = CurSignal::kIn;
        if (sEnd <= to) f |= CurSignal::kOut;
        CurSignal* c = signalOwner_->add(list.id, &s);  // 0x786D30
        c->flags = f;
        c->weight = carryWeight_;
        c->invokingAction = carryAction_;
        c->animHandle = carryHandle_;
        c->curTime = to;
        if (!(f & CurSignal::kOut))
            (*signalMap_)[key] = c;  // 0x7767A0
        else
            c->animHandle = 0xFFFFFFFF;
    }
}

f32 NodeAnim::advance(f32 d) {
    // 0x6E3940: then the signals crossed (0x6E3840, the anim node always asks for them): with the
    // track list's signal flag (m_Flags 0x2), every list but the ids 60000..0xFFFF
    if (!trl) return -1.0f;
    if (d == 0.0f) return 0.0f;
    const f32 from = playTime;
    playTime = playTime + d;
    f32 left = 0.0f;
    const f32 duration = trl->duration();
    if (duration < playTime) {
        left = playTime - duration;
        playTime = duration;
    }

    if (trl->flags() & 2)
        for (const LyN::EdgeAnimation::SignalList& list : trl->signalLists())
            if (list.id < 60000 || 0xFFFF < list.id) signalsCross(list, from, playTime);
    return left;
}

Gear::Mat4 NodeAnim::magicBoxSampleNow() const {
    if (!trl || !trl->hasAnimation() || !tree || !tree->skeleton) return Gear::Mat4{};
    return magicBoxSample(trl->animation(), *tree->skeleton, playTime);
}

void NodeAnim::magicBoxMove() {
    // 0x7818B0 (after every advance, even of 0)
    const Gear::Mat4 now = magicBoxSampleNow();
    mb = magicBoxDelta(prevMb, now);
    prevMb = now;
}

void NodeAnim::weightsVisit() {
    // 0x782820(weight == 0)
    if (!visited || weight == 0.0f)
        visited = true;
    else
        prevMb = magicBoxSampleNow();
}

f32 NodeAnim::goForward(f32 dt, u32 goFlags) {
    // 0x781FE0: the advance is cut at the range's end, the rest returned. The magic box's move is
    // the identity until the advance; before it, after a jump in time, the previous sample is taken
    // at the current time (then the wait for the skeleton's job)
    mb = Gear::Mat4{};
    if (frozenFor(goFlags) || !trl) return 0.0f;
    signalsCarry();
    if (resync) {
        prevMb = magicBoxSampleNow();
        resync = false;
    }

    f32 d = dt, left = 0.0f;
    const f32 t = time(), total = totalPlayTime();
    if (total < t + d) {
        d = total - t;
        left = dt - d;
    }

    advance(d);
    magicBoxMove();
    ratio = time() / length();
    return left;
}

f32 NodeAnim::goForwardRatio(f32 dRatio, u32 goFlags) {
    // 0x7821E0: the same by ratio, the time advancing by the total play time × dRatio × speed
    mb = Gear::Mat4{};
    if (frozenFor(goFlags) || !trl) return 0.0f;
    signalsCarry();
    if (resync) {
        prevMb = magicBoxSampleNow();
        resync = false;
    }

    f32 d = dRatio, left = 0.0f;
    const f32 r = ratio;
    if (1.0f < r + dRatio) {
        d = 1.0f - r;
        left = dRatio - d;
    }

    advance(totalPlayTime() * d * speed);
    magicBoxMove();
    ratio = time() / length();
    return left;
}

u16 NodeAnim::generateEdgeTree() {
    // 0x781D20: a leaf {the animation, its header size, flags 0, the player's time}
    if (!trl || !trl->hasAnimation()) return 0;
    const LyN::EdgeAnimation::Animation& a = trl->animation();
    tree->leaves.push_back({&a, a.headerSize(), 0, playTime});

    return u16((tree->leaves.size() - 1) | LyN::EdgeAnimation::kLeaf);
}

}  // namespace LyN::Actions
