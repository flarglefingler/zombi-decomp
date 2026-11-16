#include "Rabbids/Gameplay/Traversal/ladder.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

Ladder::Ladder(const reflx::View& values) : m_TrigLadderUnfold(values.structField("m_TrigLadderUnfold")) {
    // 0x10174AB0: the callbacks (0x1015D4B0) from their structs
    Tuning t(values, kClassName);
    down_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderDownCallback"));
    up_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderUpCallback"));
    m_UnfoldLadderOnShoot = t.b("m_UnfoldLadderOnShoot");
    m_LadderBarDistance = t.f("m_LadderBarDistance");
    m_LadderBarOffset = t.f("m_LadderBarOffset");
    m_LadderBarCount = t.i("m_LadderBarCount");
    m_LadderType = t.i("m_LadderType");
    for (size_t i = 0; i < 2; i++) m_LadderParts[i] = values.keyElement("m_LadderParts", i).value_or(0);
}

void Ladder::reset() {
    // 0x10175410
    m_TrigLadderUnfold.bind(modifier);
    Gear::Mat4 m;
    object->matrixGetM44(&m);  // vt+0x3C
    bottom_ = m;
    top_ = m;

    // By type (the jump table 0x10175778): the top's height, the bottom callback enabled, unfolded
    f32 h = 0.0f;
    bool bottomOn = true, unfolded = true;
    switch (m_LadderType) {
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
    up_->reset();
    up_->baseSet({top_.at(0, 3), top_.at(1, 3), top_.at(2, 3)}, {top_.at(0, 1), top_.at(1, 1), top_.at(2, 1)});
    up_->pointHeightSet(1.0f);
    up_->reachPositionSet(unfolded);
    up_->activationSet([this] { unfold(); });  // 0x10175160
    up_->enable(true);

    // Then the bottom's: its point the bottom frame's T, its direction the bottom's Y (the ladder's
    // −Y), enabled by type, its activation nothing (0x10254C80)
    down_->objectSet(object, modifier);
    down_->reset();
    down_->baseSet({bottom_.at(0, 3), bottom_.at(1, 3), bottom_.at(2, 3)},
                   {bottom_.at(0, 1), bottom_.at(1, 1), bottom_.at(2, 1)});
    down_->pointHeightSet(1.0f);
    down_->enable(bottomOn);
    down_->activationSet({});
    unfolding_ = false;
    sounds_.init(object);  // 0x10175410 -> 0x10039B30
}

void Ladder::init() {
    // 0x10175250 -> 0x101BE130: type 3 alone restores its `unfold` record. The top
    // interaction is already completed and the bottom becomes usable before play resumes.
    if (m_LadderType != 3 || !object) return;
    const Universe* universe = Universe::instance();
    const bool saved = universe && universe->saves().ladderUnfolded(object->saveKeyGet());
    if (saved) {
        m_UnfoldLadderOnShoot = false;
        up_->reachPositionSet(true);
        down_->enable(true);
        if (m_TrigLadderUnfold.hasMethod()) m_TrigLadderUnfold.run();
    }

    for (size_t i = 0; i < 2; ++i) {
        OBJ* part = m_LadderParts[i] ? g_ai_EngineInterface->levelObjectGet(m_LadderParts[i]) : nullptr;
        if (!part) continue;

        // 0x10161350: both callbacks exclude the two sliding parts from their sight test.
        up_->exclusionAdd(part);
        down_->exclusionAdd(part);
        if (i == 1 && m_UnfoldLadderOnShoot) {
            if (auto* destructible = instanceOf<GPE_Destructible>(part)) {
                // 0x10175250 installs 0x101750C0 -> 0x101751A0 on +0x1B8/+0x1C0.
                destructible->destructionCallbackSet([this] { unfold(); });
            }
        }

        if (saved) {
            const Gear::Vec3 base = object->posGet();
            part->posSet(&base);
        }
    }
}

void Ladder::update(f32 dt) {
    // AIBasic's vt+0x1C (0x10251910) -> vt+0x48 (0x10174E60).
    up_->callbackUpdate(dt);
    down_->callbackUpdate(dt);
    if (!unfolding_) return;
    i32 arrived = 0;
    for (u32 key : m_LadderParts) {
        OBJ* part = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
        if (!part) continue;
        const Gear::Vec3 from = part->posGet();
        const Gear::Vec3 to = object->posGet();
        const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};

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
            const Gear::Vec3 pos{from.x + delta.x * t, from.y + delta.y * t, from.z + delta.z * t};
            part->posSet(&pos);
        }
    }

    if (arrived == 2) {
        down_->enable(true);
        if (m_TrigLadderUnfold.hasMethod()) m_TrigLadderUnfold.run();
        unfolding_ = false;
    }
}

void Ladder::unfold() {
    // 0x101751A0: +0x680, the top's m_Reach_Position, item 0 of the ladder's sound
    // kit at the second part, then 0x101BFBB0's save record.
    unfolding_ = true;
    up_->reachPositionSet(true);
    SoundInstanceList list;
    OBJ* owner = m_LadderParts[1] ? g_ai_EngineInterface->levelObjectGet(m_LadderParts[1]) : nullptr;
    sounds_.play(list, 0, owner, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
    if (Universe* universe = Universe::instance(); universe && object)
        universe->saves().ladderWrite(object->saveKeyGet(), true);
}

}  // namespace Rabbids
