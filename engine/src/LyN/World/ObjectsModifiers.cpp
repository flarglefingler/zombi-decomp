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
#include "World/ObjectsModifierId.h"

// ObjectsModifiers: the part of the world's object set that owns the worlds' own modifiers and the world's pauses. It
// holds the loading of a world's modifiers (loadWorldModifiers: the render-parameter blocks, the AI and script
// modifiers that apply at start), their lookups (worldModifierById, worldModifierByIndex, worldModifierAt,
// worldModifierByGlobalIndex, worldModifierAlive), their drop with an area change's worlds (worldsDrop), the level set
// after an area change (levelSet), the init of the loaded modifiers (worldModifiersInit), the pause levels
// (pauseApply, unpauseApply) and the end of the world's frame (worldFrameEnd: the deferred pauses and the reinit).
// Was: part 4 of 5 of the old Objects source (lyn/wor, lines 1075 to 1419), split in wave 5.6 with no function touched.
// The other parts: Objects (construction), ObjectsLevel (the level load), ObjectsRegistry (taking objects in) and
// ObjectsPass (the object pass, destroying, the flush, the render items).
// Docs: docs/deviations.md T80 (the area changes), T94 (the user manager's reinit events), docs/gpe/doors.md 11.4,
// docs/formats/sound.md (the world's pause).

namespace LyN::World {

namespace {

// The tags of the resources a world's modifier list names (an MDF_ list's members: the component files).
constexpr const char* kModifierListTag = "MDF_";   // a world's list of modifier files
constexpr const char* kRenderParamsResourceTag = "RDP";    // a render-parameter block (0x7ABCA0)
constexpr const char* kAiModifierTag = "AI";       // an AI modifier (the gamecode's instance)
constexpr const char* kScriptModifierTag = "SCR";  // a script modifier

// The component header's flag 1 (mu32_Flags, +0xC): the modifier is applied at start.
constexpr u32 kModifierFlagAppliedAtStart = 1;

// The sound system's pause codes (DAT_00D9CCAC vt+0x2C(code, 0, 0)): 0 / 2 pause its level 0 / 1, 1 / 3 resume them.
constexpr u32 kSoundPauseLevel0 = 0u;
constexpr u32 kSoundPauseLevel1 = 2u;
constexpr u32 kSoundResumeLevel0 = 1u;
constexpr u32 kSoundResumeLevel1 = 3u;

// An object's run-time flags (+0x18) that 0x632250's init clears: both pause flags (0x300000) and 0xC000.
constexpr u32 kFlagsPauseClearOnReinit = 0x30C000u;

// An object's control bits (+0x14) that 0x632250 clears again at each init: 0x1000 and 0x4000000.
constexpr u32 kControlClearedAtInit = 0x1000u | 0x4000000u;

// The pause flags an object takes from the world's, for each pause level the world is in and the object isn't
// exempt from (0x632250, as Objects::add does it): the run-time flag of that level.
void pauseFlagsFromWorld(const std::unique_ptr<LyN::Objects::GameObject>& object, u32 worldFlags) {
    if ((worldFlags & Objects::kWorldPausedLevel0) && !(object->control & Objects::kControlNotPausableLevel0))
        object->flags |= Objects::kFlagPausedLevel0;
    if ((worldFlags & Objects::kWorldPausedLevel1) && !(object->control & Objects::kControlNotPausableLevel1))
        object->flags |= Objects::kFlagPausedLevel1;
}

// A step of worldFrameEnd's reinit: one retained object re-initialised (0x601CF0 -> 0x632250), its control flags and
// custom bits from the file's again, its pause flags cleared and its initial transform given back (the caller then sets
// the pause flags again from the world's, which it reads after this step: a call that may change them).
void reinitRetainedObject(const std::unique_ptr<LyN::Objects::GameObject>& object) {
    // 0x632250: the run-time control flags from the file's again, as at the load: apply (8)
    // from 4, render (0x20) from 0x10, 0x40000 from 0x20000, 0x1000 and 0x4000000 cleared;
    // then 0x632BA0 / 0x632D10 (the applied and rendered bits, their modifiers told).
    // Restore every retained object's file control, before Entity::init decides
    // whether to enqueue its new spawn. EntityManager's reset (0x102A7B30) discards
    // the old requests; preserving only those old requests left stale copy pointers.
    object->destroyRequestedOff = false;

    // 0x632250: the custom bits back at the file's (+0x20 = +0x1C), so what a script set on a
    // kept object (the cinematic survivor's bit 1, which a resume cinematic's start test reads)
    // is gone after a load
    object->customBits = object->customBitsInit;

    u32 control = object->control;
    control = (control & LyN::Objects::kControlActiveInit) ? (control | Objects::kControlActiveAnySector)
                                                           : (control & ~Objects::kControlActiveAnySector);
    object->control = control & ~kControlClearedAtInit;
    object->controlApplySet((control & LyN::Objects::kControlApplyInit) != 0);
    object->controlRenderSet((control & LyN::Objects::kControlRenderInit) != 0);
    object->flags &= ~kFlagsPauseClearOnReinit;

    // 0x632250 -> 0x62F470: every object back at its initial transform (zd_OBJ_GetInitTransform,
    // 0x633B70: the copy kept with control flag 0x80; without it the current matrix, nothing
    // changes), a top-level one's as its world matrix (0x62F880), before its modifiers' init
    // below. So a door's init reads its initial frame and turns it once: one its first init
    // had opened (open in the level, or by its saved state after a load) was opened a second
    // time from there, the leaf turned 180 degrees into the wall (gpe/doors.md 11.4). A
    // child's (0x62F540, as its local transform) isn't mirrored: its father's set places it
    if ((object->control & LyN::Objects::GameObject::kControlInitCopy) && !object->father)
        object->matrixSetM44(&object->initMatrix);
}

}  // namespace

size_t Objects::loadWorldModifiers(u32 worldKey, bool init, bool renderParamsOnly) {
    size_t loadedCount = 0;
    if (std::find(worldOrder_.begin(), worldOrder_.end(), worldKey) == worldOrder_.end())
        worldOrder_.push_back(worldKey);

    // (a world's blocks made once, when a kit world is also one of a state's)
    const bool renderParamsMade = !renderParamsWorlds_.insert(worldKey).second;
    try {
        auto worldBytes = library_.read(worldKey);
        if (!worldBytes) throw Gear::LoadError("not in the archives");

        const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*worldBytes)));
        for (const LyN::Resource::Ref& worldRef : world.refs) {
            auto listBytes = library_.read(worldRef.key);
            if (!listBytes) continue;

            const LyN::Resource::Resource modifierList(std::move(*listBytes));
            if (modifierList.tag() != kModifierListTag) continue;

            for (const LyN::Resource::Ref& modifierRef : modifierList.refs()) {
                auto fileBytes = library_.read(modifierRef.key);
                if (!fileBytes) continue;

                const LyN::Resource::Resource modifierFile(std::move(*fileBytes));
                if (modifierFile.tag() == kRenderParamsResourceTag) {
                    // A render-parameter block (0x7ABCA0): every one, applied or waiting for a script
                    // (the header's flag 1, read by its constructor's 0x63EBC0)
                    if (renderParamsMade) continue;

                    try {
                        const LyN::World::RenderParams params = LyN::World::parseRenderParams(modifierFile);
                        auto renderParamsModifier = std::make_unique<LyN::RenderParams::Modifier>(
                            modifierRef.key, worldKey, LyN::Objects::readModifierHeader(modifierFile).flags,
                            params.settings, renderParams_);

                        renderParamsModifier->setId(modifierId(library_, modifierRef.key));
                        modifierTrack(renderParamsModifier.get());
                        worldModifiers_.push_back(std::move(renderParamsModifier));
                    } catch (const std::exception& error) {
                        Gear::logCoded("WORld", Gear::Severity::Warning, 9004, "render parameters $k%08X (%s): %s",
                                       modifierRef.key, library_.nameOf(modifierRef.key).c_str(), error.what());
                    }

                    continue;
                }

                if (renderParamsOnly ||
                    (modifierFile.tag() != kAiModifierTag && modifierFile.tag() != kScriptModifierTag))
                    continue;

                // [I] Applied at start: the header's flag 1 (the world applies the modifiers with its
                // run-time flag 2, 0x6A21D0)
                if (!(LyN::Objects::readModifierHeader(modifierFile).flags & kModifierFlagAppliedAtStart)) continue;

                std::unique_ptr<LyN::Objects::Modifier> modifier;
                if (modifierFile.tag() == kAiModifierTag) {
                    auto aiModifier = LyN::AiNative::Modifier::load(library_, modifierRef.key, worldKey);
                    aiModifier->instantiate(*this);
                    modifier = std::move(aiModifier);
                } else {
                    modifier = std::make_unique<LyN::Script::Modifier>(library_, *this, modifierRef.key, worldKey);
                }

                modifier->setId(modifierId(library_, modifierRef.key));
                if (init)
                    modifier->init();
                else
                    worldModifiersPending_.push_back(modifier.get());

                modifierTrack(modifier.get());
                worldModifiers_.push_back(std::move(modifier));
                loadedCount++;
            }
        }
    } catch (const std::exception& error) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9003, "world $k%08X (%s): %s", worldKey,
                       library_.nameOf(worldKey).c_str(), error.what());
    }

    return loadedCount;
}

LyN::Objects::Modifier* Objects::worldModifierById(u32 type, i32 id) const {
    for (auto modifier = worldModifiers_.rbegin(); modifier != worldModifiers_.rend(); ++modifier)
        if ((*modifier)->type() == type && (*modifier)->id() == id) return modifier->get();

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
    size_t droppedCount = 0;
    std::unordered_set<u32> goneSerials;
    for (LyN::Objects::GameObject* object : level_)
        if (!object->destroyed && worlds.count(object->worldKey)) {
            object->unloaded = true;
            unload(*object);
            goneSerials.insert(object->serial);
            droppedCount++;
        }

    // [I] The copies those objects made, and the copies those made (a spawner's zombie, its outfit, its
    // effects), destroyed with them: the exe deletes every copy at the loading's end (WOR_Reinit,
    // 0x601BC0) and makes the player again, which isn't mirrored (docs/deviations.md T80); the copies
    // the session made (the player's) stay. They go as OBJ_DestroyRequest destroys (control 0x1000000:
    // an entity's BeforeDestroy_CB, its teardown out of the managers' lists, runs), [I] for the
    // managers' reset at the loading's end
    for (const auto& object : objects_)
        if (object->duplicated && !object->destroyed && object->maker && goneSerials.count(object->maker)) {
            object->control |= LyN::Objects::GameObject::kControlDestroyRequested;
            unload(*object);
            goneSerials.insert(object->serial);
            copiesDropped_++;
        }

    std::erase_if(worldModifiersPending_,
                  [&](const LyN::Objects::Modifier* modifier) { return worlds.count(modifier->objectKey()) != 0; });
    std::erase_if(worldOrder_, [&](u32 worldKey) { return worlds.count(worldKey) != 0; });
    std::erase_if(renderParamsWorlds_, [&](u32 worldKey) { return worlds.count(worldKey) != 0; });
    std::erase_if(worldModifiers_, [&](const std::unique_ptr<LyN::Objects::Modifier>& modifier) {
        if (!worlds.count(modifier->objectKey())) return false;

        modifierForget(modifier.get());
        return true;
    });

    return droppedCount;
}

void Objects::levelSet(LyN::CollisionObject::World* collision, const LyN::K3D::SectorSystem* sectors,
                       const std::vector<LyN::K3D::SceneAiObject>* placed) {
    // [I] The level's collision, sectors and placed objects built again for the worlds an area change
    // keeps and adds (docs/deviations.md T80): the kept level objects' COBs linked to the new
    // instances (by their object and .coi, as takeIn links them), every object placed again in the
    // new sectors, the placed objects' index rebuilt
    // Kept actors can read last frame's wall contact before their next physics pass.
    // Drop those references before PlayerSession frees the previous collision world.
    if (collision_ && collision_ != collision) {
        for (const auto& object : objects_)
            for (const auto& modifier : object->modifiers())
                if (auto* dyn = dynamic_cast<LyN::Dynamics::Modifier*>(modifier.get())) dyn->dyn.initReportList();
    }
    collision_ = collision;
    setSectors(sectors);
    setPlaced(placed);
    linkLevelHierarchy();

    for (LyN::Objects::GameObject* object : level_) {
        if (object->destroyed) continue;

        for (const auto& modifier : object->modifiers()) {
            auto* collisionModifier = dynamic_cast<LyN::CollisionObject::Modifier*>(modifier.get());
            if (!collisionModifier) continue;

            const bool wasApplied = collisionModifier->applied();
            collisionModifier->link(nullptr);
            if (!collision_) continue;

            for (LyN::CollisionObject::Instance& instance : collision_->instances)
                if (instance.objectKey == object->key() && instance.coiKey == collisionModifier->fileKey()) {
                    // (its apply flag and its matrix kept: the object's)
                    collisionModifier->link(&instance);
                    collisionModifier->appliedSet(wasApplied);
                    collisionModifier->stateChange(2);

                    break;
                }
        }
    }

    for (const auto& object : objects_)
        if (!object->destroyed && !(object->flags & LyN::Objects::GameObject::kFlagTableShape)) place(*object);

    // 0x60E420 (the add job, after the new worlds' sectors are registered: 0x6028F0, and 0x63C700 placed every object
    // above): every object is handed the change 0x101 at once (0x63C690), not queued for the flush
    changeHandToAll(kChangeSectorsMoved);
}

void Objects::changeHandToAll(u32 changes) {
    // 0x63C690: each object of the world's list that is not inside a group (+0x60) and is not a table's shape object
    // (+0x18 & 0x200) takes the change (0x63DB30) now; the objects the commit adds after it are not in the list yet
    for (size_t i = 0; i < objects_.size(); ++i) {
        LyN::Objects::GameObject& object = *objects_[i];
        if (object.group || (object.flags & LyN::Objects::GameObject::kFlagTableShape)) continue;

        object.stateChange(changes);
    }
}

void Objects::worldModifiersInit() {
    const std::vector<LyN::Objects::Modifier*> pending = std::move(worldModifiersPending_);
    worldModifiersPending_.clear();
    for (LyN::Objects::Modifier* modifier : pending) modifier->initReset();
    for (LyN::Objects::Modifier* modifier : pending) modifier->initFinish();

    levelInitFinish();
}

void Objects::pauseApply(i32 level) {
    // 0x601720
    const u32 pauseBit = level == 0 ? kWorldPausedLevel0 : kWorldPausedLevel1;
    if (flags_ & pauseBit) return;

    flags_ |= pauseBit;
    for (const auto& object : objects_)
        if (!(object->control & (level == 0 ? kControlNotPausableLevel0 : kControlNotPausableLevel1)))
            object->flags |= level == 0 ? kFlagPausedLevel0 : kFlagPausedLevel1;

    for (const auto& [key, model] : models_)  // (the models are objects of the exe's world too)
        if (model && !(model->control & (level == 0 ? kControlNotPausableLevel0 : kControlNotPausableLevel1)))
            model->flags |= level == 0 ? kFlagPausedLevel0 : kFlagPausedLevel1;

    // the sound system's pause, DAT_00D9CCAC vt+0x2C(level ? 2 : 0, 0, 0); (the physics'
    // 0x647610(level ? 2 : 0) is physicsPaused())
    if (soundPause_) soundPause_(level == 0 ? kSoundPauseLevel0 : kSoundPauseLevel1);
}

void Objects::unpauseApply(i32 level) {
    // 0x6021F0
    const u32 pauseBit = level == 0 ? kWorldPausedLevel0 : kWorldPausedLevel1;
    if (!(flags_ & pauseBit)) return;

    flags_ &= ~pauseBit;
    for (const auto& object : objects_) object->flags &= ~(level == 0 ? kFlagPausedLevel0 : kFlagPausedLevel1);

    for (const auto& [key, model] : models_)
        if (model) model->flags &= ~(level == 0 ? kFlagPausedLevel0 : kFlagPausedLevel1);

    // DAT_00D9CCAC vt+0x2C(level ? 3 : 1, 0, 0)
    if (soundPause_) soundPause_(level == 0 ? kSoundResumeLevel0 : kSoundResumeLevel1);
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
        flags_ &= ~kWorldPausedAny;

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
        for (const auto& object : objects_)
            if (!object->destroyed && object->duplicated && !object->appliedByOwner) destroy(*object);
        deleteDestroyed();

        // 0x601CF0 -> 0x632250: every retained object's modifiers receive reinit (vt+0x1C),
        // then init (vt+0xCC). This rearms _kit_interne's PlayerZombieSpawner +0x120 for the
        // newly loaded map. The initial transform is given back (below); the sectors and the change
        // flags aren't mirrored.
        for (const auto& object : objects_) {
            if (object->destroyed || (object->flags & LyN::Objects::GameObject::kFlagTableShape) ||
                object->appliedByOwner)
                continue;

            reinitRetainedObject(object);
            pauseFlagsFromWorld(object, flags_);
        }

        // The models are objects of the exe's world (Objects::model): 0x601B00 queues them too and
        // 0x632250 clears their pause flags the same, so a model paused by the death screen's pause
        // isn't a paused model for the next survivor's copy (GameObject::duplicate takes its bits)
        for (const auto& [key, model] : models_) {
            if (!model) continue;

            model->flags &= ~kFlagsPauseClearOnReinit;
            pauseFlagsFromWorld(model, flags_);
        }

        pauseDeferred_ = unpauseDeferred_ = 0;

        // 0x601B00 / 0x601E90: reinit walks the retained objects queued above. A reset
        // may OBJ_Duplicate (AI_MineTrap, 0x10167BF0), which appends to objects_. Keep
        // that walk stable; the new copies receive their own init when entering.
        std::vector<LyN::Objects::GameObject*> retained;
        for (const auto& object : objects_)
            if (!object->destroyed && !object->duplicated &&
                !(object->flags & LyN::Objects::GameObject::kFlagTableShape) && !object->appliedByOwner)
                retained.push_back(object.get());

        // Each modifier's init starts with its own (0x63EBC0), which frees the callbacks hooked on
        // it (0x63E8F0) before anything of this reinit hooks one: the instances' resets, inits and
        // starts hook theirs again, once.
        for (LyN::Objects::GameObject* object : retained)
            for (const auto& modifier : object->modifiers()) {
                modifier->callbacksClear();
                modifier->reinit();
            }

        // (the scene objects' sound kits and fields, the sound world's: 0x75F340, 0x738D50)
        if (soundObjectsReinit_) soundObjectsReinit_();

        for (const auto& worldModifier : worldModifiers_) {
            worldModifier->callbacksClear();
            worldModifier->reinit();
        }

        for (const auto& worldModifier : worldModifiers_) worldModifier->reinitInit();
        for (LyN::Objects::GameObject* object : retained)
            for (const auto& modifier : object->modifiers()) modifier->reinitInit();

        if (users_) users_->worldReinitEnd();  // 0x4639E0
    }
}

}  // namespace LyN::World
