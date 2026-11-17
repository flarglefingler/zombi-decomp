#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Abi/Physics.h"
#include "MotionLibrary/RigidBody.h"
#include "Motion/contact_analysis.h"

// A physics entity (0x72CE40 -> 0x72C0C0, 0x174 bytes, vtable 0xCA22A8; docs/formats/motion.md
// 4.1): one per .mtn modifier, with its library entity (+8) in world 0, its body wrappers, and what
// the frame's lists need. It is the physics::Entity the gamecode gets for an MTN modifier
// (physics::Interface vt+0x2C).
namespace LyN::MotionLibrary {
class Body;
}
namespace LyN::Objects {
class GameObject;
}
namespace LyN::Zones {
class Modifier;
}

namespace LyN::Motion {

class Modifier;
class PhysicsBody;
class PhysicsWorld;

class PhysicsEntity final : public physics::Entity {
public:
    // 0x72CE40(name, world index): the library entity (0x877D10)
    PhysicsEntity(std::string name, u32 worldIndex);
    ~PhysicsEntity();
    PhysicsEntity(const PhysicsEntity&) = delete;
    PhysicsEntity& operator=(const PhysicsEntity&) = delete;

    Modifier* owner = nullptr;  // +4: the MTN modifier (vt+4)

    // The ZDE modifier of a zone's entity (vt+8, 0x72DEA0: the owner when it's a ZDE, class 0x13), whose
    // pre-frame is 0x75E4E0; null for an MTN's
    LyN::Zones::Modifier* zone = nullptr;

    // The object of its owner, the MTN modifier's or the zone's (+0x20); null for neither
    LyN::Objects::GameObject* ownerObject() const;
    LyN::MotionLibrary::Entity& library() { return library_; }

    // A body made for it (0x7250B0 / 0x724F00): its wrapper, which the entity keeps, and the
    // library body joins the library entity (0x8E43B0)
    PhysicsBody& addBody(std::unique_ptr<LyN::MotionLibrary::Body> body);

    // vt+0x14 (0x72DFA0): its library entity is in a world
    bool inWorld() const { return library_.world() != nullptr; }

    // vt+0x10: the world wrapper while inserted (+0x14), else null
    PhysicsWorld* world() const { return world_; }

    // The manager's world of its index (0x645820(+0x10)), which its lists are kept in
    PhysicsWorld& managerWorld() const;

    // vt+0x18 (0x72CC50): into its world: the library's (0x877A30), the lists, each body's lists
    void addToWorld();

    // vt+0x1C (0x72E3F0): out of it, the lists emptied
    void removeFromWorld();

    // 0x72F9A0: the world's entity lists (docs/formats/motion.md 3, The lists)
    void updateLists();

    // +0xC: the lists frozen (while the physics side is made, 0x750C90)
    bool listsFrozen() const { return frozen_; }
    void setListsFrozen(bool on) { frozen_ = on; }

    // The pre-frame drive (the world's +0xC list): the owner's 0x7521D0
    void prePhysics(f32 dt);

    u32 activationFrame = 0;  // +0x158: the manager's physics frame at the activation

    // +0x16C: m_skeletonExtractionPeriod (−1: none), +0x170 its timer
    f32 skeletonExtractionPeriod = -1;
    f32 extractionTimer = 0;

    // +0x18 .. +0x168: the contact analysis and its sounds (Motion/contact_analysis.h)
    ContactAnalysis analysis;

    size_t bodyCount() const { return bodies_.size(); }   // vt+0x24 (0x72DC90)
    PhysicsBody& body(size_t i) { return *bodies_[i]; }    // vt+0x28 (0x72DCB0)

    // vt+0x3C (0x72DBB0): the box around its bodies enabled in the library (the first one's,
    // widened by each other's, 0x72E010); `minMax` untouched when none is
    void enabledBox(Gear::Vec3 minMax[2]) const;

    // The post-frame's passes over the entity: contact analysis (0x72F470) and its sounds (0x72FCF0)
    void analyzeContacts(f32 dt) { analysis.analyze(*this, dt); }
    void contactSounds() { analysis.playSounds(*this); }

    // vt+0x4C (0x72EEE0): the analysis on or off: each analysed body's contact reports (vt+0xEC),
    // the lists. vt+0x54 (0x72C580): a body analysed (appended; its contact reports on)
    void setContactAnalyze(bool on);
    void addAnalysedBody(u32 index);

    // The extraction (Motion/Extraction.cpp): vt+0x44 (0x72D030), the periodic one (0x730200, the
    // post-frame's list +0x4C, last to first)
    void extract();
    void extractPeriodically(f32 dt);

    // --- physics::Entity ---
    u32 bodyCountGet() const override { return u32(bodies_.size()); }
    physics::Body* bodyGet(u32 i) override;

    // vt+0x40 (0x72CD10): its MTN modifier's bodies each on their target (0x7508E0 -> 0x740350)
    void resetBodiesToTargets() override;

    // vt+0x48 (0x72CD40 -> the MTN modifier's 0x7A0DA0): an effector command
    void command(i32 command, f32 value) override;
    bool contactAnalyzeGet() const override { return analysis.on; }    // vt+0x50 (0x72DF80)
    void contactNormalGet(Gear::Vec3* out) const override { *out = analysis.found.normal; }
    u32 contactStateGet() const override { return analysis.state; }    // vt+0x7C (0x72DE20)

private:
    void extractTree(f32 factor, bool twoWay);                                     // 0x72CFB0
    void extractFrom(u32 index, bool clear, Gear::Vec3 ref, f32 factor, bool twoWay);  // 0x72D060

    LyN::MotionLibrary::Entity library_;  // +8
    u32 worldIndex_ = 0;   // +0x10
    PhysicsWorld* world_ = nullptr;  // +0x14
    bool frozen_ = false;            // +0xC
    std::vector<std::unique_ptr<PhysicsBody>> bodies_;
};

}  // namespace LyN::Motion
