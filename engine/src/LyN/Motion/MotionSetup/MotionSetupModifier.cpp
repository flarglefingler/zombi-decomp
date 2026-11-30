#include "Motion/MotionSetup/MotionSetupModifier.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "Gear/Logging/Log.h"
#include "Gear/Math/Random.h"
#include "MotionLibrary/Body.h"
#include "Motion/MotionSetup/MtnEffector.h"
#include "Motion/HitSurface.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "Resource/ResourceContainer.h"
#include "Skeleton/SkeletonModifier.h"

// The MOTION modifier (the declarations are in MotionSetupModifier.h), in the order of its life:
//   Modifier::load, level                the shared .mtn file read once per key; a level object's component
//   enterWorld, createPhysics            AfterLoading (0x7C8150): the entity, bodies, constraints, effectors, sounds
//   init, applyChanged, addToWorld       the activation at the object's init (0x7506C0), its apply changes (0x7503F0)
//   command, prePhysics, writeBack       an effector command (0x7A0DA0) and the per-frame calls (0x7521D0, 0x752260)
//   removeFromWorld, ~Modifier           the leave (0x751E80) and the destruction
//   objectMatrix, objectRotationMatrix, objectScale, meshData, ...  what the bodies and shapes read from the object
// This file was already one class: no old files are folded in. Docs: docs/formats/motion.md 3.

namespace LyN::Motion {

namespace {

// The serials an object's bodies can take from its block (a .mtn has a few bodies: a ragdoll's is the most)
constexpr u32 kSerialBlockSize = 256;

// The objects' blocks of serials, by the object's key, until its modifier has made its bodies
std::unordered_map<u32, u32>& levelBlocks() {
    static std::unordered_map<u32, u32> blocks;
    return blocks;
}

// The effector command that picks a random effector among those usable at spawn (0x7A0DA0: id 14)
constexpr i32 kCommandRandomSpawnEffector = 0xE;

// The modifier header's flags (the file's mu32_Flags): bit 0 makes the modifier applied, bit 2 rendered (0x63EBC0)
constexpr u32 kHeaderFlagApplied = 1;
constexpr u32 kHeaderFlagRendered = 4;

// The object's flag that suppresses the object apply path's changes (0x7503F0: "object flag 0x10000")
constexpr u32 kObjectFlagApplyChangesSuppressed = 0x10000;

// How far a matrix row's length may be from 1 and the row still count as unscaled (the header's "within 1e−6")
constexpr f32 kRowLengthTolerance = 1e-6f;

// The floats in a matrix row (the matrix is stored by rows)
constexpr int kMatrixRowStride = 4;

// A row of a matrix: its three axis floats and its length
f32 rowLength(const Gear::Mat4& matrix, int row) {
    return std::sqrt(matrix.m[kMatrixRowStride * row] * matrix.m[kMatrixRowStride * row] +
                     matrix.m[kMatrixRowStride * row + 1] * matrix.m[kMatrixRowStride * row + 1] +
                     matrix.m[kMatrixRowStride * row + 2] * matrix.m[kMatrixRowStride * row + 2]);
}

}  // namespace

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const File> file, const LyN::BigFile::Library* library)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), file_(std::move(file)), library_(library) {}

Modifier::Modifier(const Modifier& other)
    : LyN::Objects::Modifier(other), file_(other.file_), library_(other.library_), levelMatrix_(other.levelMatrix_) {}

Modifier::~Modifier() {
    // vt+0x14 (0x751E80), then the entity destroyed (0x750E90) with its bodies (and so the
    // library joints); the constraints after
    removeFromWorld();

    // The other modifiers' constraints attached to its bodies (+0x70) let go of it (vt+0x14 0x751E80:
    // their joint wrappers released), and its pending effectors leave the world's list (the reset
    // 0x751FD0 destroys each: 0x7A0F20 -> 0x7A1050 -> 0x7315F0). [I] Its evolving bodies leave the
    // world's list here too: the bodies' destruction (0x7A8A60) isn't traced that far
    for (MtnConstraint* constraint : attached_) {
        if (&constraint->own != this) constraint->targetLost();
    }

    std::erase_if(attached_, [&](const MtnConstraint* constraint) { return &constraint->own != this; });
    if (entity_ && Physics::instance()) {
        PhysicsWorld& world = entity_->managerWorld();
        world.cancelEffectors(*this);
        for (auto& body : bodies_) PhysicsWorld::listRemove(world.evolutions, body.get());
    }

    bodies_.clear();
    entity_.reset();
    constraints_.clear();
    effectors_.clear();
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 mtnKey, u32 objectKey) {
    // The files are shared by every object that has them (the level's doors, the zombies' fixed part)
    static std::unordered_map<u32, std::shared_ptr<const File>> files;
    auto cached = files.find(mtnKey);
    if (cached == files.end()) {
        auto bytes = library.read(mtnKey);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", mtnKey));

        cached =
            files.emplace(mtnKey, std::make_shared<const File>(parseFile(LyN::Resource::Resource(std::move(*bytes)))))
                .first;
    }

    return std::make_unique<Modifier>(mtnKey, objectKey, cached->second, &library);
}

std::unique_ptr<Modifier> Modifier::level(const LyN::BigFile::Library& library, u32 mtnKey, u32 objectKey,
                                          const Gear::Mat4& world) {
    std::unique_ptr<Modifier> modifier = load(library, mtnKey, objectKey);
    modifier->levelMatrix_ = world;
    modifier->enterWorld();
    modifier->init();

    return modifier;
}

void Modifier::enterWorld() {
    // AfterLoading (0x7C8150): the entity and bodies, then the constraints' links (0x7C2DA0)
    if (entity_ || !Physics::instance()) return;

    entity_ = std::make_unique<PhysicsEntity>(library_ ? library_->nameOf(objectKey()) : std::string(), 0);
    entity_->owner = this;
    if (owner()) {
        skeleton_ = static_cast<LyN::Skeleton::Modifier*>(owner()->modifier(LyN::Skeleton::kComponent, 0));  // 0x752120
    }

    createPhysics();
    entity_->setListsFrozen(false);  // +0xC = 0

    constraints_.clear();
    for (const Constraint& constraint : file_->constraints) {
        constraints_.push_back(std::make_unique<MtnConstraint>(constraint, *this));
    }

    for (auto& constraint : constraints_) constraint->link();

    // The effectors (0x7A0D70 each, at the load in the exe)
    effectors_.clear();
    for (const Effector& effector : file_->effectors) {
        effectors_.push_back(std::make_unique<MtnEffector>(*this, effector));
    }
}

void Modifier::levelOrderAdd(u32 objectKey) {
    // 0x7C8150's turn of the object in the world's load: its block of serials, once
    auto& blocks = levelBlocks();
    if (blocks.count(objectKey)) return;

    blocks[objectKey] = LyN::MotionLibrary::Body::serialBlockReserve(kSerialBlockSize);
}

void Modifier::createPhysics() {
    // 0x750C90(1): the lists frozen; each body's vt+0xC then vt+0x10; the contact analysis and its
    // bodies (0x7524B0, 0x752420), the entity's thresholds and sounds, the extraction period
    entity_->setListsFrozen(true);

    // A level object's bodies take their serials from its block
    auto& blocks = levelBlocks();
    const u32 ownKey = owner() ? owner()->key() : objectKey();
    const auto block = blocks.find(ownKey);
    for (u32 i = 0; i < file_->bodies.size(); i++) {
        if (block != blocks.end() && i < kSerialBlockSize) LyN::MotionLibrary::Body::serialForNext(block->second + i);

        bodies_.push_back(std::make_unique<MotionBody>(*this, file_->bodies[i], i));
        bodies_.back()->create(*entity_);
    }

    if (block != blocks.end()) blocks.erase(block);

    // The analysis (entity vt+0x4C) before its bodies (0x752420: the list cleared, vt+0x58, then each
    // added, vt+0x54, which turns its contact reports on); its thresholds (0x72F040 .. 0x72F180)
    ContactAnalysis& analysis = entity_->analysis;
    entity_->setContactAnalyze(file_->contactAnalyze != 0);  // 0x7524B0
    analysis.bodies.clear();
    for (u32 bodyIndex : file_->contactAnalyzeBodies) entity_->addAnalysedBody(bodyIndex);

    analysis.impactThreshold = file_->contactAnalyzeImpactWhileContactThreshold;
    analysis.movementThreshold = file_->contactAnalyzeMovementVelocityThreshold;
    analysis.hysteresis = file_->contactAnalyzeMovementVelocityHysteresis;
    analysis.persistence = file_->contactAnalyzePersistenceDuration;
    analysis.sounds = file_->soundsOnContacts != 0;
    analysis.impactStopsOthers = file_->soundImpactStopsOtherSounds != 0;

    // 0x752500: the impact's and the slide's sounds (the resource loaded by its key and type into
    // +0x64 / +0x68)
    for (int i = 0; i < kContactSoundCount; i++) {
        contactSounds_[i] = {file_->sounds[i].key, file_->sounds[i].fileType};
    }

    entity_->skeletonExtractionPeriod = file_->skeletonExtractionPeriod;  // 0x72F320
    // [I] The readbacks into the file's data (0x72FCB0, 0x72FC10, the thresholds' +0xB4..) aren't
    // mirrored (docs/deviations.md T51 (5))
}

const SLibSound* Modifier::contactSound(int slot) const {
    // +0x64 / +0x68: none without a key
    return contactSounds_[slot].key ? reinterpret_cast<const SLibSound*>(&contactSounds_[slot]) : nullptr;
}

void Modifier::command(i32 id, f32 value) {
    // 0x7A0DA0: id 14 picks a random effector among those usable at spawn (the seed
    // DAT_00D91CC0 stepped, ((s >> 8) ^ s) % count, core::rand17; none in the zombie's file);
    // another the first whose m_id is id; then its trigger
    MtnEffector* effector = nullptr;
    if (id == kCommandRandomSpawnEffector) {
        std::vector<MtnEffector*> spawnEffectors;
        for (auto& candidate : effectors_) {
            if (candidate->data().canBeUsedAtSpawn) spawnEffectors.push_back(candidate.get());
        }

        if (!spawnEffectors.empty()) effector = spawnEffectors[Gear::rand17().step() % spawnEffectors.size()];
    } else {
        for (auto& candidate : effectors_) {
            if (i32(candidate->data().id) == id) {
                effector = candidate.get();
                break;
            }
        }
    }

    if (effector) effector->trigger(value);  // 0x7A1FC0
}

void Modifier::init() {
    // 0x7506C0, which starts with the base init (0x63EBC0): the apply flag (+0xC & 2) from the header's
    // bit 0 and the render flag from its bit 2. The loader had put both flags on (it ORs 2 and 8 into
    // the header's, 0x7C8320) and the bodies are bound with the apply (0x741160), so a header without
    // the bit (the third-person capsules, the zombies' hats, 28 files) is a change from applied to
    // not, which 0x63EBC0 hands to the modifier's vt+0x9C when its object applies (0x400): the bodies'
    // apply off (0x7503F0). docs/formats/census.md 2.
    const bool wasApplied = applied();
    appliedSet((file_->headerFlags & kHeaderFlagApplied) != 0);
    renderedSet((file_->headerFlags & kHeaderFlagRendered) != 0);
    if (wasApplied && !applied() && owner() && (owner()->control & LyN::Objects::GameObject::kControlApplied)) {
        applyChanged(false, false);
    }

    if (!entity_) return;

    if (owner()) {
        skeleton_ = static_cast<LyN::Skeleton::Modifier*>(owner()->modifier(LyN::Skeleton::kComponent, 0));  // 0x752120
    }

    entity_->activationFrame = Physics::instance() ? Physics::instance()->frame() : 0;
    resetBodiesToTargets();
    addToWorld();
}

void Modifier::resetBodiesToTargets() {
    // 0x7508E0
    for (auto& body : bodies_) body->resetToTarget();  // 0x740350
}

void Modifier::applyChanged(bool applies, bool flag) {
    // 0x7503F0: flag is set by the sector change path (0x632250), clear by the
    // object apply path (0x630A10). Sector changes require the object applied;
    // object changes are suppressed by object flag 0x10000.
    const LyN::Objects::GameObject* object = owner();
    if (object && ((flag && !(object->control & LyN::Objects::GameObject::kControlApplied)) ||
                   (!flag && (object->flags & kObjectFlagApplyChangesSuppressed)))) {
        return;
    }

    for (auto& motionBody : bodies_) {
        PhysicsBody* wrapper = motionBody->wrapper();
        if (!wrapper) continue;

        wrapper->setApplied(applies);  // 0x7403F0 -> 0x729D10
        if (wrapper->library().enabled() && !wrapper->isStatic() && wrapper->asleep()) {
            wrapper->setLinearVelocity({}, true);
            wrapper->setAngularVelocity({}, true);
        }
    }

    if (applies && entity_ && Physics::instance()) entity_->activationFrame = Physics::instance()->frame();
}

void Modifier::addToWorld() {
    // 0x750780: [I] the object's +0x18 flag 0x4000000 (not inserted) is never set here
    entity_->addToWorld();  // vt+0x18
    if (!entity_->inWorld()) return;

    for (auto& body : bodies_) {
        if (body->wrapper()) body->wrapper()->setInserted(true);  // 0x752160(1)
    }

    for (auto& constraint : constraints_) constraint->createJoint();  // 0x7C3590

    // Then the constraints attached to its bodies (+0x70): another object's, made before it entered
    for (size_t i = 0; i < attached_.size(); i++) attached_[i]->createJoint();
}

void Modifier::attachedRemove(MtnConstraint* constraint) {
    // 0x73EEF0
    if (auto found = std::find(attached_.begin(), attached_.end(), constraint); found != attached_.end()) {
        attached_.erase(found);
    }
}

void Modifier::removeFromWorld() {
    // 0x751E80
    if (!entity_ || !entity_->inWorld()) return;

    for (auto& body : bodies_) {
        if (body->wrapper()) body->wrapper()->setInserted(false);  // 0x752160(0)
    }

    entity_->removeFromWorld();  // vt+0x1C
}

void Modifier::prePhysics(f32 dt) {
    // 0x7521D0
    const size_t count = bodies_.size();
    for (size_t i = 0; i < count; i++) bodies_[i]->prePhysics(dt);
}

void Modifier::writeBack() {
    // 0x752260: each body's in-between bones, then its write-back
    const size_t count = bodies_.size();
    for (size_t i = 0; i < count; i++) bodies_[i]->writeBack();
}

MtnConstraint* Modifier::constraintOfAttached(const MotionBody& body) const {
    // 0x7A8990 (its constraints, +0x84 / +0x88)
    for (const auto& constraint : constraints_) {
        if (constraint->target && constraint->attachedIndex < constraint->target->bodyCount() &&
            &constraint->target->body(constraint->attachedIndex) == &body) {
            return constraint.get();
        }
    }

    return nullptr;
}

Gear::Mat4 Modifier::objectMatrix() const {
    if (owner()) return owner()->matrix;
    return levelMatrix_ ? *levelMatrix_ : Gear::Mat4::identity();
}

Gear::Mat4 Modifier::objectRotationMatrix() const {
    Gear::Mat4 matrix = objectMatrix();
    for (int row = 0; row < 3; row++) {
        const f32 length = rowLength(matrix, row);
        if (std::fabs(length - 1.0f) <= kRowLengthTolerance || length == 0.0f) continue;

        for (int column = 0; column < 3; column++) {
            matrix.m[kMatrixRowStride * row + column] = matrix.m[kMatrixRowStride * row + column] / length;
        }
    }

    return matrix;
}

Gear::Vec3 Modifier::objectScale() const {
    const Gear::Mat4 matrix = objectMatrix();
    Gear::Vec3 scale{1, 1, 1};
    f32* components[3] = {&scale.x, &scale.y, &scale.z};

    for (int row = 0; row < 3; row++) {
        const f32 length = rowLength(matrix, row);
        if (std::fabs(length - 1.0f) > kRowLengthTolerance && length != 0.0f) *components[row] = length;
    }

    return scale;
}

std::shared_ptr<const LyN::MotionLibrary::MeshData> Modifier::meshData(u32 geoKey) const {
    if (!library_ || !geoKey) return nullptr;
    return loadMeshData(*library_, geoKey);
}

std::shared_ptr<const MeshGeometry> Modifier::meshGeometry(u32 geoKey) const {
    if (!library_ || !geoKey) return nullptr;
    return loadMeshGeometry(*library_, geoKey);
}

std::shared_ptr<const GameMaterials> Modifier::gameMaterials() const {
    if (!library_ || !file_->gmlKey) return nullptr;
    return loadGameMaterials(*library_, file_->gmlKey);
}

std::shared_ptr<const std::vector<u32>> Modifier::surfaceSounds() const {
    if (!library_ || !file_->matKey) return nullptr;
    return loadSurfaceSounds(*library_, file_->matKey);
}

}  // namespace LyN::Motion
