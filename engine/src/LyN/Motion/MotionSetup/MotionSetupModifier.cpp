#include "Motion/MotionSetup/MotionSetupModifier.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "Gear/Logging/Log.h"
#include "Gear/Math/Random.h"
#include "MotionLibrary/body.h"
#include "Motion/MotionSetup/effector.h"
#include "Motion/game_materials.h"
#include "Motion/geometry.h"
#include "Motion/hit_surface.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/MotionSetup/mtn_constraint.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_world.h"
#include "Objects/GameObject.h"
#include "Resource/ResourceContainer.h"
#include "Skeleton/SkeletonModifier.h"

namespace LyN::Motion {

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const File> file, const LyN::BigFile::Library* library)
    : LyN::Objects::Modifier(kComponent, fileKey, objectKey), file_(std::move(file)), library_(library) {}

Modifier::Modifier(const Modifier& o)
    : LyN::Objects::Modifier(o), file_(o.file_), library_(o.library_), levelMatrix_(o.levelMatrix_) {}

Modifier::~Modifier() {
    // vt+0x14 (0x751E80), then the entity destroyed (0x750E90) with its bodies (and so the
    // library joints); the constraints after
    removeFromWorld();

    // The other modifiers' constraints attached to its bodies (+0x70) let go of it (vt+0x14 0x751E80:
    // their joint wrappers released), and its pending effectors leave the world's list (the reset
    // 0x751FD0 destroys each: 0x7A0F20 -> 0x7A1050 -> 0x7315F0). [I] Its evolving bodies leave the
    // world's list here too: the bodies' destruction (0x7A8A60) isn't traced that far
    for (MtnConstraint* c : attached_)
        if (&c->own != this) c->targetLost();
    std::erase_if(attached_, [&](const MtnConstraint* c) { return &c->own != this; });
    if (entity_ && Physics::instance()) {
        PhysicsWorld& w = entity_->managerWorld();
        w.cancelEffectors(*this);
        for (auto& b : bodies_) PhysicsWorld::listRemove(w.evolutions, b.get());
    }

    bodies_.clear();
    entity_.reset();
    constraints_.clear();
    effectors_.clear();
}

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 mtnKey, u32 objectKey) {
    // The files are shared by every object that has them (the level's doors, the zombies' fixed part)
    static std::unordered_map<u32, std::shared_ptr<const File>> files;
    auto it = files.find(mtnKey);
    if (it == files.end()) {
        auto bytes = library.read(mtnKey);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", mtnKey));
        it = files.emplace(mtnKey, std::make_shared<const File>(parseFile(LyN::Resource::Resource(std::move(*bytes)))))
                 .first;
    }

    return std::make_unique<Modifier>(mtnKey, objectKey, it->second, &library);
}

std::unique_ptr<Modifier> Modifier::level(const LyN::BigFile::Library& library, u32 mtnKey, u32 objectKey,
                                          const Gear::Mat4& world) {
    std::unique_ptr<Modifier> m = load(library, mtnKey, objectKey);
    m->levelMatrix_ = world;
    m->enterWorld();
    m->init();

    return m;
}

void Modifier::enterWorld() {
    // AfterLoading (0x7C8150): the entity and bodies, then the constraints' links (0x7C2DA0)
    if (entity_ || !Physics::instance()) return;
    entity_ = std::make_unique<PhysicsEntity>(library_ ? library_->nameOf(objectKey()) : std::string(), 0);
    entity_->owner = this;
    if (owner())
        skeleton_ = static_cast<LyN::Skeleton::Modifier*>(owner()->modifier(LyN::Skeleton::kComponent, 0));  // 0x752120
    createPhysics();
    entity_->setListsFrozen(false);  // +0xC = 0
    constraints_.clear();
    for (const Constraint& c : file_->constraints) constraints_.push_back(std::make_unique<MtnConstraint>(c, *this));
    for (auto& c : constraints_) c->link();

    // The effectors (0x7A0D70 each, at the load in the exe)
    effectors_.clear();
    for (const Effector& e : file_->effectors) effectors_.push_back(std::make_unique<MtnEffector>(*this, e));
}

void Modifier::createPhysics() {
    // 0x750C90(1): the lists frozen; each body's vt+0xC then vt+0x10; the contact analysis and its
    // bodies (0x7524B0, 0x752420), the entity's thresholds and sounds, the extraction period
    entity_->setListsFrozen(true);
    for (u32 i = 0; i < file_->bodies.size(); i++) {
        bodies_.push_back(std::make_unique<MotionBody>(*this, file_->bodies[i], i));
        bodies_.back()->create(*entity_);
    }

    // The analysis (entity vt+0x4C) before its bodies (0x752420: the list cleared, vt+0x58, then each
    // added, vt+0x54, which turns its contact reports on); its thresholds (0x72F040 .. 0x72F180)
    ContactAnalysis& a = entity_->analysis;
    entity_->setContactAnalyze(file_->contactAnalyze != 0);  // 0x7524B0
    a.bodies.clear();
    for (u32 i : file_->contactAnalyzeBodies) entity_->addAnalysedBody(i);
    a.impactThreshold = file_->contactAnalyzeImpactWhileContactThreshold;
    a.movementThreshold = file_->contactAnalyzeMovementVelocityThreshold;
    a.hysteresis = file_->contactAnalyzeMovementVelocityHysteresis;
    a.persistence = file_->contactAnalyzePersistenceDuration;
    a.sounds = file_->soundsOnContacts != 0;
    a.impactStopsOthers = file_->soundImpactStopsOtherSounds != 0;

    // 0x752500: the impact's and the slide's sounds (the resource loaded by its key and type into
    // +0x64 / +0x68)
    for (int i = 0; i < 2; i++) contactSounds_[i] = {file_->sounds[i].key, file_->sounds[i].fileType};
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
    MtnEffector* e = nullptr;
    if (id == 0xE) {
        std::vector<MtnEffector*> spawn;
        for (auto& x : effectors_)
            if (x->data().canBeUsedAtSpawn) spawn.push_back(x.get());
        if (!spawn.empty()) e = spawn[Gear::rand17().step() % spawn.size()];
    } else {
        for (auto& x : effectors_)
            if (i32(x->data().id) == id) {
                e = x.get();
                break;
            }
    }

    if (e) e->trigger(value);  // 0x7A1FC0
}

void Modifier::init() {
    // 0x7506C0, which starts with the base init (0x63EBC0): the apply flag (+0xC & 2) from the header's
    // bit 0 and the render flag from its bit 2. The loader had put both flags on (it ORs 2 and 8 into
    // the header's, 0x7C8320) and the bodies are bound with the apply (0x741160), so a header without
    // the bit (the third-person capsules, the zombies' hats, 28 files) is a change from applied to
    // not, which 0x63EBC0 hands to the modifier's vt+0x9C when its object applies (0x400): the bodies'
    // apply off (0x7503F0). docs/formats/census.md 2.
    const bool wasApplied = applied();
    appliedSet((file_->headerFlags & 1) != 0);
    renderedSet((file_->headerFlags & 4) != 0);
    if (wasApplied && !applied() && owner() && (owner()->control & LyN::Objects::GameObject::kControlApplied))
        applyChanged(false, false);
    if (!entity_) return;
    if (owner())
        skeleton_ = static_cast<LyN::Skeleton::Modifier*>(owner()->modifier(LyN::Skeleton::kComponent, 0));  // 0x752120
    entity_->activationFrame = Physics::instance() ? Physics::instance()->frame() : 0;
    resetBodiesToTargets();
    addToWorld();
}

void Modifier::resetBodiesToTargets() {
    // 0x7508E0
    for (auto& b : bodies_) b->resetToTarget();  // 0x740350
}

void Modifier::applyChanged(bool applies, bool flag) {
    // 0x7503F0: flag is set by the sector change path (0x632250), clear by the
    // object apply path (0x630A10). Sector changes require the object applied;
    // object changes are suppressed by object flag 0x10000.
    const LyN::Objects::GameObject* o = owner();
    if (o && ((flag && !(o->control & LyN::Objects::GameObject::kControlApplied)) || (!flag && (o->flags & 0x10000))))
        return;
    for (auto& body : bodies_) {
        PhysicsBody* b = body->wrapper();
        if (!b) continue;
        b->setApplied(applies);  // 0x7403F0 -> 0x729D10
        if (b->library().enabled() && !b->isStatic() && b->asleep()) {
            b->setLinearVelocity({}, true);
            b->setAngularVelocity({}, true);
        }
    }

    if (applies && entity_ && Physics::instance()) entity_->activationFrame = Physics::instance()->frame();
}

void Modifier::addToWorld() {
    // 0x750780: [I] the object's +0x18 flag 0x4000000 (not inserted) is never set here
    entity_->addToWorld();  // vt+0x18
    if (!entity_->inWorld()) return;
    for (auto& b : bodies_)
        if (b->wrapper()) b->wrapper()->setInserted(true);  // 0x752160(1)
    for (auto& c : constraints_) c->createJoint();  // 0x7C3590

    // Then the constraints attached to its bodies (+0x70): another object's, made before it entered
    for (size_t i = 0; i < attached_.size(); i++) attached_[i]->createJoint();
}

void Modifier::attachedRemove(MtnConstraint* c) {
    // 0x73EEF0
    if (auto it = std::find(attached_.begin(), attached_.end(), c); it != attached_.end()) attached_.erase(it);
}

void Modifier::removeFromWorld() {
    // 0x751E80
    if (!entity_ || !entity_->inWorld()) return;
    for (auto& b : bodies_)
        if (b->wrapper()) b->wrapper()->setInserted(false);  // 0x752160(0)
    entity_->removeFromWorld();  // vt+0x1C
}

void Modifier::prePhysics(f32 dt) {
    // 0x7521D0
    const size_t n = bodies_.size();
    for (size_t i = 0; i < n; i++) bodies_[i]->prePhysics(dt);
}

void Modifier::writeBack() {
    // 0x752260: each body's in-between bones, then its write-back
    const size_t n = bodies_.size();
    for (size_t i = 0; i < n; i++) bodies_[i]->writeBack();
}

MtnConstraint* Modifier::constraintOfAttached(const MotionBody& body) const {
    // 0x7A8990 (its constraints, +0x84 / +0x88)
    for (const auto& c : constraints_)
        if (c->target && c->attachedIndex < c->target->bodyCount() && &c->target->body(c->attachedIndex) == &body)
            return c.get();

    return nullptr;
}

Gear::Mat4 Modifier::objectMatrix() const {
    if (owner()) return owner()->matrix;
    return levelMatrix_ ? *levelMatrix_ : Gear::Mat4::identity();
}

namespace {

f32 rowLength(const Gear::Mat4& m, int r) {
    return std::sqrt(m.m[4 * r] * m.m[4 * r] + m.m[4 * r + 1] * m.m[4 * r + 1] + m.m[4 * r + 2] * m.m[4 * r + 2]);
}

}  // namespace

Gear::Mat4 Modifier::objectRotationMatrix() const {
    Gear::Mat4 m = objectMatrix();
    for (int r = 0; r < 3; r++) {
        const f32 l = rowLength(m, r);
        if (std::fabs(l - 1.0f) <= 1e-6f || l == 0.0f) continue;
        for (int c = 0; c < 3; c++) m.m[4 * r + c] = m.m[4 * r + c] / l;
    }

    return m;
}

Gear::Vec3 Modifier::objectScale() const {
    const Gear::Mat4 m = objectMatrix();
    Gear::Vec3 s{1, 1, 1};
    f32* c[3] = {&s.x, &s.y, &s.z};

    for (int r = 0; r < 3; r++) {
        const f32 l = rowLength(m, r);
        if (std::fabs(l - 1.0f) > 1e-6f && l != 0.0f) *c[r] = l;
    }

    return s;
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
