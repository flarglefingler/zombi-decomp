#include "rabbids/gpe/ladder.h"

#include <cmath>

#include "rabbids/tuning.h"

namespace rabbids {

Ladder::Ladder(const reflx::View& values) {
    // 0x10174AB0: the callbacks (0x1015D4B0) from their structs
    Tuning t(values, kClassName);
    down_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderDownCallback"));
    up_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderUpCallback"));
    unfoldOnShoot_ = t.b("m_UnfoldLadderOnShoot");
    barDistance_ = t.f("m_LadderBarDistance");
    barOffset_ = t.f("m_LadderBarOffset");
    barCount_ = t.i("m_LadderBarCount");
    type_ = t.i("m_LadderType");
}

void Ladder::zd_Reset() {
    // 0x10175410
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);  // vt+0x3C
    bottom_ = m;
    top_ = m;
    // By type (the jump table 0x10175778): the top's height, the bottom callback enabled, unfolded
    f32 h = 0.0f;
    bool bottomOn = true, unfolded = true;
    switch (type_) {
        case 0: h = 5.0f; break;
        case 1: h = 7.0f; break;
        case 2: h = 9.0f; break;
        case 3: h = 5.0f; bottomOn = false; unfolded = false; break;
        case 4: h = 3.0f; break;
        case 5: h = 4.0f; break;
        default: break;
    }
    // The top frame: raised h along Z
    top_.at(0, 3) = top_.at(0, 3) + top_.at(0, 2) * h;
    top_.at(1, 3) = top_.at(1, 3) + top_.at(1, 2) * h;
    top_.at(2, 3) = top_.at(2, 3) + top_.at(2, 2) * h;
    // The bottom frame: turned by π about Z (cos and sin of π as doubles, to float), raised 1 m
    const f32 c = f32(std::cos(3.1415927410125732)), s = f32(std::sin(3.1415927410125732));
    for (int r = 0; r < 3; r++) {
        const f32 x = bottom_.at(r, 0), y = bottom_.at(r, 1);
        bottom_.at(r, 0) = x * c + y * s;
        bottom_.at(r, 1) = y * c - x * s;
    }
    for (int r = 0; r < 3; r++) bottom_.at(r, 3) = bottom_.at(r, 3) + bottom_.at(r, 2);
    // The top callback first: the ladder's object, its reset, its point the top frame's T, its
    // direction the top's Y, 1 m high, "unfolded" by type, its activation the unfold, enabled
    up_->objectSet(object, modifier);  // 0x1015E270
    up_->zd_Reset();
    up_->baseSet({top_.at(0, 3), top_.at(1, 3), top_.at(2, 3)}, {top_.at(0, 1), top_.at(1, 1), top_.at(2, 1)});
    up_->pointHeightSet(1.0f);
    up_->reachPositionSet(unfolded);
    up_->activationSet([this] { unfold(); });  // 0x10175160
    up_->enable(true);
    // Then the bottom's: its point the bottom frame's T, its direction the bottom's Y (the ladder's
    // −Y), enabled by type, its activation nothing (0x10254C80)
    down_->objectSet(object, modifier);
    down_->zd_Reset();
    down_->baseSet({bottom_.at(0, 3), bottom_.at(1, 3), bottom_.at(2, 3)}, {bottom_.at(0, 1), bottom_.at(1, 1), bottom_.at(2, 1)});
    down_->pointHeightSet(1.0f);
    down_->enable(bottomOn);
    down_->activationSet({});
    unfolding_ = false;
    // (the sound helper on the object's kits, +0x63C, 0x10039B30: only the unfold plays)
}

void Ladder::zd_Update(f32 dt) {
    // AIBasic's vt+0x1C (0x10251910) -> vt+0x48 (0x10174E60)
    up_->update(dt);
    down_->update(dt);
}

void Ladder::unfold() {
    // 0x101751A0: +0x680 (the parts' slide, the bottom enabled when both landed: not mirrored),
    // unfolded at once (the top can be climbed down), the sound and the save not mirrored
    unfolding_ = true;
    up_->reachPositionSet(true);
}

}  // namespace rabbids
