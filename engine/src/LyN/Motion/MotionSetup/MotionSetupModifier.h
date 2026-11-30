#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "BigFile/Archive.h"
#include "Motion/MotionSetup/File.h"
#include "Objects/ObjectModifier.h"
#include "Sound/SLib/Resources/Wave.h"

// The MOTION modifier, class Modifier of LyN::Motion (component class 0x44, the .mtn file): an object's rigid
// bodies, zones and ragdoll. It holds the shared file (File.h) and the physics side made from it for each object:
// the entity, the bodies, the constraints and the effectors (MtnEffector.h), and the two contact sounds.
// This file was already one class: no old files are folded in. Specified in docs/formats/motion.md 3.

namespace LyN::MotionLibrary {
class MeshData;
}  // namespace LyN::MotionLibrary

namespace LyN::Skeleton {
class Modifier;
}  // namespace LyN::Skeleton

namespace LyN::Motion {

class MotionBody;
class MtnEffector;
class PhysicsEntity;
struct GameMaterials;
struct MeshGeometry;
struct MtnConstraint;

// The MOTION modifier (component class 0x44, .mtn; vtable 0xCA3CD8, loader 0x7C8320 through
// 0x7C8270; docs/formats/motion.md 3): an object's rigid bodies, zones and ragdoll in "Physics
// Main World". Its file is shared between the objects that have it; each modifier in the world has
// its own physics side: its entity (+0x40), its bodies (+0x34, Motion/MotionSetup/MotionBody.h), made when it
// enters the world (AfterLoading 0x7C8150) and put in the world at its object's init (0x7506C0),
// when the physics manager exists (Motion/PhysicsWorld.h).
class Modifier final : public LyN::Objects::Modifier {
public:
    // The impact's and the slide's sounds (+0x64 / +0x68)
    static constexpr int kContactSoundCount = 2;

    Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const File> file, const LyN::BigFile::Library* library);

    // A copy has the file, not the physics side, which it makes when it enters the world
    Modifier(const Modifier& other);
    ~Modifier() override;

    // Reads the .mtn (Motion/MotionSetup/File.h). Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 mtnKey, u32 objectKey);

    // [I] A level object's MOTION component when the engine's world doesn't run its object (the
    // scene's objects, k3d::Scene::motionObjects; docs/deviations.md T22): no object, `world` its
    // object's world matrix. Its physics side is made at once and put in the world (as the level's
    // load and init would).
    static std::unique_ptr<Modifier> level(const LyN::BigFile::Library& library, u32 mtnKey, u32 objectKey,
                                           const Gear::Mat4& world);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    const File& file() const { return *file_; }

    // The proxies' serials of a level's objects follow the order of the exe's AfterLoading over the world's object
    // array (0x6A2C40 -> 0x6A2E80 -> 0x6E9510 -> 0x7C8150), not the order the engine loads them in (the statics, then
    // the props, then...): the session lists the level's MOTION objects in the scene's order, each reserves a block of
    // serials, and the bodies of the object's modifier take theirs from its block (docs/deviations.md T51 (3)).
    static void levelOrderAdd(u32 objectKey);

    // AfterLoading (0x7C8150) when it enters the world: the entity (0x750B60 -> 0x750BE0), the
    // skeleton (0x752120), the bodies made with the entity's lists frozen (0x750C90(1)), then
    // thawed
    void enterWorld() override;

    // vt+0x1C (0x7506C0): the activation at its object's init: the skeleton, the entity's
    // activation frame, each body on its target (0x740350), then into the world (0x750780)
    void init() override;

    // vt+0x9C (0x7503F0): apply changes gate each library body and wake sleepers on activation.
    void applyChanged(bool applies, bool flag) override;

    PhysicsEntity* entity() const { return entity_.get(); }  // +0x40
    size_t bodyCount() const { return bodies_.size(); }
    MotionBody& body(size_t index) { return *bodies_[index]; }

    // 0x7508E0 (the entity's vt+0x40): each body on its target (0x740350), its velocities zeroed
    void resetBodiesToTargets();
    LyN::Skeleton::Modifier* skeleton() const { return skeleton_; }  // +0x2C

    // Its constraints (Motion/MotionSetup/MtnEffector.h), in the file's order
    size_t constraintCount() const { return constraints_.size(); }
    MtnConstraint& constraint(size_t index) { return *constraints_[index]; }

    // 0x7A8990: the first of its constraints whose attached body (0x7C3AF0) is `body`
    MtnConstraint* constraintOfAttached(const MotionBody& body) const;

    // +0x70: the constraints (its own or another modifier's) whose attached body is one of its
    // (0x7C48C0 adds and takes out), whose joints its entry into the world tries again (0x750780)
    void attachedAdd(MtnConstraint* constraint) { attached_.push_back(constraint); }
    void attachedRemove(MtnConstraint* constraint);

    // 0x7521D0: each body's drive (0x741220) with the frame dt
    void prePhysics(f32 dt);

    // 0x752260: the post-frame write-back, body by body (MotionBody::writeBack)
    void writeBack();

    // 0x7A0DA0 (entity vt+0x48): an effector command: the effector of that id triggered with the
    // value (Motion/MotionSetup/MtnEffector.h)
    void command(i32 id, f32 value);

    // Its effectors (+0x90 / +0x94 / +0x98), in the file's order
    size_t effectorCount() const { return effectors_.size(); }
    MtnEffector& effector(size_t index) { return *effectors_[index]; }

    // +0x64 / +0x68: the contact sounds (the impact's, the slide's: the file's keys and types as
    // SLib's sounds), null without one
    const SLibSound* contactSound(int slot) const;

    // Its object's matrix (0x638CD0 of obj +0x74: the transform with its scale) and the same
    // without the scale (0xB652B0: the rotation rows), and the scale (0x4B5C50). [I] The engine's
    // objects keep one matrix, scale included: the rotation is its rows normalised when their
    // lengths aren't 1 within 1e−6, the scale those lengths
    Gear::Mat4 objectMatrix() const;
    Gear::Mat4 objectRotationMatrix() const;
    Gear::Vec3 objectScale() const;

    // A .geo's mesh data for its shapes, with its triangles' game materials (Motion/HitSurface.h)
    std::shared_ptr<const LyN::MotionLibrary::MeshData> meshData(u32 geoKey) const;
    std::shared_ptr<const MeshGeometry> meshGeometry(u32 geoKey) const;

    // Its .gml's materials (the header's key, +0x44; Motion/HitSurface.h), null without one
    std::shared_ptr<const GameMaterials> gameMaterials() const;

    // Its .mat's materials' sound ids by slot (+0x48, the .mta's +0x20; Motion/HitSurface.h), null
    // without a .mat
    std::shared_ptr<const std::vector<u32>> surfaceSounds() const;

private:
    void createPhysics();    // 0x750C90 with the lists frozen
    void addToWorld();       // 0x750780
    void removeFromWorld();  // 0x751E80

    std::shared_ptr<const File> file_;
    const LyN::BigFile::Library* library_ = nullptr;
    std::optional<Gear::Mat4> levelMatrix_;
    std::unique_ptr<PhysicsEntity> entity_;
    std::vector<std::unique_ptr<MotionBody>> bodies_;
    std::vector<std::unique_ptr<MtnConstraint>> constraints_;
    std::vector<MtnConstraint*> attached_;  // +0x70
    std::vector<std::unique_ptr<MtnEffector>> effectors_;
    LyN::Sound::Bank::Item contactSounds_[kContactSoundCount];
    LyN::Skeleton::Modifier* skeleton_ = nullptr;
};

}  // namespace LyN::Motion
