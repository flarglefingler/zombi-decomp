#include "World/Objects.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>

#include "Actions/ActionModifier.h"
#include "Animation/AnimationModifier.h"
#include "AiNative/Engine.h"
#include "AiNative/AiNativeModifier.h"
#include "CollisionObject/COB.h"
#include "CollisionObject/CollisionModifier.h"
#include "Camera/CameraModifier.h"
#include "Gear/Logging/Log.h"
#include "Gear/Perf.h"
#include "Dynamics/DynamicsModifier.h"
#include "K3D/LightModifier.h"
#include "K3D/LensFlare.h"
#include "K3D/EffectModifier.h"
#include "K3D/GpuSprite/ShapeSpriteGen.h"
#include "Events/EventModifier.h"
#include "K3D/Visual/VisualModifier.h"
#include "UserManager/UserManager.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "NodeNetwork/NodeNetwork.h"
#include "NavigationModifier/NavModifier.h"
#include "Math/Matrices.h"
#include "Objects/ObjectModifier.h"
#include "Objects/Object.h"
#include "K3D/RenderParamsManager.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKitModifier.h"
#include "Sound/SnlModifier.h"
#include "Script/ScriptModifier.h"
#include "World/ObjectLists.h"
#include "World/World.h"
#include "Texts/DialogSDK.h"
#include "Particles/ParticleModifier.h"
#include "Particles/ParticleSystem.h"
#include "Zones/ZoneModifier.h"
#include "Tables/TableModifier.h"
#include "Gear/Logging/Trace.h"

// ObjectsPass: the part of the world's object set that runs and ends a frame. It holds the object pass (objectActive,
// pass: the universe, the world modifiers and the objects by apply rank), the frame's end and render preparation
// (endFrame, prepare), the object references and destroying (refMake, destroy, modifierRelease), the queued changes
// and the flush that deletes destroyed objects (changed, flush, place), and the render items the world hands the
// renderer (visualItems, particleItems, trailItems, effectItems, eventVideoFrames, renderUpdate, lightItems).
// Was: part 5 of 5 of the old Objects source (lyn/wor, lines 1420 to the end), split in wave 5.6 with no function
// touched. The other parts: Objects (construction), ObjectsLevel (the level load), ObjectsRegistry (taking objects in)
// and ObjectsModifiers (the world modifiers, the pauses, the frame end).
// Docs: docs/deviations.md T22 (the level's objects in the engine's world), T27 (the flush), T73 (material animation
// items), T159 (the object pass's copies).

namespace LyN::World {

namespace {

// An object's run-time flags (+0x18) and control bits (+0x14) that the object pass and the flush read (0x602FE0,
// 0x630A10, 0x632E70).
constexpr u32 kFlagSectorInactive = 0x10000u;      // +0x18: its sectors are inactive (set and cleared by 0x632E70)
constexpr u32 kControlApplyHeldOff = 0x20000000u;  // +0x14: with it the applied bit 0x400 doesn't count ([I] untraced)

// The object pass has one list per apply rank (+0x423C + rank * 0xC): a rank is a byte (mu8_ApplyPrio, +0x24).
constexpr size_t kApplyRankCount = 256;

// The change flags an object queues for its flush (Objects::changed, 0x62F3F0): bit 1 the render state, 2 the matrix,
// 4 the volume. The flush places an object that has any of the last three (0x63E1E0) and hands the rest, then the
// render state last, to its modifiers (0x63DB30).
constexpr u32 kChangeRenderState = 1u;
constexpr u32 kChangeMatrix = 2u;  // the object's matrix (GameObject::matrixSetM44's flag)
constexpr u32 kChangesThatPlace = 7u;

// A destroyed object's countdown (+0x90) once its deletion has run, until the walk frees it: a call that destroys or
// unloads it again finds it gone
constexpr u16 kDeletedCountdown = 0xFFFFu;

// SLib's object events (0xC31AA0 cases 0xE .. 0x12) that the world sends from its passes (0x630A10, 0x6311A0).
constexpr u32 kSoundEventDestroyed = u32(LyN::Sound::System::ObjectEvent::Destroyed);
constexpr u32 kSoundEventSectorInactive = u32(LyN::Sound::System::ObjectEvent::SectorInactive);
constexpr u32 kSoundEventSectorActive = u32(LyN::Sound::System::ObjectEvent::SectorActive);

// An object's dynamic state (mu8_DynamicState, +0x4D) that a level visual's item carries (1 to 4); anything else is 0.
// [I] the range is the code's own, the states of the exe's visuals aren't named.
constexpr u8 kItemDynamicStateFirst = 1;
constexpr u8 kItemDynamicStateLast = 4;

}  // namespace

bool Objects::objectActive(const LyN::Objects::GameObject& object) const {
    if (object.appliedByOwner || object.destroyed || object.initPending || object.initFinishPending ||
        (object.flags & (kFlagPausedLevel0 | kFlagPausedLevel1)))
        return false;

    return sectorsActive(object.sectors, object.control) &&
           (object.control & LyN::Objects::GameObject::kControlApplied) && !(object.control & kControlApplyHeldOff);
}

void Objects::pass(f32 dt, bool loadingSession) {
    // Kept whole (about 100 lines, under the size that asks for a cut): its steps (the universe, the worlds' modifiers,
    // the objects by apply rank) share the pass's locals and the `applies` test.
    // 0x601010: for the main world (+8 & 1) the AI universe first (0x61DDA0: its modifier's apply),
    // whatever the pause; then (unless the engine's own pause, 0x5FE9D0) every world's own modifiers
    // (0x6A21D0: each applied one's apply, then its after-apply callbacks), then the objects
    {
        Gear::perf::Scope scope(Gear::perf::kUniverse);
        if (universe_) universe_->apply(dt);
    }

    for (const auto& worldModifier : worldModifiers_) {
        // 0x601010 skips a world's modifiers while its load flag (+0x58 & 4)
        // is set (0x60E420 / 0x60D9F0). [I, T289] With the host's sliced
        // commit, hold a fresh SCR instance through the session's deferred
        // reinit, which restores authored object flags and transforms.
        if (loadingSession || reinit_)
            if (const auto* script = dynamic_cast<const LyN::Script::Modifier*>(worldModifier.get());
                script && !script->started())
                continue;

        worldModifier->apply(dt);
        worldModifier->callbacksRun(ai::kCallbackAfterApply);
    }

    // (a table's shape objects are applied by their table, Tables/TableModifier.h.) An object applies when
    // 0x602FE0: the player raises its sector and the sector's au32_Actif links through
    // ViD_SectoUpdateApply (0x602340). The object's +0x10000 inactive bit is updated by
    // 0x632E70; on a transition 0x630A10 tells applied modifiers and their owners. Sector 0
    // and control +0x40000 are always active. The apply bit alone must not run an upstairs
    // sleeper whose sector has no active count.
    auto applies = [this](LyN::Objects::GameObject& object) {
        if (object.appliedByOwner || object.destroyed || (object.flags & (kFlagPausedLevel0 | kFlagPausedLevel1)))
            return false;

        // [I] Not before its init: the asynchronous load's walk runs in slices between the passes
        // (docs/deviations.md T22), and not before the end of the load's init either (initFinishPending)
        if (object.initPending || object.initFinishPending) return false;

        const bool sectorActive = sectorsActive(object.sectors, object.control);
        const bool wasInactive = (object.flags & kFlagSectorInactive) != 0;
        if (sectorActive != !wasInactive) {
            if (sectorActive)
                object.flags &= ~kFlagSectorInactive;
            else
                object.flags |= kFlagSectorInactive;

            // 0x630A10 tells SLib first
            soundObjectEvent(sectorActive ? kSoundEventSectorActive : kSoundEventSectorInactive, object);
            for (const auto& modifier : object.modifiers())
                if (modifier->applied()) modifier->applyChanged(sectorActive, true);
        }

        return sectorActive && (object.control & LyN::Objects::GameObject::kControlApplied) &&
               !(object.control & kControlApplyHeldOff);
    };

    // The world's lists by apply rank (+0x423C + rank × 0xC), walked rank after rank with each
    // list's count read live, each object tested when it's reached (0x602FE0: its sectors and its
    // control's applied bit): one that an earlier rank switched on in this pass (the puppet a swap
    // makes the actor's, 0x100E47B0, OBJ_ControlApplySet) applies in it, and one switched off
    // doesn't (a bed's cinematic event, which the sleep's stop at rank 10 switches off, 0x100FA230,
    // doesn't start again at its rank 32). [I] (T159) A copy (OBJ_Duplicate's, +0x18 & 0x10000000)
    // that applied at the pass's start still applies once when an earlier rank has switched it off
    // since (the exe skips it): the copies the level's init walk makes between the passes
    // (docs/deviations.md T22) are switched off by their makers before their first apply otherwise,
    // and some never start (the safe house's hanging zombie's signals replayed every frame). An
    // object made during the pass (OBJ_Duplicate: 0x633320 -> 0x610030 -> 0x6108D0 appends it to
    // its rank's list at once) is applied in this pass when its rank is the current one or a later
    // one, after the object that made it (a thrown projectile, made at rank 30, starts at its rank
    // 32 before the physics step), and in the next pass otherwise
    Gear::perf::Scope objectScope(Gear::perf::kWorldObjects);

    // (the lists of the last pass, emptied, with their storage; a pass reached from inside the pass finds them
    // taken and makes its own)
    std::vector<std::vector<PassEntry>> lists = std::move(passLists_);
    lists.resize(kApplyRankCount);
    for (auto& list : lists) list.clear();

    size_t seen = objects_.size();
    for (size_t i = 0; i < seen; i++)
        lists[objects_[i]->applyRank].push_back({objects_[i].get(), applies(*objects_[i])});

    for (size_t rank = 0; rank < lists.size(); rank++) {
        for (size_t index = 0; index < lists[rank].size(); index++) {
            LyN::Objects::GameObject* object = lists[rank][index].object;
            if (!applies(*object) && (!lists[rank][index].applied || !object->duplicated)) continue;

            // A hierarchy's child at its local in its father as he is now (Objects/GameObject.h, [I])
            if (object->father) {
                if (object->father->destroyed) {
                    object->fatherSet(nullptr);
                } else {
                    const Gear::Mat4 childWorld = LyN::Math::mul(object->hierarchyLocal, object->father->matrix);
                    object->hierarchyMatrixSet(childWorld);
                }
            }

            applying_ = object->serial;
            object->apply(dt);
            applying_ = 0;

            for (; seen < objects_.size(); seen++) {
                LyN::Objects::GameObject& made = *objects_[seen];
                if (applies(made) && rank <= made.applyRank) lists[made.applyRank].push_back({&made, true});
            }
        }
    }

    passLists_ = std::move(lists);

    // (the physics steps, 0xB690A0 / 0xB68FA0 / 0xB68CA0: not here; the MOTION worlds step once a frame after
    // the old-transform pass, 0x647E00(1), in the host's frame, Motion/PhysicsWorld.h Physics::update)
    if (users_) users_->objectPassEnd();  // 0x4632E0
}

void Objects::endFrame() {
    // 0xB7F900 (the frame's, before the old-transform pass 0x610BE0): the sweep-and-prune manager frees a suspended
    // reference while it keeps more than ten
    if (collision_ && collision_->snp) collision_->snp->trim();

    for (const auto& object : objects_)
        for (const auto& modifier : object->modifiers()) modifier->frameEnd();
}

void Objects::prepare() {
    // 0x63B910: K3D's render parameters forget the last frame's sources (0x6A6920)
    if (renderParams_) renderParams_->globalsClear();

    // 0x63B9C0 -> 0x63D8B0 on each visible object: its modifiers whose flags have 0x2002, vt+0x3C.
    // [I] Every object in the world, every modifier: the visible objects' lists (+0x453C, by
    // sector) and the modifier flags aren't mirrored
    // (a table's shape objects get theirs from their table, 0x69E7C0)
    for (size_t i = 0; i < objects_.size(); i++) {
        LyN::Objects::GameObject* object = objects_[i].get();
        if (object->appliedByOwner || object->destroyed) continue;

        for (const auto& modifier : object->modifiers()) modifier->prepare();
    }

    // Each world's 0x6A2270: its applied own modifiers' vt+0x3C (the render-parameter blocks register,
    // RenderParams/RenderParamsModifier.h), [I] the worlds in the order their modifiers were loaded
    for (const auto& worldModifier : worldModifiers_)
        if (worldModifier->applied()) worldModifier->prepare();

    // The listeners of event 0x1000000 (0x463950): the views manager's views
    if (users_) users_->prepareEnd();
}

LyN::Objects::ObjectRef* Objects::refMake(LyN::Objects::GameObject& object) {
    // A reference made for an object already destroyed (OBJ_ObjRefGet in a gamecode instance's
    // destructor at the flush: the DLL's lists' removals take one, 0x10006150) resolves to null like
    // those destroy() cleared, since the object is freed at the flush
    refs_.push_back(std::make_unique<LyN::Objects::ObjectRef>());
    refs_.back()->object = object.destroyed ? nullptr : &object;

    return refs_.back().get();
}

void Objects::soundObjectEvent(u32 code, const LyN::Objects::GameObject& object) const {
    if (eventSound_) eventSound_->objectEvent(static_cast<LyN::Sound::System::ObjectEvent>(code), &object);
}

void Objects::destroy(LyN::Objects::GameObject& object) {
    // 0x632A60(1) (OBJ_DestroyRequest, 0x6CDCF0; a table's shape copies, 0x6A0460): once (+0x18 & 2), the handles
    // let go, flagged, a countdown of at least one visit (+0x90) and, without a group above it (+0x60), put in the
    // deletion queue (+0x418C) that 0x6014C0 walks at the frame's tail. Its pending changes stay: the frame's
    // flush (0x610AE0) still hands them to its modifiers, and it leaves the change queue with its deletion
    // (0x632690 -> 0x6105A0)
    if (object.destroyed) return;

    object.destroyed = true;
    for (const auto& ref : refs_)
        if (ref->object == &object) ref->object = nullptr;

    object.destroyCountdown = 1;
    if (!object.group) destroyQueue_.push_back(&object);
}

void Objects::unload(LyN::Objects::GameObject& object) {
    // The exe's direct deletions (0x6311A0): the object leaves at the next walk's first visit, with no wait; one that
    // is destroyed and waiting in the queue loses its wait. (The exe's unload takes a group member from the world's
    // list, where destroy leaves it out of the queue: here it goes in, to be deleted at the walk too)
    if (object.destroyCountdown == kDeletedCountdown) return;

    destroy(object);
    object.destroyCountdown = 0;
    if (std::find(destroyQueue_.begin(), destroyQueue_.end(), &object) == destroyQueue_.end())
        destroyQueue_.push_back(&object);
}

void Objects::modifierRelease(std::unique_ptr<LyN::Objects::Modifier> modifier) {
    if (!modifier) return;

    if (auto* table = dynamic_cast<LyN::Tables::Modifier*>(modifier.get())) table->teardown();
    if (worldCallbacks_) worldCallbacks_->remove(modifier.get());
    if (users_) users_->modifierDestroyed(modifier->handle());

    modifierForget(modifier.get());
    releasedModifiers_.push_back(std::move(modifier));
}

void Objects::changed(LyN::Objects::GameObject& object, u32 flags) {
    // 0x62F3F0: queued when it had no change pending (0x60CEB0)
    if (object.pendingChanges == 0) changed_.push_back(&object);
    object.pendingChanges |= flags;
}

void Objects::flush() {
    // 0x610AE0: the queued changes (the deletion queue is the frame's tail, deletionRun)
    const std::vector<LyN::Objects::GameObject*> changedObjects = std::move(changed_);
    changed_.clear();
    for (LyN::Objects::GameObject* object : changedObjects) {
        const u32 changes = object->pendingChanges;
        if (matrixObserver_ && (changes & kChangeMatrix) && object->level && !object->duplicated)
            matrixObserver_(*object);
        if (changes & ~kChangeRenderState) object->stateChange(changes & ~kChangeRenderState);
        if (changes & kChangesThatPlace) place(*object, true);  // 0x63E1E0
        if (changes & kChangeRenderState) object->stateChange(changes & kChangeRenderState);
        object->pendingChanges = 0;
    }
}

void Objects::deletionRun() {
    // 0x6014C0, run by 0x603290 under the device lock after the frame's draw: the queue walked from its start,
    // its size read at every step. An object whose countdown is 0 and whose modifiers all agree (0x6309A0: each
    // modifier's vt+0xC, which none of the 49 modifier classes overrides: every vtable of the exe has the base's
    // `return 1`, 0x608930) is deleted (0x6311A0(0, 0)) and swapped out of the queue by the last entry
    // (0x6425F0); one that still counts takes one off. The exe also clears the object's owner-world word (+0x54,
    // 0x633BA0) and recomputes its rendered bit (0x632D10) at every visit, both already done by the destroy
    // here. The exe stops the walk after the first deletion past 5 ms of wall clock (the rest wait for the next
    // frame): not mirrored, a deterministic walk never runs out (docs/deviations.md T27).
    std::vector<const LyN::Objects::GameObject*> deleted;
    for (size_t i = 0; i < destroyQueue_.size(); i++) {
        LyN::Objects::GameObject* object = destroyQueue_[i];
        if (object->destroyCountdown != 0) {
            object->destroyCountdown--;
            continue;
        }

        deleteObject(*object);
        deleted.push_back(object);
        object->destroyCountdown = kDeletedCountdown;
        destroyQueue_[i] = destroyQueue_.back();
        destroyQueue_.pop_back();
        i--;  // (the entry that took its place is visited next; i wraps when the first one went)
    }

    deletedErase(deleted);
}

void Objects::deleteDestroyed() {
    // The sweep of a reinit (0x601BC0 -> 0x6311A0 for each copy, then 0x601880 empties the queue) and the world's
    // teardown: every destroyed object, one that waits in the queue as well. Their callbacks can destroy more
    // objects (an actor's teardown destroys its puppet), which go too: the pass repeats until none is left
    std::vector<const LyN::Objects::GameObject*> deleted;
    for (bool more = true; more;) {
        more = false;

        // (by index: a callback can bring objects in)
        for (size_t i = 0; i < objects_.size(); ++i) {
            LyN::Objects::GameObject* object = objects_[i].get();
            if (!object->destroyed || object->destroyCountdown == kDeletedCountdown) continue;

            deleted.push_back(object);
            more = true;
            deleteObject(*object);
            object->destroyCountdown = kDeletedCountdown;
        }
    }

    destroyQueue_.clear();
    deletedErase(deleted);
}

void Objects::deleteObject(LyN::Objects::GameObject& object) {
    // 0x6311A0 first runs SLib's event (the instances that follow it let go), then each of the modifiers' callbacks of
    // 0xDFFFF (0x630940: an effect object's BeforeDestroy_CB) and, for one OBJ_DestroyRequest destroyed (control
    // 0x1000000), of 0xEFFFF (an entity's BeforeDestroy_CB), then (0x632690) a table's link to it is undone
    // (its +0x58's table, 0x6A0C70, 0x6A09F0). [I] Its other work (0x6103D0) isn't mirrored.
    soundObjectEvent(kSoundEventDestroyed, object);
    for (const auto& modifier : object.modifiers()) modifier->callbacksRun(ai::kCallbackBeforeDestroy);

    if (object.control & LyN::Objects::GameObject::kControlDestroyRequested)
        for (const auto& modifier : object.modifiers()) modifier->callbacksRun(ai::kCallbackBeforeDestroyRequested);

    if (object.tableLink && object.tableLink->table) object.tableLink->table->linkForget(object);

    // Its table's links undone (0x6A0AA0, the table's vt+0x14): its shapes' copies deleted (they go in this walk
    // too), the objects linked to it let go
    for (const auto& modifier : object.modifiers())
        if (auto* table = dynamic_cast<LyN::Tables::Modifier*>(modifier.get())) table->teardown();

    // Its AI modifiers' teardown (0x7049A0 -> 0x706450(0)) takes their world callbacks out (0x6059A0)
    if (worldCallbacks_)
        for (const auto& modifier : object.modifiers()) worldCallbacks_->remove(modifier.get());

    // Each modifier's destructor (0x63E9F0, the modifiers' base part) tells the listeners of event 0x8000000 it goes
    // (0x463F10): the gamecode's paf listeners drop its records. [I] Told here, at the deletion, rather than in the
    // destructors
    if (users_)
        for (const auto& modifier : object.modifiers()) users_->modifierDestroyed(modifier->handle());

    // A COB modifier's destructor (0x6B9A50) frees its sweep-and-prune reference (0xBB66D0): the instance leaves
    // the DYN's pairs
    for (const auto& modifier : object.modifiers())
        if (auto* collisionModifier = dynamic_cast<LyN::CollisionObject::Modifier*>(modifier.get()))
            collisionModifier->release();

    // A DYN modifier's destructor (0x74DE10) frees its reference the same way
    for (const auto& modifier : object.modifiers())
        if (auto* dynModifier = dynamic_cast<LyN::Dynamics::Modifier*>(modifier.get())) dynModifier->dyn.snpRelease();
}

void Objects::deletedErase(const std::vector<const LyN::Objects::GameObject*>& deleted) {
    if (deleted.empty()) {
        releasedModifiers_.clear();
        return;
    }

    const auto isDeleted = [&](const LyN::Objects::GameObject* object) {
        return std::find(deleted.begin(), deleted.end(), object) != deleted.end();
    };

    // Out of the level's list too (a picked-up item is the first level object a run destroys), its scene draws hidden
    // from then on (the world drops the object and its visuals with it)
    for (const LyN::Objects::GameObject* object : level_) {
        if (!isDeleted(object) || object->unloaded) continue;

        LyN::K3D::ObjectPlacement goneObject;
        goneObject.objectKey = object->key();
        goneObject.transform = object->matrix;
        goneObject.sectors = object->sectors;
        goneObject.lightsVisible = false;
        for (const auto& modifier : object->modifiers())
            if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get());
                visual && visual->sceneDrawn())
                goneObject.hiddenVisuals.push_back(visual->fileKey());
            else if (const auto* flare = dynamic_cast<const LyN::K3D::LensFlareModifier*>(modifier.get()))
                goneObject.lensFlares.push_back(
                    {flare->fileKey(), false, flare->intensity()});  // (its instance goes with it)
        gone_.push_back(std::move(goneObject));
    }

    const size_t levelBefore = level_.size(), objectsBefore = objects_.size();
    level_.erase(std::remove_if(level_.begin(), level_.end(), isDeleted), level_.end());

    // (out of their hierarchies first: 0x62F1D0's lists keep no deleted object; out of the change queue, 0x6105A0)
    for (const auto& object : objects_)
        if (isDeleted(object.get())) {
            object->hierarchyLeave();
            object->pendingChanges = 0;
        }

    changed_.erase(std::remove_if(changed_.begin(), changed_.end(), isDeleted), changed_.end());
    objects_.erase(std::remove_if(objects_.begin(), objects_.end(),
                                  [&](const auto& object) {
                                      if (!isDeleted(object.get())) return false;
                                      serialObjects_.erase(object->serial);
                                      return true;
                                  }),
                   objects_.end());
    if (level_.size() != levelBefore || objects_.size() != objectsBefore) lists_.invalidate();

    // The released modifiers' shape copies are gone now: nothing names them any more
    releasedModifiers_.clear();
}

void Objects::place(LyN::Objects::GameObject& object, bool changes) const {
    // 0x63E1E0: an object without a secto mask stays in sector 0 unless its exceptions add
    // sectors; with one, the sectors its volume (+0x64, obj::GameObject::volumeUpdate) overlaps, or
    // without one its position's. A table's shape object (+0x18 & 0x200) isn't placed: it keeps
    // the sectors its copy took from its owner (Tables/TableModifier.h).
    if (object.ownerSectors) return;

    const LyN::K3D::SectorList before = object.sectors;
    const Gear::Vec3 position{object.matrix.at(0, 3), object.matrix.at(1, 3), object.matrix.at(2, 3)};
    if (object.volume && sectors_) {
        // By its components' volume: a level object's as the scene placed it (K3D/ObjectVolume.h),
        // a run-time object's from its last flag 4 (obj::GameObject::volumeUpdate)
        object.sectors = LyN::K3D::placeObject(*sectors_, *object.volume, object.control, object.sectoMask,
                                               object.sectoExceptions, object.matrix)
                             .sectors;
    } else if (sectors_ && !sectors_->empty()) {
        object.sectors = sectors_->objectSectors(object.sectoMask, object.sectoExceptions, nullptr, false, position);
    } else {
        object.sectors = LyN::K3D::SectorList{};
    }

    // A change hands the modifiers 0x101 (registered again in the new sectors). [I] Not at load
    // (the engine's first placement isn't the exe's 0x610030 path)
    const bool same = before.count == object.sectors.count &&
                      std::equal(before.sector, before.sector + before.count, object.sectors.sector);
    if (changes && !same) object.stateChange(kChangeSectorsMoved);
}

void Objects::visualItemsInto(std::vector<LyN::K3D::VisualItem>& out, bool filtered, u32 required, u32 excluded) const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> expected, visited;
    if (check) expected = ObjectsCheck::shownVisuals(*this);
    size_t count = 0;

    // (the items are reused from call to call: an item's vectors keep their capacity)
    auto nextItem = [&]() -> LyN::K3D::VisualItem& {
        if (count == out.size()) out.emplace_back();
        return out[count++];
    };

    for (const auto& entry : lists_.visuals()) {
        const LyN::Objects::GameObject* object = entry.object;
        if (object->destroyed) continue;

        const LyN::K3D::VisualModifier* visual = entry.modifier;
        if (!visual->itemShown()) continue;
        if (check) visited.push_back(visual);

        // (a view's viewport test, 0x47D820, on the bits the item will carry: the others aren't made)
        if (filtered &&
            ((visual->viewportVisibility() & required) != required || (visual->viewportVisibility() & excluded) != 0))
            continue;

        LyN::K3D::VisualItem& item = nextItem();
        visual->itemInto(item);
        if (visual->sceneDrawn()) {
            // [I] A level object's visual drawn as an item (its material animation): its
            // object's flags, matrix and dynamic state aren't kept (a level object's are the
            // scene's: its changes aren't flushed), so the scene's rule for its draw
            // (placements) and its object's matrix, sectors and dynamic state stand in
            item.transform = object->matrix;
            item.sectors = object->sectors;
            item.dynamicState =
                object->dynamicState >= kItemDynamicStateFirst && object->dynamicState <= kItemDynamicStateLast
                    ? object->dynamicState
                    : 0;
        }
    }

    out.resize(count);
    if (check) ObjectsCheck::compare(filtered ? "visualItems (a view's)" : "visualItems", visited, expected);
}

const std::vector<LyN::K3D::VisualItem>& Objects::visualItems() const {
    visualItemsInto(visualItems_, false, 0, 0);
    return visualItems_;
}

const std::vector<LyN::K3D::VisualItem>& Objects::visualItems(u32 required, u32 excluded) const {
    visualItemsInto(visualItemsView_, true, required, excluded);
    return visualItemsView_;
}

const std::vector<LyN::Particles::ParticleItem>& Objects::particleItems() const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> visited;
    particleItems_.clear();
    for (const auto& entry : lists_.particles()) {
        if (entry.object->destroyed || !entry.modifier->registered()) continue;
        if (check) visited.push_back(entry.modifier);

        particleItems_.push_back(entry.modifier->item());
    }

    if (check) ObjectsCheck::compare("particleItems", visited, ObjectsCheck::registeredParticles(*this));
    return particleItems_;
}

const std::vector<LyN::K3D::TrailItem>& Objects::trailItems() const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> visited;
    trailItems_.clear();
    for (const auto& entry : lists_.trails()) {
        if (entry.object->destroyed || !entry.modifier->registered()) continue;
        if (check) visited.push_back(entry.modifier);

        trailItems_.push_back(entry.modifier->item());
    }

    if (check) ObjectsCheck::compare("trailItems", visited, ObjectsCheck::registeredTrails(*this));
    return trailItems_;
}

const std::vector<const LyN::K3D::EffectModifier*>& Objects::effectItems() const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> visited;
    effectItems_.clear();
    for (const auto& entry : lists_.effects()) {
        if (entry.object->destroyed || !entry.modifier->registered()) continue;
        if (check) visited.push_back(entry.modifier);

        effectItems_.push_back(entry.modifier);
    }

    if (check) ObjectsCheck::compare("effectItems", visited, ObjectsCheck::registeredEffects(*this));
    return effectItems_;
}

const std::vector<LyN::Events::EventVideoFrame>& Objects::eventVideoFrames() const {
    lists_.update(objects_, level_);
    eventVideoFrames_.clear();

    // (the events with video tracks only: the others give no frames)
    for (const auto& entry : lists_.videoEvents())
        if (!entry.object->destroyed) entry.modifier->videoFramesAppend(eventVideoFrames_);

    if (ObjectsCheck::enabled()) ObjectsCheck::compareVideoFrames(eventVideoFrames_, ObjectsCheck::videoFrames(*this));

    return eventVideoFrames_;
}

void Objects::renderUpdate(f32 dt, Gear::Vec3 viewBackward) {
    matAnimCommands_.run();
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> expectedSkeletons, visitedSkeletons, expectedUpdates, visitedUpdates;
    if (check) {
        expectedSkeletons = ObjectsCheck::levelSkeletons(*this);
        expectedUpdates = ObjectsCheck::renderUpdates(*this);
    }

    // [I: T73] Level visuals normally use the scene's prebuilt draws. A material animation or a
    // changed skeleton moves a visual onto the runtime item path. Place its skin before that
    // first draw, even if no bone has moved: 0x632250 queues initial flag 2, delivered to
    // the skeleton by 0x63DB30, then 0x6382C0 -> 0x63DAC0 places the skin.
    for (u32 index : lists_.levelSkeletons()) {
        const ObjectLists::LevelEntry& entry = lists_.level()[index];
        if (entry.object->destroyed) continue;

        LyN::Skeleton::Modifier* skeleton = entry.skeleton;
        if (check) visitedSkeletons.push_back(skeleton);

        bool fresh = false;
        for (u32 i = entry.visuals[0]; i < entry.visuals[1]; i++) {
            LyN::K3D::VisualModifier* visual = lists_.levelVisuals()[i];
            if (!visual->sceneDrawn()) continue;
            if (check) visitedSkeletons.push_back(visual);
            if (!visual->skinned() || visual->skinPosed()) continue;
            if (!skeleton->posed() && !visual->drawnAsItem()) continue;

            visual->skinPosedSet();
            fresh = true;
        }

        if (fresh) skeleton->stateChange(2);
    }

    // Every modifier of the world's objects had its renderUpdate called, in order; only these four classes have
    // one (a trail first takes the view's backward axis). An object destroyed is skipped whole: its flag is read when
    // the sweep reaches the object (its entries are together), not again for each modifier
    const LyN::Objects::GameObject* current = nullptr;
    bool skip = false;
    for (size_t i = 0; i < lists_.renderUpdates().size(); i++) {
        const ObjectLists::RenderUpdateEntry entry = lists_.renderUpdates()[i];
        if (entry.object != current) {
            current = entry.object;
            skip = current->destroyed;
        }

        if (skip) continue;
        if (check) visitedUpdates.push_back(entry.modifier);
        if (entry.trail) entry.trail->setViewBackward(viewBackward);

        entry.modifier->renderUpdate(dt);
    }

    if (check) {
        ObjectsCheck::compare("renderUpdate's level skeletons", visitedSkeletons, expectedSkeletons);
        ObjectsCheck::compare("renderUpdate", visitedUpdates, expectedUpdates);
    }

    // 0x480830: after the update list (0x48D630, the shape sprite generators among it) the GPU
    // sprite packs' clock advances by the render's dt (0x499180)
    spritePacks_.advance(dt);
}

const std::vector<LyN::K3D::LightItem>& Objects::lightItems() const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> visited;
    lightItems_.clear();
    for (const auto& entry : lists_.lights()) {
        // Lights rendered from load are already in the scene's static light list. A level
        // light hidden at load is absent from that list, but OBJ_ControlRenderSet can register
        // its modifier later (0x630B40 -> 0x63DB30 -> 0x759340), as MDF_ControlRenderSet can a
        // light whose file doesn't render (0x752BE0 -> 0x6375C0). Take that registered item
        // through the same live visibility path as a duplicated object's light.
        const LyN::Objects::GameObject* object = entry.object;
        const bool sceneLights = object->level && (object->control & LyN::Objects::kControlRenderInit);
        const LyN::K3D::LightModifier* light = entry.modifier;

        if (!light->registered() || (sceneLights && light->fileRendered())) continue;
        if (check) visited.push_back(light);

        lightItems_.push_back(light->item());
    }

    if (check) ObjectsCheck::compare("lightItems", visited, ObjectsCheck::registeredLights(*this));
    return lightItems_;
}

}  // namespace LyN::World
