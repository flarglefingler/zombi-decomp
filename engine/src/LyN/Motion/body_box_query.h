#pragma once

#include "Abi/Physics.h"
#include "Gear/Core/Types.h"

// The box query the engine makes of a body (0x723750, 0x1C bytes of state: the box shape, the query
// params and the result; docs/formats/motion.md 4.2): the body's box through physics::Interface
// (the box shape vt+0xEC, the params vt+0xF4), asked of the world (vt+0xB4, 0x7282A0) or of one other
// body (vt+0xB0, 0x728360), its result read back by index (0x725C80). It's what a body that switches
// its collision on or leaves keyframed asks of the bodies it overlaps (0x726080,
// PhysicsBody::ignoreOverlappedBodies) and what the disabled pairs' re-test asks (0x72A600,
// PhysicsBody::enableWhenApart).
namespace LyN::Motion {

class PhysicsBody;

class BodyBoxQuery {
public:
    // 0x723750: the params and the box shape made. Without the manager's queries, no query runs
    BodyBoxQuery();

    // 0x723C50: the result, params and box released (0x723CD0 frees the body list of 0x728360)
    ~BodyBoxQuery();
    BodyBoxQuery(const BodyBoxQuery&) = delete;
    BodyBoxQuery& operator=(const BodyBoxQuery&) = delete;

    bool valid() const { return box_ != nullptr; }

    // 0x724BB0: `body`'s box (vt+0x1C) as a box of its middle and half extents, axes the world's;
    // the params' query mask 0x1000, and 0x20000 as well when one of the body's shapes is in group
    // 12 or 1
    void setBox(PhysicsBody& body);

    // 0x7282A0(context, maxHits, world 0): the box against the Main World's bodies (vt+0xB4); a result
    // from an earlier query is released first
    void queryWorld(i32 context, i32 maxHits);

    // 0x728360(context, maxHits, {other}): against `other` only (vt+0xB0)
    void queryBody(i32 context, i32 maxHits, PhysicsBody& other);

    // vt+0xFC: the context's queued queries run, their results filled
    void run(i32 context);

    // The result's vt+0x10 (false without a result: 0x72A67D)
    bool hit() const;

    // 0x725C80: the result's count (vt+0x14), and hit `i`'s body (the hit's +8)
    u32 hitCount() const;
    PhysicsBody* hitBody(u32 i) const;

private:
    physics::Interface* queries_ = nullptr;
    physics::Box* box_ = nullptr;               // +0
    physics::QueryParams* params_ = nullptr;    // +4
    physics::Result* result_ = nullptr;         // +8
};

}  // namespace LyN::Motion
