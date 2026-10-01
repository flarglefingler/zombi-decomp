#include "motion/modifier.h"

#include <cmath>
#include <unordered_map>

#include "core/log.h"
#include "motion/game_materials.h"
#include "motion/geometry.h"
#include "motion/motion_body.h"
#include "motion/mtn_constraint.h"
#include "motion/physics.h"
#include "motion/physics_body.h"
#include "motion/physics_entity.h"
#include "obj/game_object.h"
#include "res/resource.h"
#include "skl/modifier.h"

namespace motion {

Modifier::Modifier(u32 fileKey, u32 objectKey, std::shared_ptr<const File> file, const big::Library* library)
    : obj::Modifier(kComponent, fileKey, objectKey), file_(std::move(file)), library_(library) {}

Modifier::Modifier(const Modifier& o)
    : obj::Modifier(o), file_(o.file_), library_(o.library_), levelMatrix_(o.levelMatrix_) {}

Modifier::~Modifier() {
    // vt+0x14 (0x751E80), then the entity destroyed (0x750E90) with its bodies (and so the
    // library joints); the constraints after
    removeFromWorld();
    bodies_.clear();
    entity_.reset();
    constraints_.clear();
}

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 mtnKey, u32 objectKey) {
    // The files are shared by every object that has them (the level's doors, the zombies' fixed part)
    static std::unordered_map<u32, std::shared_ptr<const File>> files;
    auto it = files.find(mtnKey);
    if (it == files.end()) {
        auto bytes = library.read(mtnKey);
        if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", mtnKey));
        it = files.emplace(mtnKey, std::make_shared<const File>(parseFile(res::Resource(std::move(*bytes))))).first;
    }
    return std::make_unique<Modifier>(mtnKey, objectKey, it->second, &library);
}

std::unique_ptr<Modifier> Modifier::level(const big::Library& library, u32 mtnKey, u32 objectKey, const core::Mat4& world) {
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
    if (owner()) skeleton_ = static_cast<skl::Modifier*>(owner()->modifier(skl::kComponent, 0));  // 0x752120
    createPhysics();
    entity_->setListsFrozen(false);  // +0xC = 0
    constraints_.clear();
    for (const Constraint& c : file_->constraints) constraints_.push_back(std::make_unique<MtnConstraint>(c, *this));
    for (auto& c : constraints_) c->link();
}

void Modifier::createPhysics() {
    // 0x750C90(1): the lists frozen; each body's vt+0xC then vt+0x10; the contact analysis and its
    // bodies (0x7524B0, 0x752420), the entity's thresholds and sounds, the extraction period
    entity_->setListsFrozen(true);
    for (u32 i = 0; i < file_->bodies.size(); i++) {
        bodies_.push_back(std::make_unique<MotionBody>(*this, file_->bodies[i], i));
        bodies_.back()->create(*entity_);
    }
    entity_->contactAnalyze = file_->contactAnalyze != 0;
    entity_->soundsOnContacts = file_->soundsOnContacts != 0;
    entity_->skeletonExtractionPeriod = file_->skeletonExtractionPeriod;  // 0x72F320
    // [I] the contact analysis's bodies, thresholds and sounds (0x752420, 0x72F040, 0x752500) are
    // the engine's ragdoll's package (docs/formats/motion.md 11, 4)
}

void Modifier::init() {
    // 0x7506C0
    if (!entity_) return;
    if (owner()) skeleton_ = static_cast<skl::Modifier*>(owner()->modifier(skl::kComponent, 0));  // 0x752120
    entity_->activationFrame = Physics::instance() ? Physics::instance()->frame() : 0;
    for (auto& b : bodies_) b->resetToTarget();  // 0x740350
    addToWorld();
}

void Modifier::addToWorld() {
    // 0x750780: [I] the object's +0x18 flag 0x4000000 (not inserted) is never set here
    entity_->addToWorld();  // vt+0x18
    if (!entity_->inWorld()) return;
    for (auto& b : bodies_)
        if (b->wrapper()) b->wrapper()->setInserted(true);  // 0x752160(1)
    for (auto& c : constraints_) c->createJoint();  // 0x7C3590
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

core::Mat4 Modifier::objectMatrix() const {
    if (owner()) return owner()->matrix;
    return levelMatrix_ ? *levelMatrix_ : core::Mat4::identity();
}

namespace {

f32 rowLength(const core::Mat4& m, int r) {
    return std::sqrt(m.m[4 * r] * m.m[4 * r] + m.m[4 * r + 1] * m.m[4 * r + 1] + m.m[4 * r + 2] * m.m[4 * r + 2]);
}

}  // namespace

core::Mat4 Modifier::objectRotationMatrix() const {
    core::Mat4 m = objectMatrix();
    for (int r = 0; r < 3; r++) {
        const f32 l = rowLength(m, r);
        if (std::fabs(l - 1.0f) <= 1e-6f || l == 0.0f) continue;
        for (int c = 0; c < 3; c++) m.m[4 * r + c] = m.m[4 * r + c] / l;
    }
    return m;
}

core::Vec3 Modifier::objectScale() const {
    const core::Mat4 m = objectMatrix();
    core::Vec3 s{1, 1, 1};
    f32* c[3] = {&s.x, &s.y, &s.z};
    for (int r = 0; r < 3; r++) {
        const f32 l = rowLength(m, r);
        if (std::fabs(l - 1.0f) > 1e-6f && l != 0.0f) *c[r] = l;
    }
    return s;
}

std::shared_ptr<const mot::MeshData> Modifier::meshData(u32 geoKey) const {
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

}  // namespace motion
