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

// Objects (part 1 of 5 of the old Objects source, split in wave 5.6, no function touched): construction and
// teardown, the object reader, the model and template worlds, the assets, loading and initialising an object.

namespace LyN::World {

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
    const LyN::K3D::SectorSystem::Found found = sectors_->applyQuery(point, std::min(max, 10u));
    if (!sectorRefresh_ && found.size() == previousCount && std::equal(found.begin(), found.end(), previous))
        return previousCount;
    auto adjust = [this](u32 sector, i32 step) {
        if (sector >= activeSectors_.size() || !sectors_->registered(u16(sector))) return;
        auto apply = [this, step](u16 s) {
            if (s >= activeSectors_.size()) return;
            if (step < 0 && activeSectors_[s] == 0) return;
            activeSectors_[s] += step;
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
    for (const auto& m : worldModifiers_) modifierForget(m.get());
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

std::unique_ptr<LyN::Objects::GameObject> Objects::read(u32 key, bool inWorld) {
    auto bytes = library_.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    const LyN::Objects::Object file = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
    auto o = std::make_unique<LyN::Objects::GameObject>(*this, key, inWorld);

    // (a child's transform is relative to its father's; the objects loaded here have none [I])
    o->matrix = file.transform.matrix();

    // 0x51A400 retains the drawn matrix, unscaled rotation and scaled flag.
    // 0x4B5C50 extracts the full scale matrix, preserving reflected axes too.
    o->scaled = (file.transform.flags & 1) != 0;
    if (o->scaled) {
        Gear::Mat4 drawn = o->matrix;
        drawn.m[12] = drawn.m[13] = drawn.m[14] = 0;
        const auto rotation = Gear::Mat4::fromRowAxes(file.transform.rotation, {0, 0, 0});
        o->scale = LyN::Math::mulRigidInverse(drawn, rotation);
    }

    o->initMatrix = o->matrix;  // the block's initial copy (+0x90), kept with control flag 0x80
    o->applyRank = file.applyPrio;
    o->renderRank = file.applyAlwaysPrio;
    o->customBitsInit = file.customBitsInit;  // +0x1C
    o->customBits = file.customBitsInit;      // +0x20 from mu32_CustomBitsInit (+0x1C), 0x632250
    o->listFlagInit = file.listFlagInit;
    o->hierarchyFlags = file.hierarchyFlags;
    o->dynamicState = file.dynamicState;
    o->sectoMask = file.sectoMask;
    o->sectoExceptions = file.sectoExceptions;

    // The run-time control flags (0x632250): the file's, with bit 8 (apply) from 4, bit 0x20
    // (render) from 0x10 (rendered from load, 0x6322AC), bit 0x40000 (active whatever the sectors)
    // from 0x20000, and 0x1000 cleared; then the applied bit 0x400 from 8 (0x632BA0: the fathers'
    // too, which these objects don't have), whatever the file's 0x400 says. The rendered bit 0x40 is the
    // init's (initialise: 0x632D10, GameObject::renderedUpdate), as a copy's is (GameObject::duplicate)
    u32 control = file.controlFlags;
    control = (control & 4) ? (control | 8) : (control & ~8u);
    control = (control & LyN::Objects::kControlRenderInit) ? (control | LyN::Objects::GameObject::kControlRender)
                                                           : (control & ~LyN::Objects::GameObject::kControlRender);
    control = (control & 0x20000) ? (control | 0x40000) : (control & ~0x40000u);
    control &= ~0x1000u;
    control = (control & LyN::Objects::GameObject::kControlApply)
                  ? (control | LyN::Objects::GameObject::kControlApplied)
                  : (control & ~LyN::Objects::GameObject::kControlApplied);
    o->control = control;

    // Its components, in the file's order (zd_OBJ_Load 0x6E9850 loads each with its class's
    // loader), but the references the file marks unresolved (flag 0x10000000, which 0x6E9850
    // skips: a prefab's editor leftovers, e.g. the commodes' first sound kit). A component that
    // can't be read is logged and kept empty, so the list stays whole.
    for (const LyN::Resource::Ref& ref : file.refs) {
        if (!ref.resolvedByLoader()) continue;
        auto failed = [&](const std::exception& e) {
            // (once per component file: the level's objects share theirs)
            if (failedComponents_.insert(ref.key).second)
                Gear::logCoded("WORld", Gear::Severity::Warning, 9001, "object %s: component $k%08X (%s): %s",
                               library_.nameOf(key).c_str(), ref.key, library_.nameOf(ref.key).c_str(), e.what());
        };

        switch (ref.role) {
            case LyN::Objects::kComponentGroup:
                try {
                    auto bytes = library_.read(ref.key);
                    if (!bytes) throw Gear::LoadError("group not in the archives");
                    o->modifierAdd(std::make_unique<LyN::Objects::GroupModifier>(
                        ref.key, key, LyN::Objects::parseGroup(LyN::Resource::Resource(std::move(*bytes)))));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case 0x34:  // CAM: ZOMBI.exe 0x6C9C50 / 0x767AA0
                try {
                    o->modifierAdd(LyN::Camera::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Skeleton::kComponent:
                try {
                    o->modifierAdd(LyN::Skeleton::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(
                        std::make_unique<LyN::Skeleton::Modifier>(ref.key, key, 0, LyN::Skeleton::Skeleton{}));
                }

                break;
            case LyN::Dynamics::kComponent:
                try {
                    o->modifierAdd(LyN::Dynamics::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Dynamics::Modifier>(LyN::Dynamics::Dyn{}, ref.key, key));
                }

                break;
            case LyN::NodeNetwork::kComponent:
                try {
                    o->modifierAdd(LyN::NodeNetwork::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::AiNative::kComponent:
                try {
                    o->modifierAdd(LyN::AiNative::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::AiNative::Modifier>(LyN::AiNative::Component{}, ref.key, key));
                }

                break;
            case LyN::NavigationModifier::kNmobClass:
                try {
                    o->modifierAdd(LyN::NavigationModifier::NmobModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::CollisionObject::kComponent:
                o->modifierAdd(std::make_unique<LyN::CollisionObject::Modifier>(ref.key, key));
                break;
            case LyN::K3D::kComponentLight:
                try {
                    o->modifierAdd(LyN::K3D::LightModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::kComponentLensFlare:  // LNS (0x8342A0 -> 0x76D5F0)
                try {
                    o->modifierAdd(LyN::K3D::LensFlareModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::kComponentEffect:
                try {
                    o->modifierAdd(LyN::K3D::EffectModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Objects::kComponentEvents:
                try {
                    o->modifierAdd(LyN::Events::EventModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Objects::kComponentTrail:  // K3D_Trail, TRG (0x818F60)
                try {
                    o->modifierAdd(LyN::K3D::TrailModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::kComponentVisual:
                try {
                    o->modifierAdd(LyN::K3D::VisualModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Tables::kComponent:
                try {
                    o->modifierAdd(LyN::Tables::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Sound::kComponentSoundKit:
                try {
                    o->modifierAdd(LyN::Sound::KitModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Sound::kComponentMusic:  // SNL (0x819450): Mng_Music.snl
                try {
                    o->modifierAdd(LyN::Sound::SnlModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Texts::kComponent:
                try {
                    o->modifierAdd(LyN::Texts::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Zones::kComponent:
                try {
                    o->modifierAdd(LyN::Zones::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Actions::kComponent:
                try {
                    o->modifierAdd(LyN::Actions::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Actions::Modifier>(ref.key, key, nullptr, 0));
                }

                break;
            case LyN::Animation::kComponent:
                try {
                    o->modifierAdd(LyN::Animation::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Motion::kComponent:
                try {
                    o->modifierAdd(LyN::Motion::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::Particles::kComponent:
                try {
                    o->modifierAdd(LyN::Particles::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::K3D::ShapeSpriteGenModifier::kComponent:  // ViD_ENGTYPE_ShapeSpriteGen, .ssg (0x76FD80)
                try {
                    o->modifierAdd(LyN::K3D::ShapeSpriteGenModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            case LyN::RenderParams::Modifier::kType:
                // A render-parameter volume (0x7ABCA0): its block, which events set parameters of
                // (0x83C3F0); not one of the frame's global sources (the volumes' list, 0x747380)
                try {
                    auto bytes = library_.read(ref.key);
                    if (!bytes) throw Gear::LoadError("not in the archives");
                    const LyN::Resource::Resource r(std::move(*bytes));
                    o->modifierAdd(std::make_unique<LyN::RenderParams::Modifier>(
                        ref.key, key, LyN::Objects::readModifierHeader(r).flags,
                        LyN::World::parseRenderParams(r).settings, nullptr));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                }

                break;
            default:
                o->modifierAdd(std::make_unique<LyN::Objects::Modifier>(ref.role, ref.key, key));
                break;
        }

        o->modifiers().back()->setId(modifierId(library_, ref.key));
    }

    place(*o);
    return o;
}

LyN::Objects::GameObject* Objects::model(u32 key) {
    if (auto it = models_.find(key); it != models_.end()) return it->second.get();
    std::unique_ptr<LyN::Objects::GameObject> o;
    try {
        o = read(key, false);
    } catch (const std::exception& e) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", key,
                       library_.nameOf(key).c_str(), e.what());
    }

    // A model is an object of the exe's world: made while a pause is on, it is paused (0x632250, as add()
    // does), and the pauses reach it (pauseApply), so the copies that take its bits (GameObject::
    // duplicate: 0x633320) are paused exactly when the world is
    if (o) {
        if ((flags_ & 0x1000u) && !(o->control & 0x4000u)) o->flags |= 0x100000u;
        if ((flags_ & 0x2000u) && !(o->control & 0x8000u)) o->flags |= 0x200000u;
    }

    return models_.emplace(key, std::move(o)).first->second.get();
}

size_t Objects::loadTemplateWorld(u32 worldKey) {
    size_t n = 0;
    try {
        auto bytes = library_.read(worldKey);
        if (!bytes) throw Gear::LoadError("not in the archives");
        const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
        for (u32 o : world.objectKeys)
            if (model(o)) n++;
    } catch (const std::exception& e) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9003, "world $k%08X (%s): %s", worldKey,
                       library_.nameOf(worldKey).c_str(), e.what());
    }

    return n;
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
    std::unique_ptr<LyN::Objects::GameObject> read;
    try {
        read = this->read(key, true);
    } catch (const std::exception& e) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", key,
                       library_.nameOf(key).c_str(), e.what());
        return nullptr;
    }

    return enter(std::move(read), world);
}

LyN::Objects::GameObject* Objects::enter(std::unique_ptr<LyN::Objects::GameObject> read, const Gear::Mat4* world,
                                         const std::function<void(LyN::Objects::GameObject&)>& prepare,
                                         bool deferInit) {
    if (world) {
        read->matrix = *world;
        read->initMatrix = *world;
    }

    if (prepare) prepare(*read);
    if (world) place(*read);
    LyN::Objects::GameObject* o = add(std::move(read));
    for (const auto& m : o->modifiers()) m->enterWorld();
    if (deferInit) {
        o->initPending = true;
        levelInits_.push_back(o->serial);
        return o;
    }

    initialise(*o);
    return o;
}

void Objects::initialise(LyN::Objects::GameObject& o, bool deferInit) {
    o.appliedUpdate();
    o.renderedUpdate();
    o.stateChange(1);

    // 0x632250 queues all initial changes before the modifiers' init callbacks.
    // The later 0x610AE0 flush reaches SKL's 0x6382C0 with flag 2, placing its
    // bound skins through TBL (0x69EBC0), including objects added by streaming.
    changed(o, LyN::Objects::GameObject::kInitChanges);
    for (const auto& m : o.modifiers()) {
        if (deferInit)
            m->initReset();
        else
            m->init();
    }

    if (deferInit) {
        levelInitFinishes_.push_back(o.serial);
        o.initFinishPending = true;
    }

    // 0x632250 calls 0x632D10 to recompute the rendered bit from control +0x20,
    // then queues the initial state flags; 0x610AE0 flushes them through 0x63DB30.
    // The sniper sight's file has +0x40 set while +0x20 is clear: it must start hidden,
    // so OBJ_ControlRenderSet(1) later produces the transition that registers its visual.
    o.renderedUpdate();
    o.stateChange(1);
}

}  // namespace LyN::World
