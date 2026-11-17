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
#include "World/ObjectsModifierId.h"

// ObjectsModifiers (part 4 of 5 of the old Objects source, split in wave 5.6, no function touched): the world
// modifiers (load, lookup, drop), the level set, the pause levels and the world frame end.

namespace LyN::World {

size_t Objects::loadWorldModifiers(u32 worldKey, bool init, bool renderParamsOnly) {
    size_t n = 0;
    if (std::find(worldOrder_.begin(), worldOrder_.end(), worldKey) == worldOrder_.end())
        worldOrder_.push_back(worldKey);

    // (a world's blocks made once, when a kit world is also one of a state's)
    const bool renderParamsMade = !renderParamsWorlds_.insert(worldKey).second;
    try {
        auto bytes = library_.read(worldKey);
        if (!bytes) throw Gear::LoadError("not in the archives");
        const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
        for (const LyN::Resource::Ref& ref : world.refs) {
            auto mdf = library_.read(ref.key);
            if (!mdf) continue;
            const LyN::Resource::Resource list(std::move(*mdf));
            if (list.tag() != "MDF_") continue;
            for (const LyN::Resource::Ref& m : list.refs()) {
                auto file = library_.read(m.key);
                if (!file) continue;
                const LyN::Resource::Resource r(std::move(*file));
                if (r.tag() == "RDP") {
                    // A render-parameter block (0x7ABCA0): every one, applied or waiting for a script
                    // (the header's flag 1, read by its constructor's 0x63EBC0)
                    if (renderParamsMade) continue;
                    try {
                        const LyN::World::RenderParams params = LyN::World::parseRenderParams(r);
                        auto rdp = std::make_unique<LyN::RenderParams::Modifier>(
                            m.key, worldKey, LyN::Objects::readModifierHeader(r).flags, params.settings, renderParams_);

                        rdp->setId(modifierId(library_, m.key));
                        modifierTrack(rdp.get());
                        worldModifiers_.push_back(std::move(rdp));
                    } catch (const std::exception& e) {
                        Gear::logCoded("WORld", Gear::Severity::Warning, 9004, "render parameters $k%08X (%s): %s",
                                       m.key, library_.nameOf(m.key).c_str(), e.what());
                    }

                    continue;
                }

                if (renderParamsOnly || (r.tag() != "AI" && r.tag() != "SCR")) continue;

                // [I] Applied at start: the header's flag 1 (the world applies the modifiers with its
                // run-time flag 2, 0x6A21D0)
                if (!(LyN::Objects::readModifierHeader(r).flags & 1)) continue;
                std::unique_ptr<LyN::Objects::Modifier> modifier;
                if (r.tag() == "AI") {
                    auto ai = LyN::AiNative::Modifier::load(library_, m.key, worldKey);
                    ai->instantiate(*this);
                    modifier = std::move(ai);
                } else {
                    modifier = std::make_unique<LyN::Script::Modifier>(library_, *this, m.key, worldKey);
                }

                modifier->setId(modifierId(library_, m.key));
                if (init)
                    modifier->init();
                else
                    worldModifiersPending_.push_back(modifier.get());
                modifierTrack(modifier.get());
                worldModifiers_.push_back(std::move(modifier));
                n++;
            }
        }
    } catch (const std::exception& e) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9003, "world $k%08X (%s): %s", worldKey,
                       library_.nameOf(worldKey).c_str(), e.what());
    }

    return n;
}

LyN::Objects::Modifier* Objects::worldModifierById(u32 type, i32 id) const {
    for (auto it = worldModifiers_.rbegin(); it != worldModifiers_.rend(); ++it)
        if ((*it)->type() == type && (*it)->id() == id) return it->get();
    return nullptr;
}

LyN::Objects::Modifier* Objects::worldModifierByIndex(u32 worldKey, u32 type, i32 index) const {
    // 0x755780 -> 0x6A2980: type's Nth modifier in the SCR modifier's own
    // world (+0x20), not a lookup across every loaded world.
    if (index < 0) return nullptr;
    for (const auto& modifier : worldModifiers_)
        if (modifier->objectKey() == worldKey && modifier->type() == type && index-- == 0) return modifier.get();

    return nullptr;
}

LyN::Objects::Modifier* Objects::worldModifierAt(size_t world, u32 type, i32 index) const {
    // WOR_MDFGetByIndex (0x755AB0 -> 0x6A2980): the world's (the table's +0x34 + world * 4) Nth of the type
    return world < worldOrder_.size() ? worldModifierByIndex(worldOrder_[world], type, index) : nullptr;
}

LyN::Objects::Modifier* Objects::worldModifierByGlobalIndex(u32 type, i32 index) const {
    if (index < 0) return nullptr;
    for (const auto& modifier : worldModifiers_)
        if (modifier->type() == type && index-- == 0) return modifier.get();
    return nullptr;
}

bool Objects::worldModifierAlive(const LyN::Objects::Modifier* modifier) const {
    return std::any_of(worldModifiers_.begin(), worldModifiers_.end(),
                       [modifier](const auto& loaded) { return loaded.get() == modifier; });
}

size_t Objects::worldsDrop(const std::unordered_set<u32>& worlds) {
    // 0x610FD0's part for the objects: the dropped worlds' objects destroyed (their gamecode instances'
    // destructors run at the flush, 0x632A60), their own modifiers destroyed now ([I] after the object
    // pass's universe apply, which commits: the pass applies the worlds' modifiers after it)
    size_t n = 0;
    std::unordered_set<u32> gone;
    for (LyN::Objects::GameObject* o : level_)
        if (!o->destroyed && worlds.count(o->worldKey)) {
            o->unloaded = true;
            destroy(*o);
            gone.insert(o->serial);
            n++;
        }

    // [I] The copies those objects made, and the copies those made (a spawner's zombie, its outfit, its
    // effects), destroyed with them: the exe deletes every copy at the loading's end (WOR_Reinit,
    // 0x601BC0) and makes the player again, which isn't mirrored (docs/deviations.md T80); the copies
    // the session made (the player's) stay. They go as OBJ_DestroyRequest destroys (control 0x1000000:
    // an entity's BeforeDestroy_CB, its teardown out of the managers' lists, runs), [I] for the
    // managers' reset at the loading's end
    for (const auto& o : objects_)
        if (o->duplicated && !o->destroyed && o->maker && gone.count(o->maker)) {
            o->control |= LyN::Objects::GameObject::kControlDestroyRequested;
            destroy(*o);
            gone.insert(o->serial);
            copiesDropped_++;
        }
    std::erase_if(worldModifiersPending_,
                  [&](const LyN::Objects::Modifier* m) { return worlds.count(m->objectKey()) != 0; });
    std::erase_if(worldOrder_, [&](u32 w) { return worlds.count(w) != 0; });
    std::erase_if(renderParamsWorlds_, [&](u32 w) { return worlds.count(w) != 0; });
    std::erase_if(worldModifiers_, [&](const std::unique_ptr<LyN::Objects::Modifier>& m) {
        if (!worlds.count(m->objectKey())) return false;
        modifierForget(m.get());
        return true;
    });

    return n;
}

void Objects::levelSet(LyN::CollisionObject::World* collision, const LyN::K3D::SectorSystem* sectors,
                       const std::vector<LyN::K3D::SceneAiObject>* placed) {
    // [I] The level's collision, sectors and placed objects built again for the worlds an area change
    // keeps and adds (docs/deviations.md T80): the kept level objects' COBs linked to the new
    // instances (by their object and .coi, as takeIn links them), every object placed again in the
    // new sectors, the placed objects' index rebuilt
    collision_ = collision;
    setSectors(sectors);
    setPlaced(placed);
    linkLevelHierarchy();
    for (LyN::Objects::GameObject* o : level_) {
        if (o->destroyed) continue;
        for (const auto& m : o->modifiers()) {
            auto* c = dynamic_cast<LyN::CollisionObject::Modifier*>(m.get());
            if (!c) continue;
            const bool on = c->applied();
            c->link(nullptr);
            if (!collision_) continue;
            for (LyN::CollisionObject::Instance& i : collision_->instances)
                if (i.objectKey == o->key() && i.coiKey == c->fileKey()) {
                    // (its apply flag and its matrix kept: the object's)
                    c->link(&i);
                    c->appliedSet(on);
                    c->stateChange(2);

                    break;
                }
        }
    }

    for (const auto& o : objects_)
        if (!o->destroyed && !(o->flags & LyN::Objects::GameObject::kFlagTableShape)) place(*o);
}

void Objects::worldModifiersInit() {
    const std::vector<LyN::Objects::Modifier*> pending = std::move(worldModifiersPending_);
    worldModifiersPending_.clear();
    for (LyN::Objects::Modifier* m : pending) m->initReset();
    for (LyN::Objects::Modifier* m : pending) m->initFinish();
    levelInitFinish();
}

void Objects::pauseApply(i32 level) {
    // 0x601720
    const u32 bit = level == 0 ? 0x1000u : 0x2000u;
    if (flags_ & bit) return;
    flags_ |= bit;
    for (const auto& o : objects_)
        if (!(o->control & (level == 0 ? 0x4000u : 0x8000u))) o->flags |= level == 0 ? 0x100000u : 0x200000u;
    for (const auto& [key, o] : models_)  // (the models are objects of the exe's world too)
        if (o && !(o->control & (level == 0 ? 0x4000u : 0x8000u))) o->flags |= level == 0 ? 0x100000u : 0x200000u;

    // the sound system's pause, DAT_00D9CCAC vt+0x2C(level ? 2 : 0, 0, 0); (the physics'
    // 0x647610(level ? 2 : 0) is physicsPaused())
    if (soundPause_) soundPause_(level == 0 ? 0u : 2u);
}

void Objects::unpauseApply(i32 level) {
    // 0x6021F0
    const u32 bit = level == 0 ? 0x1000u : 0x2000u;
    if (!(flags_ & bit)) return;
    flags_ &= ~bit;
    for (const auto& o : objects_) o->flags &= ~(level == 0 ? 0x100000u : 0x200000u);
    for (const auto& [key, o] : models_)
        if (o) o->flags &= ~(level == 0 ? 0x100000u : 0x200000u);
    if (soundPause_) soundPause_(level == 0 ? 1u : 3u);  // DAT_00D9CCAC vt+0x2C(level ? 3 : 1, 0, 0)
}

void Objects::worldFrameEnd() {
    // 0x603290's end
    if (pauseDeferred_) {
        pauseApply(pauseDeferred_ - 1);
        pauseDeferred_ = 0;
    }

    if (unpauseDeferred_) {
        unpauseApply(unpauseDeferred_ - 1);
        unpauseDeferred_ = 0;
    }

    if (reinit_) {
        // 0x601880(0): the pauses' flags cleared, then the objects re-initialised (0x601CF0(0)), the
        // deferred pauses dropped; every world's modifiers' vt+0x1C, then their vt+0xCC
        reinit_ = false;

        // 0x603290: the user manager's event 4 (0x463490) before 0x601880(0), event 8 (0x4639E0) after it:
        // the gamecode's paf listeners' list is emptied (0x10010BC0) and the instances' resets add theirs
        // back (docs/deviations.md T94)
        if (users_) users_->worldReinitBegin();
        LyN::Script::worldReinit();  // 0x618D10, with 0x601880's parameter 0, before 0x601CF0
        if (soundReinit_) soundReinit_();  // 0x5C0D60 (parameter 0): the sound system's pauses dropped
        flags_ &= ~0x3000u;

        // 0x601CF0(0): 0x601B00 queues every object but a table's shape object (+0x18 & 0x200; and
        // those with +0x18 & 4 or 0x80000000, or +0x60, which [I] none has here) for its re-init
        // (0x6306C0: +0x18 | 0x10), and each queued one is re-initialised (0x601E90 -> 0x632250): its
        // pause flags (+0x18 & 0x300000, and 0xC000) cleared and set again from the world's (unless its
        // +0x14 & 0x4000000, which only a copy's first init has), none since they were just cleared. [I] Of the
        // 0x601CF0 calls 0x601BC0 before reinitialising retained objects. The latter queues
        // every OBJ_Duplicate copy without an owner (+0x60) for removal; that includes the
        // previous life's player and every spawned zombie. Without the sweep, the spawners'
        // reinit made another set of zombies while the old MOTION bodies kept stepping.
        // 0x601BC0 queues each such copy (+0x60 zero, +0x18 & 0x10000000, not & 4) and deletes it by
        // 0x6311A0(copy, 0, 0) directly: not OBJ_DestroyRequest's path (0x6CDCF0), so the copy's apply
        // bit stays, its modifiers' callbacks of 0xCFFFF aren't run and the run-time control 0x1000000
        // isn't set, which the deletion tests for the callbacks of 0xEFFFF (an entity's
        // BeforeDestroy_CB teardown): only those of 0xDFFFF run, in the flush. The managers' lists
        // are reset by the reinit that follows. (A table-linked copy is first let go by 0x6A0910,
        // the flush's table teardown.)
        for (const auto& o : objects_)
            if (!o->destroyed && o->duplicated && !o->appliedByOwner) destroy(*o);
        flush();

        // 0x601CF0 -> 0x632250: every retained object's modifiers receive reinit (vt+0x1C),
        // then init (vt+0xCC). This rearms _kit_interne's PlayerZombieSpawner +0x120 for the
        // newly loaded map. The initial transform is given back (below); the sectors and the change
        // flags aren't mirrored.
        for (const auto& o : objects_) {
            if (o->destroyed || (o->flags & LyN::Objects::GameObject::kFlagTableShape) || o->appliedByOwner) continue;

            // 0x632250: the run-time control flags from the file's again, as at the load: apply (8)
            // from 4, render (0x20) from 0x10, 0x40000 from 0x20000, 0x1000 and 0x4000000 cleared;
            // then 0x632BA0 / 0x632D10 (the applied and rendered bits, their modifiers told).
            // Restore every retained object's file control, before Entity::init decides
            // whether to enqueue its new spawn. EntityManager's reset (0x102A7B30) discards
            // the old requests; preserving only those old requests left stale copy pointers.
            o->destroyRequestedOff = false;

            // 0x632250: the custom bits back at the file's (+0x20 = +0x1C), so what a script set on a
            // kept object (the cinematic survivor's bit 1, which a resume cinematic's start test reads)
            // is gone after a load
            o->customBits = o->customBitsInit;
            u32 c = o->control;
            c = (c & 0x20000u) ? (c | 0x40000u) : (c & ~0x40000u);
            o->control = c & ~(0x1000u | 0x4000000u);
            o->controlApplySet((c & 4u) != 0);
            o->controlRenderSet((c & LyN::Objects::kControlRenderInit) != 0);
            o->flags &= ~0x30C000u;

            // 0x632250 -> 0x62F470: every object back at its initial transform (zd_OBJ_GetInitTransform,
            // 0x633B70: the copy kept with control flag 0x80; without it the current matrix, nothing
            // changes), a top-level one's as its world matrix (0x62F880), before its modifiers' init
            // below. So a door's init reads its initial frame and turns it once: one its first init
            // had opened (open in the level, or by its saved state after a load) was opened a second
            // time from there, the leaf turned 180 degrees into the wall (gpe/doors.md 11.4). A
            // child's (0x62F540, as its local transform) isn't mirrored: its father's set places it
            if ((o->control & LyN::Objects::GameObject::kControlInitCopy) && !o->father)
                o->matrixSetM44(&o->initMatrix);
            if ((flags_ & 0x1000u) && !(o->control & 0x4000u)) o->flags |= 0x100000u;
            if ((flags_ & 0x2000u) && !(o->control & 0x8000u)) o->flags |= 0x200000u;
        }

        // The models are objects of the exe's world (Objects::model): 0x601B00 queues them too and
        // 0x632250 clears their pause flags the same, so a model paused by the death screen's pause
        // isn't a paused model for the next survivor's copy (GameObject::duplicate takes its bits)
        for (const auto& [key, o] : models_) {
            if (!o) continue;
            o->flags &= ~0x30C000u;
            if ((flags_ & 0x1000u) && !(o->control & 0x4000u)) o->flags |= 0x100000u;
            if ((flags_ & 0x2000u) && !(o->control & 0x8000u)) o->flags |= 0x200000u;
        }

        pauseDeferred_ = unpauseDeferred_ = 0;

        // 0x601B00 / 0x601E90: reinit walks the retained objects queued above. A reset
        // may OBJ_Duplicate (AI_MineTrap, 0x10167BF0), which appends to objects_. Keep
        // that walk stable; the new copies receive their own init when entering.
        std::vector<LyN::Objects::GameObject*> retained;
        for (const auto& o : objects_)
            if (!o->destroyed && !o->duplicated && !(o->flags & LyN::Objects::GameObject::kFlagTableShape) &&
                !o->appliedByOwner)
                retained.push_back(o.get());

        // Each modifier's init starts with its own (0x63EBC0), which frees the callbacks hooked on
        // it (0x63E8F0) before anything of this reinit hooks one: the instances' resets, inits and
        // starts hook theirs again, once.
        for (LyN::Objects::GameObject* o : retained)
            for (const auto& m : o->modifiers()) {
                m->callbacksClear();
                m->reinit();
            }

        // (the scene objects' sound kits and fields, the sound world's: 0x75F340, 0x738D50)
        if (soundObjectsReinit_) soundObjectsReinit_();
        for (const auto& m : worldModifiers_) {
            m->callbacksClear();
            m->reinit();
        }

        for (const auto& m : worldModifiers_) m->reinitInit();
        for (LyN::Objects::GameObject* o : retained)
            for (const auto& m : o->modifiers()) m->reinitInit();
        if (users_) users_->worldReinitEnd();  // 0x4639E0
    }
}

}  // namespace LyN::World
