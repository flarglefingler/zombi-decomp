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

// The world's object store, first part: how an object is made and brought into the world, and the sector
// activation counts it keeps. In order: the constructor and teardown, the sector counts (sectorUpdateApply), the
// world's reset (clear) and the handle index, the object reader (read, which mirrors the exe's object loader
// 0x6E9850: the header, the run-time control flags 0x632250, then each component with its class's loader), the
// models and template worlds, the run-time assets, and the entry of an object into the world (load, enter,
// initialise: 0x632250). The other parts of the class are in ObjectsLevel.cpp, ObjectsRegistry.cpp,
// ObjectsModifiers.cpp and ObjectsPass.cpp.
// Was: the first part of the old Objects source, split in wave 5.6 (no function touched).
// Docs: docs/formats/world.md (the world and its objects); docs/deviations.md T22, T42 (the level's and the kits'
// objects); docs/after-finishing/lyn-log-codes.md (the coded log lines).

namespace LyN::World {

namespace {

// The coded log lines of this file (Gear::logCoded, tag "WORld"; docs/after-finishing/lyn-log-codes.md)
constexpr int kLogComponentUnreadable = 9001;  // Warning: an object's component failed to load (once per file)
constexpr int kLogObjectUnreadable = 9002;     // Warning: an object failed to load
constexpr int kLogWorldUnreadable = 9003;      // Warning: a template world failed to load

// The most sectors one spatial query of sectorUpdateApply returns, whatever the caller's `max`. [I] Untraced: the
// host's cap; the exe's list of an actor's sectors is the caller's (0x602340)
constexpr u32 kSectorQueryLimit = 10u;

// The file's transform flags (+0x8C): the matrix is scaled
constexpr u32 kTransformScaled = 1;

// The file's control flags (mu32_ControlFlags) that 0x632250 turns into run-time control bits. The bits it sets are
// GameObject::kControlApply (0x8), kControlRender (0x20) and Objects::kControlActiveAnySector (0x40000);
// kControlRenderInit (0x10) is Objects/Object.h's.
constexpr u32 kFileControlApply = 0x4;                // asks to apply: the run-time bit 0x8
constexpr u32 kFileControlActiveAnySector = 0x20000;  // active whatever the sectors: the run-time bit 0x40000

// [I] The run-time control bit 0x1000 is cleared at load (0x632250); its meaning is untraced
constexpr u32 kControlClearedAtLoad = 0x1000;

}  // namespace

Objects::Objects(const LyN::BigFile::Library& library, const LyN::AiNative::ClassRegistrator& classes)
    : library_(library), classes_(classes), curves_(library) {}

Objects::~Objects() {
    // The host sound system can die before this world. Destructing its event
    // modifiers must not attempt to stop instances through that old pointer.
    eventSound_ = nullptr;

    // Models own modifiers whose destructors unregister from modifierHandles_.
    // Explicitly release them while that index is still alive: declaration-order
    // destruction would otherwise destroy the index before models_.
    clear();
}

u32 Objects::sectorUpdateApply(Gear::Vec3 point, u32 max, u32* previous, u32 previousCount) {
    if (!sectors_ || !previous) return previousCount;

    const LyN::K3D::SectorSystem::Found found = sectors_->applyQuery(point, std::min(max, u32(kSectorQueryLimit)));
    if (!sectorRefresh_ && found.size() == previousCount && std::equal(found.begin(), found.end(), previous))
        return previousCount;

    // One sector's count raised (step 1) or lowered (step -1), and those of the sectors its active links name
    auto adjust = [this](u32 sector, i32 step) {
        if (sector >= activeSectors_.size() || !sectors_->registered(u16(sector))) return;

        auto apply = [this, step](u16 index) {
            if (index >= activeSectors_.size()) return;
            if (step < 0 && activeSectors_[index] == 0) return;

            activeSectors_[index] += step;
        };

        apply(u16(sector));
        for (u16 linked : sectors_->activeLinks(u16(sector))) apply(linked);
    };

    // The host reconstructs its sector table for a streamed state; the retail loader retains
    // the world and adjusts sectors in place. Counters were reset at setSectors, so the
    // actor's stale previous list must not be lowered against the new table.
    if (!sectorRefresh_)
        for (u32 i = 0; i < std::min(previousCount, max); ++i) adjust(previous[i], -1);

    for (u32 i = 0; i < found.size(); ++i) {
        previous[i] = found[i];
        adjust(found[i], 1);
    }

    sectorRefresh_ = false;
    return u32(found.size());
}

void Objects::clear() {
    activeSectors_.fill(0);
    sectorRefresh_ = false;
    changed_.clear();
    destroyQueue_.clear();
    level_.clear();
    gone_.clear();
    levelLoad_ = LevelLoad::None;
    levelAhead_.clear();
    levelInits_.clear();
    levelInitAt_ = 0;
    objects_.clear();
    lists_.invalidate();
    childPlacements_.clear();
    serialObjects_.clear();
    worldModifiersPending_.clear();
    for (const auto& modifier : worldModifiers_) modifierForget(modifier.get());
    worldModifiers_.clear();
    models_.clear();
}

void Objects::modifierTrack(const LyN::Objects::Modifier* modifier) { modifierHandles_.insert(modifier); }

void Objects::modifierForget(const LyN::Objects::Modifier* modifier) { modifierHandles_.erase(modifier); }

bool Objects::modifierHandleLive(const MDF* handle) const {
    return handle && modifierHandles_.contains(LyN::Objects::Modifier::from(const_cast<MDF*>(handle)));
}

void Objects::setUniverse(LyN::Objects::Modifier* universe) {
    if (universe_) modifierForget(universe_);
    universe_ = universe;
    if (universe_) modifierTrack(universe_);
}

// Mirrors the exe's object loader (zd_OBJ_Load 0x6E9850): the file's header and transform, the run-time control
// flags (0x632250), then one component after another (the switch below, one case per component class). Kept
// whole on purpose: cutting the control flags or the component switch out into a function (tried) changes what the
// compiler inlines into model() and load(), so the three steps stay one function, as the exe's loader is.
std::unique_ptr<LyN::Objects::GameObject> Objects::read(u32 key, bool inWorld) {
    auto bytes = library_.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));

    const LyN::Objects::Object file = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
    auto object = std::make_unique<LyN::Objects::GameObject>(*this, key, inWorld);

    // (a child's transform is relative to its father's; the objects loaded here have none [I])
    object->matrix = file.transform.matrix();

    // 0x51A400 retains the drawn matrix, unscaled rotation and scaled flag.
    // 0x4B5C50 extracts the full scale matrix, preserving reflected axes too.
    object->scaled = (file.transform.flags & kTransformScaled) != 0;
    if (object->scaled) {
        Gear::Mat4 drawn = object->matrix;
        drawn.m[12] = drawn.m[13] = drawn.m[14] = 0;  // (the translation row)
        const auto rotation = Gear::Mat4::fromRowAxes(file.transform.rotation, {0, 0, 0});
        object->scale = LyN::Math::mulRigidInverse(drawn, rotation);
    }

    object->initMatrix = object->matrix;  // the block's initial copy (+0x90), kept with control flag 0x80
    object->applyRank = file.applyPrio;
    object->renderRank = file.applyAlwaysPrio;
    object->customBitsInit = file.customBitsInit;  // +0x1C
    object->customBits = file.customBitsInit;      // +0x20 from mu32_CustomBitsInit (+0x1C), 0x632250
    object->listFlagInit = file.listFlagInit;
    object->hierarchyFlags = file.hierarchyFlags;
    object->dynamicState = file.dynamicState;
    object->sectoMask = file.sectoMask;
    object->sectoExceptions = file.sectoExceptions;

    // The run-time control flags (0x632250): the file's, with bit 8 (apply) from 4, bit 0x20
    // (render) from 0x10 (rendered from load, 0x6322AC), bit 0x40000 (active whatever the sectors)
    // from 0x20000, and 0x1000 cleared; then the applied bit 0x400 from 8 (0x632BA0: the fathers'
    // too, which these objects don't have), whatever the file's 0x400 says. The rendered bit 0x40 is the
    // init's (initialise: 0x632D10, GameObject::renderedUpdate), as a copy's is (GameObject::duplicate)
    u32 control = file.controlFlags;
    control = (control & kFileControlApply) ? (control | LyN::Objects::GameObject::kControlApply)
                                            : (control & ~LyN::Objects::GameObject::kControlApply);
    control = (control & LyN::Objects::kControlRenderInit) ? (control | LyN::Objects::GameObject::kControlRender)
                                                           : (control & ~LyN::Objects::GameObject::kControlRender);
    control = (control & kFileControlActiveAnySector) ? (control | kControlActiveAnySector)
                                                      : (control & ~kControlActiveAnySector);
    control &= ~kControlClearedAtLoad;
    control = (control & LyN::Objects::GameObject::kControlApply)
                  ? (control | LyN::Objects::GameObject::kControlApplied)
                  : (control & ~LyN::Objects::GameObject::kControlApplied);
    object->control = control;

    // Its components, in the file's order (zd_OBJ_Load 0x6E9850 loads each with its class's
    // loader), but the references the file marks unresolved (flag 0x10000000, which 0x6E9850
    // skips: a prefab's editor leftovers, e.g. the commodes' first sound kit). A component that
    // can't be read is logged and kept empty, so the list stays whole.
    for (const LyN::Resource::Ref& ref : file.refs) {
        if (!ref.resolvedByLoader()) continue;

        // (once per component file: the level's objects share theirs)
        auto logFailure = [&](const std::exception& failure) {
            if (failedComponents_.insert(ref.key).second)
                Gear::logCoded("WORld", Gear::Severity::Warning, kLogComponentUnreadable,
                               "object %s: component $k%08X (%s): %s", library_.nameOf(key).c_str(), ref.key,
                               library_.nameOf(ref.key).c_str(), failure.what());
        };

        // One case per component class, each with the same try/catch shape, as the original's switch has one arm
        // per class: a shared helper is a template instantiated per class and compiles to other code, and cutting
        // the switch out of this function changes what the compiler inlines into model() and load().
        switch (ref.role) {
            case LyN::Objects::kComponentGroup:
                try {
                    auto bytes = library_.read(ref.key);
                    if (!bytes) throw Gear::LoadError("group not in the archives");
                    object->modifierAdd(std::make_unique<LyN::Objects::GroupModifier>(
                        ref.key, key, LyN::Objects::parseGroup(LyN::Resource::Resource(std::move(*bytes)))));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Camera::Modifier::kType:  // CAM: ZOMBI.exe 0x6C9C50 / 0x767AA0
                try {
                    object->modifierAdd(LyN::Camera::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Skeleton::kComponent:
                try {
                    object->modifierAdd(LyN::Skeleton::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(
                        std::make_unique<LyN::Skeleton::Modifier>(ref.key, key, 0, LyN::Skeleton::Skeleton{}));
                }

                break;
            case LyN::Dynamics::kComponent:
                try {
                    object->modifierAdd(LyN::Dynamics::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Dynamics::Modifier>(LyN::Dynamics::Dyn{}, ref.key, key));
                }

                break;
            case LyN::NodeNetwork::kComponent:
                try {
                    object->modifierAdd(LyN::NodeNetwork::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::AiNative::kComponent:
                try {
                    object->modifierAdd(LyN::AiNative::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(
                        std::make_unique<LyN::AiNative::Modifier>(LyN::AiNative::Component{}, ref.key, key));
                }

                break;
            case LyN::NavigationModifier::kNmobClass:
                try {
                    object->modifierAdd(LyN::NavigationModifier::NmobModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::CollisionObject::kComponent:
                object->modifierAdd(std::make_unique<LyN::CollisionObject::Modifier>(ref.key, key));
                break;
            case LyN::K3D::kComponentLight:
                try {
                    object->modifierAdd(LyN::K3D::LightModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::kComponentLensFlare:  // LNS (0x8342A0 -> 0x76D5F0)
                try {
                    object->modifierAdd(LyN::K3D::LensFlareModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::kComponentEffect:
                try {
                    object->modifierAdd(LyN::K3D::EffectModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Objects::kComponentEvents:
                try {
                    object->modifierAdd(LyN::Events::EventModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Objects::kComponentTrail:  // K3D_Trail, TRG (0x818F60)
                try {
                    object->modifierAdd(LyN::K3D::TrailModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::kComponentVisual:
                try {
                    object->modifierAdd(LyN::K3D::VisualModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Tables::kComponent:
                try {
                    object->modifierAdd(LyN::Tables::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    // TBL calls cast by component number. Keep an empty table with the correct concrete type.
                    object->modifierAdd(std::make_unique<LyN::Tables::Modifier>(ref.key, key, nullptr, nullptr, 0, 0));
                }

                break;
            case LyN::Sound::kComponentSoundKit:
                try {
                    object->modifierAdd(LyN::Sound::KitModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Sound::kComponentMusic:  // SNL (0x819450): Mng_Music.snl
                try {
                    object->modifierAdd(LyN::Sound::SnlModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Texts::kComponent:
                try {
                    object->modifierAdd(LyN::Texts::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Zones::kComponent:
                try {
                    object->modifierAdd(LyN::Zones::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Actions::kComponent:
                try {
                    object->modifierAdd(LyN::Actions::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Actions::Modifier>(ref.key, key, nullptr, 0));
                }

                break;
            case LyN::Animation::kComponent:
                try {
                    object->modifierAdd(LyN::Animation::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Motion::kComponent:
                try {
                    object->modifierAdd(LyN::Motion::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Particles::kComponent:
                try {
                    object->modifierAdd(LyN::Particles::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::ShapeSpriteGenModifier::kComponent:  // ViD_ENGTYPE_ShapeSpriteGen, .ssg (0x76FD80)
                try {
                    object->modifierAdd(LyN::K3D::ShapeSpriteGenModifier::load(library_, ref.key, key));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::RenderParams::Modifier::kType:
                // A render-parameter volume (0x7ABCA0): its block, which events set parameters of
                // (0x83C3F0); not one of the frame's global sources but the volumes' list's (0x747380), which the
                // manager keeps from the scene's: its object's apply switches it (0x747420)
                try {
                    auto bytes = library_.read(ref.key);
                    if (!bytes) throw Gear::LoadError("not in the archives");
                    const LyN::Resource::Resource resource(std::move(*bytes));
                    object->modifierAdd(std::make_unique<LyN::RenderParams::Modifier>(
                        ref.key, key, LyN::Objects::readModifierHeader(resource).flags,
                        LyN::World::parseRenderParams(resource).settings, renderParams_, true));
                } catch (const std::exception& failure) {
                    logFailure(failure);
                    object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            default:
                object->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                break;
        }

        object->modifiers().back()->setId(modifierId(library_, ref.key));
    }

    place(*object);
    return object;
}

LyN::Objects::GameObject* Objects::model(u32 key) {
    if (auto found = models_.find(key); found != models_.end()) return found->second.get();

    std::unique_ptr<LyN::Objects::GameObject> object;
    try {
        object = read(key, false);
    } catch (const std::exception& failure) {
        Gear::logCoded("WORld", Gear::Severity::Warning, kLogObjectUnreadable, "object $k%08X (%s): %s", key,
                       library_.nameOf(key).c_str(), failure.what());
    }

    // A model is an object of the exe's world: made while a pause is on, it is paused (0x632250, as add()
    // does), and the pauses reach it (pauseApply), so the copies that take its bits (GameObject::
    // duplicate: 0x633320) are paused exactly when the world is
    if (object) {
        if ((flags_ & kWorldPausedLevel0) && !(object->control & kControlNotPausableLevel0))
            object->flags |= kFlagPausedLevel0;
        if ((flags_ & kWorldPausedLevel1) && !(object->control & kControlNotPausableLevel1))
            object->flags |= kFlagPausedLevel1;
    }

    return models_.emplace(key, std::move(object)).first->second.get();
}

size_t Objects::loadTemplateWorld(u32 worldKey) {
    size_t count = 0;
    try {
        auto bytes = library_.read(worldKey);
        if (!bytes) throw Gear::LoadError("not in the archives");

        const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
        for (u32 objectKey : world.objectKeys)
            if (model(objectKey)) count++;
    } catch (const std::exception& failure) {
        Gear::logCoded("WORld", Gear::Severity::Warning, kLogWorldUnreadable, "world $k%08X (%s): %s", worldKey,
                       library_.nameOf(worldKey).c_str(), failure.what());
    }

    return count;
}

LyN::K3D::Assets& Objects::assets() {
    if (!assets_) assets_ = std::make_unique<LyN::K3D::Assets>(library_);
    return *assets_;
}

LyN::Particles::EmitterDefs& Objects::emitterDefs() {
    if (!emitterDefs_) emitterDefs_ = std::make_unique<LyN::Particles::EmitterDefs>();
    return *emitterDefs_;
}

LyN::Objects::GameObject* Objects::load(u32 key, const Gear::Mat4* world) {
    std::unique_ptr<LyN::Objects::GameObject> object;
    try {
        object = this->read(key, true);
    } catch (const std::exception& failure) {
        Gear::logCoded("WORld", Gear::Severity::Warning, kLogObjectUnreadable, "object $k%08X (%s): %s", key,
                       library_.nameOf(key).c_str(), failure.what());
        return nullptr;
    }

    return enter(std::move(object), world);
}

LyN::Objects::GameObject* Objects::enter(std::unique_ptr<LyN::Objects::GameObject> object, const Gear::Mat4* world,
                                         const std::function<void(LyN::Objects::GameObject&)>& prepare,
                                         bool deferInit) {
    if (world) {
        object->matrix = *world;
        object->initMatrix = *world;
    }

    if (prepare) prepare(*object);
    if (world) place(*object);

    LyN::Objects::GameObject* entered = add(std::move(object));
    for (const auto& modifier : entered->modifiers()) modifier->enterWorld();

    if (deferInit) {
        entered->initPending = true;
        levelInits_.push_back(entered->serial);
        return entered;
    }

    initialise(*entered);
    return entered;
}

void Objects::initialise(LyN::Objects::GameObject& object, bool deferInit) {
    object.appliedUpdate();
    object.renderedUpdate();
    object.stateChange(1);

    // 0x632250 queues all initial changes before the modifiers' init callbacks.
    // The later 0x610AE0 flush reaches SKL's 0x6382C0 with flag 2, placing its
    // bound skins through TBL (0x69EBC0), including objects added by streaming.
    changed(object, LyN::Objects::GameObject::kInitChanges);
    for (const auto& modifier : object.modifiers()) {
        if (deferInit)
            modifier->initReset();
        else
            modifier->init();
    }

    if (deferInit) {
        levelInitFinishes_.push_back(object.serial);
        object.initFinishPending = true;
    }

    // 0x632250 calls 0x632D10 to recompute the rendered bit from control +0x20,
    // then queues the initial state flags; 0x610AE0 flushes them through 0x63DB30.
    // The sniper sight's file has +0x40 set while +0x20 is clear: it must start hidden,
    // so OBJ_ControlRenderSet(1) later produces the transition that registers its visual.
    object.renderedUpdate();
    object.stateChange(1);
}

}  // namespace LyN::World
