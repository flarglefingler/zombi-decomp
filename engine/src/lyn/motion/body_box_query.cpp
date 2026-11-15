#include "motion/body_box_query.h"

#include "motion/physics.h"
#include "motion/physics_body.h"

namespace motion {

BodyBoxQuery::BodyBoxQuery() {
    // 0x723750: the params (vt+0xF4) and the box shape (vt+0xEC) from the manager's interface
    // (DAT_00DA7798)
    Physics* manager = Physics::instance();
    queries_ = manager ? manager->queries : nullptr;
    if (!queries_) return;
    params_ = queries_->zd_QueryParamsNew();
    box_ = queries_->zd_BoxNew();
}

BodyBoxQuery::~BodyBoxQuery() {
    // 0x723C50
    if (!queries_) return;
    if (result_) queries_->zd_ResultRelease(result_);  // vt+0xB8
    if (params_) queries_->zd_QueryParamsRelease(params_);  // vt+0xF8
    if (box_) queries_->zd_BoxRelease(box_);  // vt+0xF0
}

void BodyBoxQuery::setBox(PhysicsBody& body) {
    if (!box_) return;

    // 0x724BB0: the body's box (vt+0x1C), its middle ((min + max) × 0.5, 0x7255A0) and half extents
    // ((max − min) × 0.5)
    core::Vec3 minMax[2];
    body.zd_BoxGet(minMax);
    const core::Vec3 centre{(minMax[0].x + minMax[1].x) * 0.5f, (minMax[0].y + minMax[1].y) * 0.5f,
                            (minMax[0].z + minMax[1].z) * 0.5f};
    const core::Vec3 size{minMax[1].x - minMax[0].x, minMax[1].y - minMax[0].y, minMax[1].z - minMax[0].z};
    const core::Vec3 half{size.x * 0.5f, size.y * 0.5f, size.z * 0.5f};

    // The identity frame (0xDB9218) with its translation row the middle
    core::Mat4 frame = core::Mat4::identity();
    frame.m[12] = centre.x;
    frame.m[13] = centre.y;
    frame.m[14] = centre.z;
    box_->zd_Set(&frame, &half);

    // The params' query mask (+0x10, +0x14): 0x1000 only, and 0x20000 with it when a shape of the body
    // is in group 12 or 1 (the shape's vt+0x38), the first that is enough
    u32 mask = 0x1000;
    for (auto& shape : body.shapes()) {
        const u32 group = shape->group();
        if (group == 0xC || group == 1) {
            mask |= 0x20000;
            break;
        }
    }

    params_->zd_QueryMaskSet(mask, 0);
}

void BodyBoxQuery::queryWorld(i32 context, i32 maxHits) {
    if (!box_) return;

    // 0x7282A0: the Main World (vt+0x1C(0)), the box (vt+0xC) and params (vt+8) committed, an earlier
    // result released, the query queued (vt+0xB4)
    physics::zd_World* world = queries_->zd_WorldGet(0);
    box_->zd_Commit();
    params_->zd_Commit();
    if (result_) queries_->zd_ResultRelease(result_);
    result_ = queries_->zd_OverlapBoxWorld(context, world, box_, maxHits, params_);
}

void BodyBoxQuery::queryBody(i32 context, i32 maxHits, PhysicsBody& other) {
    if (!box_) return;

    // 0x728360: the same, the query against the one body (vt+0xB0)
    box_->zd_Commit();
    params_->zd_Commit();
    if (result_) queries_->zd_ResultRelease(result_);
    physics::zd_Body* bodies[1] = {&other};
    result_ = queries_->zd_OverlapBoxBodies(context, bodies, 1, box_, maxHits, params_);
}

void BodyBoxQuery::run(i32 context) {
    if (queries_) queries_->zd_QueriesRun(context);  // vt+0xFC
}

bool BodyBoxQuery::hit() const { return result_ && result_->zd_HasHit(); }

u32 BodyBoxQuery::hitCount() const { return result_ ? u32(result_->zd_CountGet()) : 0; }

PhysicsBody* BodyBoxQuery::hitBody(u32 i) const {
    // 0x725C80: the hit at `i` of the result's count, else none; the hit's +8
    if (!result_ || i >= hitCount()) return nullptr;
    const physics::zd_CastHit* h = result_->zd_HitGet(i32(i));
    return h ? dynamic_cast<PhysicsBody*>(h->zd_BodyGet()) : nullptr;
}

}  // namespace motion
