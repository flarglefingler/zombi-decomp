#include "CollisionObject/CollisionModifier.h"

#include "CollisionObject/COB.h"
#include "Objects/GameObject.h"

// CollisionModifier (source): the COB modifier's links to its COB-world instance (link, appliedSet,
// init, applyChanged, release, activeUpdate, stateChange: 0x6B9830, 0x6B9A50, 0x6B9D60, 0x74F610)
// and the game-material list loader and search (parseGameMaterialList 0x736F70, findMaterial 0x737480).
// Built with -ffp-contract=off as one unit; the material part has no float operation.
// Was: CollisionModifier.cpp (the COB modifier), Gmat.cpp (the game-materials list parser).
// Docs: docs/formats/physics.md (COB, Moving COBs; GMAT 1.4 and A.1.8), docs/gpe/doors.md 8.

namespace LyN::CollisionObject {

namespace {

// The modifier's flags (+0xC, cob::CobFile::mdfFlags)
constexpr u32 kModifierFlagFileApply = 1;  // the file's apply bit (0x63EBC0 sets the apply flag from it)
constexpr u32 kModifierFlagApplied = 2;  // MDF_ControlApplySet: the apply flag the DYN's candidates test (0x74F610)

// vt+0x40's flags: what changed on the object
constexpr u32 kStateChangeMatrix = 2;  // its object's matrix (0x610AE0)

// The object's flags (+0x18): its sector's
constexpr u32 kObjectFlagSectorAsleep = 0x10000;  // 0x6B9830: the object's sector is asleep

// The object's run-time control bits (+0x14), besides GameObject::kControlApplied (0x400)
constexpr u32 kObjectControlNotActive =
    0x20000000;  // [I] named by use, T358; 0x602FE0: with the applied bit, 0x7B8F60 needs it clear

// The game-material list's file versions (0x736F70); its tags GML_ and GMS_ (the same format) stay literals below
constexpr u32 kCurrentVersion = 2;  // GML_ v2: with the physics fields; older ones carry skipped words
constexpr u32 kFirstVersion = 0;  // version 0 files force slide 1, bounce 0

// Words the loader skips in a record of a version below 2 (docs/formats/physics.md A.1.8: "v<2 adds skipped words")
constexpr size_t kLegacyListHeaderSkip = 4;  // after the count
constexpr size_t kLegacyAfterBounceSkip = 8;  // after the bounce factor
constexpr size_t kLegacyAfterCrossableSkip = 8;  // after the crossable mask
constexpr size_t kLegacyBeforeQueriesSkip = 4 + 4 + 12;  // after the restitution
constexpr size_t kLegacyAfterQueriesSkip = 8;  // after the queries flags
constexpr size_t kMaterialNameBytes = 0x40;  // the name (skipped by the engine's record, kept here)
constexpr size_t kEditorFlagsAndColorBytes = 4 + 4;  // m_editorFlags, m_color (skipped)

// findMaterial's bound on the exe's search rounds (the exe's loop narrows a range until it's empty)
constexpr int kSearchRoundLimit = 64;

}  // namespace

std::unique_ptr<LyN::Objects::Modifier> Modifier::copy() const {
    auto modifierCopy = std::make_unique<Modifier>(fileKey(), objectKey());
    modifierCopy->setId(id());
    return modifierCopy;
}

std::shared_ptr<LyN::SweepAndPrune::Manager> Modifier::liveManager() const {
    std::shared_ptr<LyN::SweepAndPrune::Manager> manager = manager_.lock();
    return manager && manager->bodyKnown(instance_) ? manager : nullptr;
}

void Modifier::link(Instance* instance) {
    instance_ = instance;
    manager_.reset();
    if (instance_ && instance_->manager) manager_ = instance_->manager->weak_from_this();
    if (instance_) {
        instance_->followsObject = true;
        instance_->modifier = handle();
        LyN::Objects::Modifier::appliedSet((instance_->cob.mdfFlags & kModifierFlagApplied) != 0);
        activeUpdate();
    }
}

void Modifier::appliedSet(bool on) {
    const bool changed = applied() != on;
    LyN::Objects::Modifier::appliedSet(on);
    if (instance_) {
        instance_->cob.mdfFlags =
            on ? (instance_->cob.mdfFlags | kModifierFlagApplied) : (instance_->cob.mdfFlags & ~kModifierFlagApplied);
    }

    activeUpdate();

    // 0x63EBC0: a change of the apply flag of a modifier whose object applies (+0x14 & 0x400) calls vt+0x9C (0x6B9830)
    if (changed && instance_ && owner() && (owner()->control & LyN::Objects::GameObject::kControlApplied)) {
        applyChanged(on, false);
    }
}

void Modifier::init() {
    // COB vt+0x1C, 0x6B9D60 -> 0x63EBC0. A reinit restores the
    // file's apply bit too; the loading lift's barrier starts disabled.
    if (instance_) appliedSet((instance_->cob.mdfFlags & kModifierFlagFileApply) != 0);
}

void Modifier::applyChanged(bool applies, bool flag) {
    // vt+0x9C, 0x6B9830 (this = the modifier, `applies`, `flag`): it acts only when the change is
    // the apply bit's (flag clear) of an object whose sector isn't asleep (its +0x18 & 0x10000), or
    // the sector's (flag set) of an object that applies (its +0x14 & 0x400); then the sweep-and-prune
    // reference (+0x2C) is freed for applies == 0 and made for applies != 0. [I] The reference
    // itself isn't modelled (deviations.md #5): the linked instance's activity stands in for it
    if (!owner()) return;
    if (!flag && (owner()->flags & kObjectFlagSectorAsleep)) return;
    if (flag && !(owner()->control & LyN::Objects::GameObject::kControlApplied)) return;

    activeUpdate();
    if (auto manager = liveManager()) manager->bodyApply(*instance_, applies);
}

void Modifier::release() {
    // The modifier's destructor, vt+0x10 (0x6B9A50): the reference freed (0xBB66D0, then the pointer
    // cleared) and the buffers (0x6B9BC0); the object's deletion (0x6311A0) runs it, so the linked
    // instance leaves the DYN's pairs from then on
    released_ = true;
    const auto manager = liveManager();
    if (!instance_ || !manager) return;

    instance_->active = false;
    manager->bodyDestroy(*instance_);
    instance_->objectMatrix = nullptr;  // its object is going: the instance keeps the matrix it was left with
}

void Modifier::matrixSet() {
    // 0x6316D0 -> 0x60CE30: the object moved: its box update waits in the world's list for the next DYN query
    if (released_) return;
    if (auto manager = liveManager()) manager->bodyChanged(*instance_);
}

void Modifier::activeUpdate() {
    // 0x602FE0's flags, the object's run-time ones: the applied bit 0x400, not 0x20000000
    if (!instance_ || !owner() || released_) return;
    instance_->objectMatrix = &owner()->matrix;
    const u32 control = owner()->control;
    instance_->active = (control & LyN::Objects::GameObject::kControlApplied) && !(control & kObjectControlNotActive);
}

void Modifier::stateChange(u32 flags) {
    if (!(flags & kStateChangeMatrix) || !instance_ || !owner()) return;
    Instance& instance = *instance_;
    instance.matrix = LyN::Math::TrMatrix::fromMat4(owner()->matrix);
    instance.oldMatrix = instance.matrix;  // 0x633B20 without control flag 0x100: the current transform
    if (instance.geometry) {
        transformBox(instance.matrix, instance.geometry->boundsMin, instance.geometry->boundsMax, instance.boxMin,
                     instance.boxMax);
    }
}

const GameMaterial& defaultMaterial() {
    static const GameMaterial material;  // DAT_00D33B78: ffffffff, then zeros, slide 1.0 at +0x24, bounce 0
    return material;
}

GameMaterialList parseGameMaterialList(const LyN::Resource::Resource& resource) {
    // kept: the tags as literals; named constants change the compare's code (checked)
    if (resource.tag() != "GML_" && resource.tag() != "GMS_") {
        throw Gear::LoadError(Gear::format("expected a game material list, got %s", resource.tag().c_str()));
    }

    const u32 version = resource.version();
    LyN::Resource::Reader reader(resource.data());
    GameMaterialList list;

    list.materials.resize(reader.readU32());  // m_gameMaterialsCount
    if (version < kCurrentVersion) reader.skip(kLegacyListHeaderSkip);

    for (GameMaterial& material : list.materials) {
        material.id = reader.readU32();
        material.slide = reader.readF32();
        material.bounce = reader.readF32();
        if (version < kCurrentVersion) reader.skip(kLegacyAfterBounceSkip);

        material.soundId = reader.readU32();
        material.param1 = reader.readU32();
        material.param2 = reader.readU32();
        material.crossable = reader.readU32();
        if (version < kCurrentVersion) {
            reader.skip(kLegacyAfterCrossableSkip);
            material.friction = reader.readF32();
            material.restitution = reader.readF32();
            reader.skip(kLegacyBeforeQueriesSkip);
            material.queriesFlags = reader.readU32();
            reader.skip(kLegacyAfterQueriesSkip);
        } else {
            material.friction = reader.readF32();
            material.restitution = reader.readF32();
            material.queriesFlags = reader.readU32();
        }

        material.name = reader.readFixedString(kMaterialNameBytes);
        reader.skip(kEditorFlagsAndColorBytes);  // m_editorFlags, m_color
        if (version == kFirstVersion) {
            material.slide = 1.0f;
            material.bounce = 0;
        }
    }

    return list;
}

const GameMaterial& findMaterial(const GameMaterialList* list, u32 id) {
    if (!list || list->materials.empty() || id == kNoMaterialId) return defaultMaterial();
    const std::vector<GameMaterial>& materials = list->materials;
    ptrdiff_t low = 0, high = ptrdiff_t(materials.size()) - 1;  // entry indices (the exe walks pointers)
    size_t count = materials.size();

    for (int guard = 0; guard < kSearchRoundLimit; guard++) {
        for (;;) {
            if (high < low) return defaultMaterial();
            size_t half = count >> 1;
            if (half == 0) break;
            const ptrdiff_t middle = low + ptrdiff_t((count & 1) ? half : half - 1);
            if (materials[size_t(middle)].id == id) return materials[size_t(middle)];
            if (id < materials[size_t(middle)].id) {
                high = middle - 1;
                if (!(count & 1)) half--;
                count = half;
            } else {
                low = middle + 1;
                count = half;
            }
        }

        if (count != 0) break;
    }

    if (low < 0 || low >= ptrdiff_t(materials.size())) return defaultMaterial();
    return materials[size_t(low)].id == id ? materials[size_t(low)] : defaultMaterial();
}

}  // namespace LyN::CollisionObject
