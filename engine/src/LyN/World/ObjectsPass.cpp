#include "World/Objects.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>

#include "Actions/ActionModifier.h"
#include "Animation/AnimationModifier.h"
#include "AiNative/ClassRegistrator.h"
#include "AiNative/Instance.h"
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
#include "Math/matrix.h"
#include "Objects/ObjectModifier.h"
#include "Objects/Object.h"
#include "K3D/RenderParamsManager.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKitModifier.h"
#include "Sound/SnlModifier.h"
#include "Script/modifier.h"
#include "Script/world_reinit.h"
#include "World/ObjectLists.h"
#include "World/World.h"
#include "Texts/TextModifier.h"
#include "Particles/ParticleModifier.h"
#include "Particles/ParticleSystem.h"
#include "Zones/ZoneModifier.h"
#include "Tables/TableModifier.h"
#include "Gear/Logging/Trace.h"

// ObjectsPass (part 5 of 5 of the old Objects source, split in wave 5.6, no function touched): the object pass,
// the frame end, the references, destroying and releasing, the flush and the visual and effect items.

namespace LyN::World {

bool Objects::objectActive(const LyN::Objects::GameObject& o) const {
    if (o.appliedByOwner || o.destroyed || o.initPending || o.initFinishPending || (o.flags & 0x300000u)) return false;
    return sectorsActive(o.sectors, o.control) && (o.control & LyN::Objects::GameObject::kControlApplied) &&
           !(o.control & 0x20000000u);
}

void Objects::pass(f32 dt, bool loadingSession) {
    // 0x601010: for the main world (+8 & 1) the AI universe first (0x61DDA0: its modifier's apply),
    // whatever the pause; then (unless the engine's own pause, 0x5FE9D0) every world's own modifiers
    // (0x6A21D0: each applied one's apply, then its after-apply callbacks), then the objects
    {
        Gear::perf::Scope scope(Gear::perf::kUniverse);
        if (universe_) universe_->apply(dt);
    }

    for (const auto& m : worldModifiers_) {
        // 0x601010 skips a world's modifiers while its load flag (+0x58 & 4)
        // is set (0x60E420 / 0x60D9F0). [I, T289] With the host's sliced
        // commit, hold a fresh SCR instance through the session's deferred
        // reinit, which restores authored object flags and transforms.
        if (loadingSession || reinit_)
            if (const auto* script = dynamic_cast<const LyN::Script::Modifier*>(m.get()); script && !script->started())
                continue;
        m->apply(dt);
        m->callbacksRun(ai::kCallbackAfterApply);
    }

    // (a table's shape objects are applied by their table, Tables/TableModifier.h.) An object applies when
    // 0x602FE0: the player raises its sector and the sector's au32_Actif links through
    // ViD_SectoUpdateApply (0x602340). The object's +0x10000 inactive bit is updated by
    // 0x632E70; on a transition 0x630A10 tells applied modifiers and their owners. Sector 0
    // and control +0x40000 are always active. The apply bit alone must not run an upstairs
    // sleeper whose sector has no active count.
    auto applies = [this](LyN::Objects::GameObject& o) {
        if (o.appliedByOwner || o.destroyed || (o.flags & 0x300000u)) return false;

        // [I] Not before its init: the asynchronous load's walk runs in slices between the passes
        // (docs/deviations.md T22), and not before the end of the load's init either (initFinishPending)
        if (o.initPending || o.initFinishPending) return false;
        const bool sectorActive = sectorsActive(o.sectors, o.control);
        const bool wasInactive = (o.flags & 0x10000u) != 0;
        if (sectorActive != !wasInactive) {
            if (sectorActive)
                o.flags &= ~0x10000u;
            else
                o.flags |= 0x10000u;
            soundObjectEvent(sectorActive ? 0x12 : 0x11, o);  // 0x630A10 tells SLib first
            for (const auto& m : o.modifiers())
                if (m->applied()) m->applyChanged(sectorActive, true);
        }

        return sectorActive && (o.control & LyN::Objects::GameObject::kControlApplied) && !(o.control & 0x20000000u);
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
    lists.resize(256);
    for (auto& list : lists) list.clear();
    size_t seen = objects_.size();
    for (size_t i = 0; i < seen; i++)
        lists[objects_[i]->applyRank].push_back({objects_[i].get(), applies(*objects_[i])});
    for (size_t rank = 0; rank < lists.size(); rank++) {
        for (size_t k = 0; k < lists[rank].size(); k++) {
            LyN::Objects::GameObject* o = lists[rank][k].object;
            if (!applies(*o) && (!lists[rank][k].applied || !o->duplicated)) continue;

            // A hierarchy's child at its local in its father as he is now (Objects/GameObject.h, [I])
            if (o->father) {
                if (o->father->destroyed) {
                    o->fatherSet(nullptr);
                } else {
                    const Gear::Mat4 m = LyN::Math::mul(o->hierarchyLocal, o->father->matrix);
                    o->hierarchyMatrixSet(m);
                }
            }

            applying_ = o->serial;
            o->apply(dt);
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
    for (const auto& o : objects_)
        for (const auto& m : o->modifiers()) m->frameEnd();
}

void Objects::prepare() {
    // 0x63B910: K3D's render parameters forget the last frame's sources (0x6A6920)
    if (renderParams_) renderParams_->globalsClear();

    // 0x63B9C0 -> 0x63D8B0 on each visible object: its modifiers whose flags have 0x2002, vt+0x3C.
    // [I] Every object in the world, every modifier: the visible objects' lists (+0x453C, by
    // sector) and the modifier flags aren't mirrored
    // (a table's shape objects get theirs from their table, 0x69E7C0)
    for (size_t i = 0; i < objects_.size(); i++) {
        LyN::Objects::GameObject* o = objects_[i].get();
        if (o->appliedByOwner || o->destroyed) continue;
        for (const auto& m : o->modifiers()) m->prepare();
    }

    // Each world's 0x6A2270: its applied own modifiers' vt+0x3C (the render-parameter blocks register,
    // RenderParams/RenderParamsModifier.h), [I] the worlds in the order their modifiers were loaded
    for (const auto& m : worldModifiers_)
        if (m->applied()) m->prepare();

    // The listeners of event 0x1000000 (0x463950): the views manager's views
    if (users_) users_->prepareEnd();
}

LyN::Objects::ObjectRef* Objects::refMake(LyN::Objects::GameObject& o) {
    // A reference made for an object already destroyed (OBJ_ObjRefGet in a gamecode instance's
    // destructor at the flush: the DLL's lists' removals take one, 0x10006150) resolves to null like
    // those destroy() cleared, since the object is freed at the flush
    refs_.push_back(std::make_unique<LyN::Objects::ObjectRef>());
    refs_.back()->object = o.destroyed ? nullptr : &o;

    return refs_.back().get();
}

void Objects::soundObjectEvent(u32 code, const LyN::Objects::GameObject& object) const {
    if (eventSound_) eventSound_->objectEvent(static_cast<LyN::Sound::System::ObjectEvent>(code), &object);
}

void Objects::destroy(LyN::Objects::GameObject& o) {
    // 0x632A60: flagged (+0x18 | 2), out of the world's lists, deleted later (0x614290). Its
    // pending changes are dropped; the world drops it at the next flush.
    o.destroyed = true;
    for (const auto& r : refs_)
        if (r->object == &o) r->object = nullptr;
    o.pendingChanges = 0;
    changed_.erase(std::remove(changed_.begin(), changed_.end(), &o), changed_.end());
}

void Objects::modifierRelease(std::unique_ptr<LyN::Objects::Modifier> m) {
    if (!m) return;
    if (auto* t = dynamic_cast<LyN::Tables::Modifier*>(m.get())) t->teardown();
    if (worldCallbacks_) worldCallbacks_->remove(m.get());
    if (users_) users_->modifierDestroyed(m->handle());
    modifierForget(m.get());
    releasedModifiers_.push_back(std::move(m));
}

void Objects::changed(LyN::Objects::GameObject& o, u32 flags) {
    // 0x62F3F0: queued when it had no change pending (0x60CEB0)
    if (o.pendingChanges == 0) changed_.push_back(&o);
    o.pendingChanges |= flags;
}

void Objects::flush() {
    // 0x610AE0
    const std::vector<LyN::Objects::GameObject*> list = std::move(changed_);
    changed_.clear();
    for (LyN::Objects::GameObject* o : list) {
        const u32 c = o->pendingChanges;
        if (c & ~1u) o->stateChange(c & ~1u);
        if (c & 7) place(*o, true);  // 0x63E1E0
        if (c & 1) o->stateChange(c & 1);
        o->pendingChanges = 0;
    }

    // The destroyed objects go (0x632A60 queues them at the world's +0x418C, which 0x6014C0 deletes
    // from). Their deletion (0x6311A0) first runs each of their modifiers' callbacks of 0xDFFFF
    // (0x630940: an effect object's BeforeDestroy_CB) and, for one OBJ_DestroyRequest destroyed
    // (control 0x1000000), of 0xEFFFF (an entity's BeforeDestroy_CB), then (0x632690) a table's link
    // to it is undone (its +0x58's table, 0x6A0C70, 0x6A09F0). [I] Its other work (0x6103D0) isn't
    // mirrored. Those callbacks can destroy more objects (an actor's teardown destroys its puppet):
    // 0x6014C0 rereads the queue's count, so they go too; here a pass in the world's order repeats
    // until none is left. The queue's order, its countdown (+0x90, a frame at least) and its 5 ms
    // budget aren't mirrored (docs/deviations.md T27).
    std::vector<const LyN::Objects::GameObject*> deleted;
    for (bool more = true; more;) {
        more = false;

        // (by index: a callback can bring objects in)
        for (size_t i = 0; i < objects_.size(); ++i) {
            LyN::Objects::GameObject* o = objects_[i].get();
            if (!o->destroyed || std::find(deleted.begin(), deleted.end(), o) != deleted.end()) continue;
            deleted.push_back(o);
            more = true;
            soundObjectEvent(0xE, *o);  // 0x6311A0: SLib's event first (the instances that follow it let go)
            for (const auto& m : o->modifiers()) m->callbacksRun(ai::kCallbackBeforeDestroy);
            if (o->control & LyN::Objects::GameObject::kControlDestroyRequested)
                for (const auto& m : o->modifiers()) m->callbacksRun(ai::kCallbackBeforeDestroyRequested);
            if (o->tableLink && o->tableLink->table) o->tableLink->table->linkForget(*o);

            // Its table's links undone (0x6A0AA0, the table's vt+0x14): its shapes' copies destroyed
            // (they go in this flush too), the objects linked to it let go
            for (const auto& m : o->modifiers())
                if (auto* t = dynamic_cast<LyN::Tables::Modifier*>(m.get())) t->teardown();

            // Its AI modifiers' teardown (0x7049A0 -> 0x706450(0)) takes their world callbacks out
            // (0x6059A0)
            if (worldCallbacks_)
                for (const auto& m : o->modifiers()) worldCallbacks_->remove(m.get());

            // Each modifier's destructor (0x63E9F0, the modifiers' base part) tells the listeners of
            // event 0x8000000 it goes (0x463F10): the gamecode's paf listeners drop its records.
            // [I] Told here, at the deletion, rather than in the destructors
            if (users_)
                for (const auto& m : o->modifiers()) users_->modifierDestroyed(m->handle());

            // A COB modifier's destructor (0x6B9A50) frees its sweep-and-prune reference (0xBB66D0): the
            // instance leaves the DYN's pairs
            for (const auto& m : o->modifiers())
                if (auto* c = dynamic_cast<LyN::CollisionObject::Modifier*>(m.get())) c->release();
        }
    }

    // Out of the level's list too (a picked-up item is the first level object a run destroys), its
    // scene draws hidden from then on (the world drops the object and its visuals with it)
    for (const LyN::Objects::GameObject* o : level_) {
        if (!o->destroyed || o->unloaded) continue;
        LyN::K3D::ObjectPlacement g;
        g.objectKey = o->key();
        g.transform = o->matrix;
        g.sectors = o->sectors;
        g.lightsVisible = false;
        for (const auto& m : o->modifiers())
            if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()); v && v->sceneDrawn())
                g.hiddenVisuals.push_back(v->fileKey());
            else if (const auto* f = dynamic_cast<const LyN::K3D::LensFlareModifier*>(m.get()))
                g.lensFlares.push_back({f->fileKey(), false, f->intensity()});  // (its instance goes with it)
        gone_.push_back(std::move(g));
    }

    const size_t levelBefore = level_.size(), objectsBefore = objects_.size();
    level_.erase(
        std::remove_if(level_.begin(), level_.end(), [](const LyN::Objects::GameObject* o) { return o->destroyed; }),
        level_.end());

    // (out of their hierarchies first: 0x62F1D0's lists keep no deleted object)
    for (const auto& o : objects_)
        if (o->destroyed) o->hierarchyLeave();
    objects_.erase(std::remove_if(objects_.begin(), objects_.end(),
                                  [&](const auto& o) {
                                      if (!o->destroyed) return false;
                                      serialObjects_.erase(o->serial);
                                      return true;
                                  }),
                   objects_.end());
    if (level_.size() != levelBefore || objects_.size() != objectsBefore) lists_.invalidate();

    // The released modifiers' shape copies are gone now: nothing names them any more
    releasedModifiers_.clear();
}

void Objects::place(LyN::Objects::GameObject& o, bool changes) const {
    // 0x63E1E0: an object without a secto mask stays in sector 0 unless its exceptions add
    // sectors; with one, the sectors its volume (+0x64, obj::GameObject::volumeUpdate) overlaps, or
    // without one its position's. A table's shape object (+0x18 & 0x200) isn't placed: it keeps
    // the sectors its copy took from its owner (Tables/TableModifier.h).
    if (o.ownerSectors) return;
    const LyN::K3D::SectorList before = o.sectors;
    const Gear::Vec3 pos{o.matrix.at(0, 3), o.matrix.at(1, 3), o.matrix.at(2, 3)};
    if (o.volume && sectors_) {
        // By its components' volume: a level object's as the scene placed it (K3D/ObjectVolume.h),
        // a run-time object's from its last flag 4 (obj::GameObject::volumeUpdate)
        o.sectors =
            LyN::K3D::placeObject(*sectors_, *o.volume, o.control, o.sectoMask, o.sectoExceptions, o.matrix).sectors;
    } else if (sectors_ && !sectors_->empty()) {
        o.sectors = sectors_->objectSectors(o.sectoMask, o.sectoExceptions, nullptr, false, pos);
    } else {
        o.sectors = LyN::K3D::SectorList{};
    }

    // A change hands the modifiers 0x101 (registered again in the new sectors). [I] Not at load
    // (the engine's first placement isn't the exe's 0x610030 path)
    const bool same =
        before.count == o.sectors.count && std::equal(before.sector, before.sector + before.count, o.sectors.sector);
    if (changes && !same) o.stateChange(0x101);
}

void Objects::visualItemsInto(std::vector<LyN::K3D::VisualItem>& out, bool filtered, u32 required, u32 excluded) const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> expected, visited;
    if (check) expected = ObjectsCheck::shownVisuals(*this);
    size_t count = 0;

    // (the items are reused from call to call: an item's vectors keep their capacity)
    auto next = [&]() -> LyN::K3D::VisualItem& {
        if (count == out.size()) out.emplace_back();
        return out[count++];
    };
    for (const auto& e : lists_.visuals()) {
        const LyN::Objects::GameObject* o = e.object;
        if (o->destroyed) continue;
        const LyN::K3D::VisualModifier* v = e.modifier;
        if (!v->itemShown()) continue;
        if (check) visited.push_back(v);

        // (a view's viewport test, 0x47D820, on the bits the item will carry: the others aren't made)
        if (filtered && ((v->viewportVisibility() & required) != required || (v->viewportVisibility() & excluded) != 0))
            continue;
        LyN::K3D::VisualItem& it = next();
        v->itemInto(it);
        if (v->sceneDrawn()) {
            // [I] A level object's visual drawn as an item (its material animation): its
            // object's flags, matrix and dynamic state aren't kept (a level object's are the
            // scene's: its changes aren't flushed), so the scene's rule for its draw
            // (placements) and its object's matrix, sectors and dynamic state stand in
            it.transform = o->matrix;
            it.sectors = o->sectors;
            it.dynamicState = o->dynamicState >= 1 && o->dynamicState <= 4 ? o->dynamicState : 0;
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
    for (const auto& e : lists_.particles()) {
        if (e.object->destroyed || !e.modifier->registered()) continue;
        if (check) visited.push_back(e.modifier);
        particleItems_.push_back(e.modifier->item());
    }

    if (check) ObjectsCheck::compare("particleItems", visited, ObjectsCheck::registeredParticles(*this));
    return particleItems_;
}

const std::vector<LyN::K3D::TrailItem>& Objects::trailItems() const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> visited;
    trailItems_.clear();
    for (const auto& e : lists_.trails()) {
        if (e.object->destroyed || !e.modifier->registered()) continue;
        if (check) visited.push_back(e.modifier);
        trailItems_.push_back(e.modifier->item());
    }

    if (check) ObjectsCheck::compare("trailItems", visited, ObjectsCheck::registeredTrails(*this));
    return trailItems_;
}

const std::vector<const LyN::K3D::EffectModifier*>& Objects::effectItems() const {
    lists_.update(objects_, level_);
    const bool check = ObjectsCheck::enabled();
    std::vector<const LyN::Objects::Modifier*> visited;
    effectItems_.clear();
    for (const auto& e : lists_.effects()) {
        if (e.object->destroyed || !e.modifier->registered()) continue;
        if (check) visited.push_back(e.modifier);
        effectItems_.push_back(e.modifier);
    }

    if (check) ObjectsCheck::compare("effectItems", visited, ObjectsCheck::registeredEffects(*this));
    return effectItems_;
}

const std::vector<LyN::Events::EventVideoFrame>& Objects::eventVideoFrames() const {
    lists_.update(objects_, level_);
    eventVideoFrames_.clear();

    // (the events with video tracks only: the others give no frames)
    for (const auto& e : lists_.videoEvents())
        if (!e.object->destroyed) e.modifier->videoFramesAppend(eventVideoFrames_);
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
        const ObjectLists::LevelEntry& e = lists_.level()[index];
        if (e.object->destroyed) continue;
        LyN::Skeleton::Modifier* skeleton = e.skeleton;
        if (check) visitedSkeletons.push_back(skeleton);
        bool fresh = false;
        for (u32 i = e.visuals[0]; i < e.visuals[1]; i++) {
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
        const ObjectLists::RenderUpdateEntry e = lists_.renderUpdates()[i];
        if (e.object != current) {
            current = e.object;
            skip = current->destroyed;
        }

        if (skip) continue;
        if (check) visitedUpdates.push_back(e.modifier);
        if (e.trail) e.trail->setViewBackward(viewBackward);
        e.modifier->renderUpdate(dt);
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
    for (const auto& e : lists_.lights()) {
        // Lights rendered from load are already in the scene's static light list. A level
        // light hidden at load is absent from that list, but OBJ_ControlRenderSet can register
        // its modifier later (0x630B40 -> 0x63DB30 -> 0x759340), as MDF_ControlRenderSet can a
        // light whose file doesn't render (0x752BE0 -> 0x6375C0). Take that registered item
        // through the same live visibility path as a duplicated object's light.
        const LyN::Objects::GameObject* o = e.object;
        const bool sceneLights = o->level && (o->control & LyN::Objects::kControlRenderInit);
        const LyN::K3D::LightModifier* l = e.modifier;

        if (!l->registered() || (sceneLights && l->fileRendered())) continue;
        if (check) visited.push_back(l);
        lightItems_.push_back(l->item());
    }

    if (check) ObjectsCheck::compare("lightItems", visited, ObjectsCheck::registeredLights(*this));
    return lightItems_;
}

}  // namespace LyN::World
