#include "rabbids/gpe/ladder.h"

#include <algorithm>
#include <cmath>

#include "rabbids/interfaces.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/destructible.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/tuning.h"

namespace rabbids {

Ladder::Ladder(const reflx::View& values) : unfoldTrigger_(values.structField("m_TrigLadderUnfold")) {
    // 0x10174AB0: the callbacks (0x1015D4B0) from their structs
    Tuning t(values, kClassName);
    down_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderDownCallback"));
    up_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderUpCallback"));
    unfoldOnShoot_ = t.b("m_UnfoldLadderOnShoot");
    barDistance_ = t.f("m_LadderBarDistance");
    barOffset_ = t.f("m_LadderBarOffset");
    barCount_ = t.i("m_LadderBarCount");
    type_ = t.i("m_LadderType");
    for (size_t i = 0; i < 2; i++) partKeys_[i] = values.keyElement("m_LadderParts", i).value_or(0);
}

void Ladder::zd_Reset() {
    // 0x10175410
    unfoldTrigger_.bind(modifier);
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);  // vt+0x3C
    bottom_ = m;
    top_ = m;

    // By type (the jump table 0x10175778): the top's height, the bottom callback enabled, unfolded
    f32 h = 0.0f;
    bool bottomOn = true, unfolded = true;
    switch (type_) {
        case 0:
            h = 5.0f;
            break;
        case 1:
            h = 7.0f;
            break;
        case 2:
            h = 9.0f;
            break;
        case 3:
            h = 5.0f;
            bottomOn = false;
            unfolded = false;
            break;
        case 4:
            h = 3.0f;
            break;
        case 5:
            h = 4.0f;
            break;
        default:
            break;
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
    down_->baseSet({bottom_.at(0, 3), bottom_.at(1, 3), bottom_.at(2, 3)},
                   {bottom_.at(0, 1), bottom_.at(1, 1), bottom_.at(2, 1)});
    down_->pointHeightSet(1.0f);
    down_->enable(bottomOn);
    down_->activationSet({});
    unfolding_ = false;
    sounds_.init(object);  // 0x10175410 -> 0x10039B30
}

void Ladder::zd_Init() {
    // 0x10175250 -> 0x101BE130: type 3 alone restores its `unfold` record. The top
    // interaction is already completed and the bottom becomes usable before play resumes.
    if (type_ != 3 || !object) return;
    const Universe* universe = Universe::instance();
    const bool saved = universe && universe->saves().ladderUnfolded(object->zd_SaveKeyGet());
    if (saved) {
        unfoldOnShoot_ = false;
        up_->reachPositionSet(true);
        down_->enable(true);
        if (unfoldTrigger_.hasMethod()) unfoldTrigger_.run();
    }

    for (size_t i = 0; i < 2; ++i) {
        zd_OBJ* part = partKeys_[i] ? g_ai_EngineInterface->zd_LevelObjectGet(partKeys_[i]) : nullptr;
        if (!part) continue;

        // 0x10161350: both callbacks exclude the two sliding parts from their sight test.
        up_->exclusionAdd(part);
        down_->exclusionAdd(part);
        if (i == 1 && unfoldOnShoot_) {
            if (auto* destructible = instanceOf<GPE_Destructible>(part)) {
                // 0x10175250 installs 0x101750C0 -> 0x101751A0 on +0x1B8/+0x1C0.
                destructible->destructionCallbackSet([this] { unfold(); });
            }
        }

        if (saved) {
            const core::Vec3 base = object->zd_PosGet();
            part->zd_PosSet(&base);
        }
    }
}

void Ladder::zd_Update(f32 dt) {
    // AIBasic's vt+0x1C (0x10251910) -> vt+0x48 (0x10174E60).
    up_->update(dt);
    down_->update(dt);
    if (!unfolding_) return;
    i32 arrived = 0;
    for (u32 key : partKeys_) {
        zd_OBJ* part = key ? g_ai_EngineInterface->zd_LevelObjectGet(key) : nullptr;
        if (!part) continue;
        const core::Vec3 from = part->zd_PosGet();
        const core::Vec3 to = object->zd_PosGet();
        const core::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};

        // 0x10174E60: a part at or below the owner has arrived; otherwise move it toward
        // the owner by at most 9 m/s. The arrival is counted on the following update.
        if (delta.z >= 0.0f ||
            (std::fabs(delta.x) <= 1e-7f && std::fabs(delta.y) <= 1e-7f && std::fabs(delta.z) <= 1e-7f)) {
            arrived++;
            continue;
        }

        const f32 distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        const f32 step = std::min(distance, dt * 9.0f);
        if (distance > 0.0f) {
            const f32 t = step / distance;
            const core::Vec3 pos{from.x + delta.x * t, from.y + delta.y * t, from.z + delta.z * t};
            part->zd_PosSet(&pos);
        }
    }

    if (arrived == 2) {
        down_->enable(true);
        if (unfoldTrigger_.hasMethod()) unfoldTrigger_.run();
        unfolding_ = false;
    }
}

void Ladder::unfold() {
    // 0x101751A0: +0x680, the top's m_Reach_Position, item 0 of the ladder's sound
    // kit at the second part, then 0x101BFBB0's save record.
    unfolding_ = true;
    up_->reachPositionSet(true);
    zd_SoundInstanceList list;
    zd_OBJ* owner = partKeys_[1] ? g_ai_EngineInterface->zd_LevelObjectGet(partKeys_[1]) : nullptr;
    sounds_.play(list, 0, owner, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
    if (Universe* universe = Universe::instance(); universe && object)
        universe->saves().ladderWrite(object->zd_SaveKeyGet(), true);
}

}  // namespace rabbids
