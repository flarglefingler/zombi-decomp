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
#include "Camera/modifier.h"
#include "Gear/Logging/Log.h"
#include "Gear/Perf.h"
#include "Dynamics/DynamicsModifier.h"
#include "K3D/light_modifier.h"
#include "K3D/lensflare_modifier.h"
#include "K3D/EffectModifier.h"
#include "K3D/GpuSprite/shape_sprite_gen_modifier.h"
#include "Events/EventModifier.h"
#include "K3D/Trail.h"
#include "K3D/Visual/visual_modifier.h"
#include "UserManager/UserManager.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "NodeNetwork/modifier.h"
#include "NavigationModifier/nmob_modifier.h"
#include "Math/matrix.h"
#include "Objects/modifier_header.h"
#include "Objects/Object.h"
#include "Objects/group_modifier.h"
#include "K3D/RenderParamsManager.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKitModifier.h"
#include "Sound/SnlModifier.h"
#include "Script/modifier.h"
#include "Script/world_reinit.h"
#include "World/ObjectsCheck.h"
#include "World/World.h"
#include "World/WorldCallbacks.h"
#include "Texts/TextModifier.h"
#include "Particles/ParticleModifier.h"
#include "Particles/ParticleSystem.h"
#include "Zones/ZoneModifier.h"
#include "Tables/TableModifier.h"
#include "Gear/Logging/Trace.h"

namespace LyN::World {

namespace {
// The ID in a component file's modifier header; -1 when it has none that can be read.
i32 modifierId(const LyN::BigFile::Library& library, u32 key) {
    try {
        auto bytes = library.read(key);
        return bytes ? LyN::Objects::readModifierHeader(LyN::Resource::Resource(std::move(*bytes))).id : -1;
    } catch (const std::exception&) {
        return -1;
    }
}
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

void Objects::levelLoadBegin() {
    // 0x60EF60: the loaded worlds' objects added (0x60D690 -> 0x60D560, then 0x60D790's list), each
    // by 0x610030 (the world's list +0x4180, its apply rank's list 0x6108D0), none initialised: the
    // init walk comes after (0x601880 -> 0x601CF0)
    levelLoad_ = LevelLoad::Adding;
    levelInits_.clear();
    levelInitAt_ = 0;
}

bool Objects::levelInitStep() {
    if (levelLoad_ == LevelLoad::None) return false;
    if (levelLoad_ == LevelLoad::Adding) {
        // The objects a reference read before their turn and no pass took in enter the world now, in
        // the scene's order, before the walk. [I] The exe's world adds every object of its worlds at
        // its own turn (the passes here take in a part of them: docs/deviations.md T22)
        while (!levelAhead_.empty()) {
            std::vector<std::pair<size_t, u32>> left;
            for (const auto& [key, o] : levelAhead_)
                if (o) left.emplace_back(placedIndex_.count(key) ? placedIndex_.at(key) : SIZE_MAX, key);
            if (left.empty()) break;
            std::sort(left.begin(), left.end());
            for (const auto& [index, key] : left) {
                if (index != SIZE_MAX && placed_)
                    takeIn((*placed_)[index]);
                else
                    levelAhead_.erase(key);
            }
        }

        levelAhead_.clear();
        linkLevelHierarchy();
        levelLoad_ = LevelLoad::Initialising;
    }

    // 0x601CF0: the list walked in its order (5 ms at a time in the asynchronous load), each object
    // still waiting initialised (0x601E90); one gone before its turn is skipped
    while (levelInitAt_ < levelInits_.size()) {
        LyN::Objects::GameObject* o = loadedObjectBySerial(levelInits_[levelInitAt_++]);
        if (o && o->initPending) {
            levelInit(*o);
            return true;
        }
    }

    levelLoad_ = LevelLoad::None;
    levelInits_.clear();
    levelInitAt_ = 0;
    return false;
}

void Objects::levelLoadEnd() {
    while (levelInitStep()) {}
}

void Objects::levelInitFinish() {
    // 0x601880 calls every world's 0x6A3030 before 0x6A2FC0 visits object modifiers.
    const auto pending = std::move(levelInitFinishes_);
    levelInitFinishes_.clear();
    for (u64 serial : pending) {
        LyN::Objects::GameObject* object = loadedObjectBySerial(serial);
        if (object && !object->destroyed)
            for (const auto& modifier : object->modifiers()) modifier->initFinish();
    }

    // (every object of the load is applied from here: the objects pass runs after the whole init)
    for (u64 serial : pending)
        if (LyN::Objects::GameObject* object = loadedObjectBySerial(serial)) object->initFinishPending = false;
}

void Objects::levelInit(LyN::Objects::GameObject& o) {
    // 0x601E90: its father first while the father waits (+0xC's object, flag 0x10), then the object:
    // the flags 0x40000 and 0x80000, its init (0x632250); its placement (0x63E1E0) is made as it
    // enters the world here (enter)
    if (o.father && o.father->initPending && !o.father->destroyed) levelInit(*o.father);
    if (!o.initPending) return;
    o.initPending = false;
    initialise(o, true);
}

size_t Objects::loadLevel(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool registered = false;
        try {
            auto bytes = library_.read(so.objectKey);
            if (!bytes) continue;
            const LyN::Objects::Object file = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
            for (const LyN::Resource::Ref* ref : file.components(LyN::AiNative::kComponent))
                if (classes_.find(LyN::AiNative::readComponent(library_, ref->key).className)) registered = true;
        } catch (const std::exception& e) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", so.objectKey,
                           library_.nameOf(so.objectKey).c_str(), e.what());
            continue;
        }

        if (!registered) continue;

        // (already in the world when an object taken in before named it, levelObject)
        bool in = false;
        for (const LyN::Objects::GameObject* l : level_) in = in || l->key() == so.objectKey;
        if (in) continue;
        if (!takeIn(so)) continue;
        n++;
    }

    linkLevelHierarchy();
    return n;
}

size_t Objects::loadLevelZones(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool in = false;
        for (const LyN::Objects::GameObject* l : level_) in = in || l->key() == so.objectKey;
        if (in) continue;
        if (takeIn(so)) n++;
    }

    linkLevelHierarchy();
    return n;
}

size_t Objects::loadLevelComponents(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool in = false;
        for (const LyN::Objects::GameObject* o : level_) in = in || (!o->destroyed && o->key() == so.objectKey);
        if (!in && takeIn(so)) ++n;
    }

    linkLevelHierarchy();
    return n;
}

size_t Objects::loadLevelBodies(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool in = false;
        for (const LyN::Objects::GameObject* l : level_) in = in || l->key() == so.objectKey;
        if (in) continue;
        if (takeIn(so)) n++;
    }

    linkLevelHierarchy();
    return n;
}

void Objects::setPlaced(const std::vector<LyN::K3D::SceneAiObject>* placed) {
    placed_ = placed;
    placedIndex_.clear();
    placedChildren_.clear();
    childPlacements_.clear();
    hierarchySlots_.clear();
    if (!placed) return;
    hierarchySlots_.resize(placed->size());
    placedIndex_.reserve(placed->size());
    for (size_t i = 0; i < placed->size(); i++) {
        placedIndex_.emplace((*placed)[i].objectKey, i);
        if ((*placed)[i].fatherKey) placedChildren_.push_back(i);
    }
}

void Objects::linkLevelHierarchy() {
    if (!placed_) return;
    std::unordered_map<u32, LyN::Objects::GameObject*> live;
    auto liveRead = [&] {
        live.clear();
        live.reserve(level_.size());
        for (LyN::Objects::GameObject* o : level_)
            if (!o->destroyed) live.emplace(o->key(), o);
    };

    liveRead();

    // A child the world runs hangs from its father (0x62ED80 -> 0x62F1D0), which the exe's world
    // holds like every object of its worlds: a placed father the engine's world hasn't taken in (a
    // waypoint, the shelters' CineWP_LinkCam under their sleep cameras) is taken in with its child,
    // read ahead while the level's objects are being added. [I] The engine takes the level's objects
    // in when something needs them (docs/deviations.md T22)
    for (bool more = true; more;) {
        more = false;
        for (size_t index : placedChildren_) {
            const LyN::K3D::SceneAiObject& placed = (*placed_)[index];
            if (!live.count(placed.objectKey) || live.count(placed.fatherKey)) continue;
            const auto f = placedIndex_.find(placed.fatherKey);
            if (f == placedIndex_.end()) continue;
            if (levelLoad_ == LevelLoad::Adding) {
                readAhead((*placed_)[f->second]);
            } else if (takeIn((*placed_)[f->second])) {
                more = true;
            }
        }

        if (more) liveRead();
    }

    for (size_t index : placedChildren_) {
        const LyN::K3D::SceneAiObject& placed = (*placed_)[index];
        const auto child = live.find(placed.objectKey);
        const auto father = live.find(placed.fatherKey);

        if (child == live.end() || father == live.end() || child->second->father == father->second) continue;
        child->second->hierarchyLocal = placed.hierarchyLocal;
        child->second->fatherSet(father->second);  // 0x62ED80 -> 0x62F1D0
    }
}

LyN::Objects::GameObject* Objects::readAhead(const LyN::K3D::SceneAiObject& so) {
    // DAT_00DB9258 vt+0x28 (0xB92EE0 -> 0xB88A00): the loader's resource of that key, which the load
    // step adds to the world at its turn
    if (auto it = levelAhead_.find(so.objectKey); it != levelAhead_.end()) return it->second.get();
    std::unique_ptr<LyN::Objects::GameObject> read;
    try {
        read = this->read(so.objectKey, true);
        read->matrix = so.transform;
        read->initMatrix = so.transform;
    } catch (const std::exception& e) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", so.objectKey,
                       library_.nameOf(so.objectKey).c_str(), e.what());
    }

    return levelAhead_.emplace(so.objectKey, std::move(read)).first->second.get();
}

LyN::Objects::GameObject* Objects::takeIn(const LyN::K3D::SceneAiObject& so) {
    std::unique_ptr<LyN::Objects::GameObject> read;
    if (auto it = levelAhead_.find(so.objectKey); it != levelAhead_.end()) {
        // read before its turn (readAhead); null: it couldn't be read (logged then)
        read = std::move(it->second);
        levelAhead_.erase(it);
        if (!read) return nullptr;
    } else {
        try {
            read = this->read(so.objectKey, true);
        } catch (const std::exception& e) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", so.objectKey,
                           library_.nameOf(so.objectKey).c_str(), e.what());
            return nullptr;
        }
    }

    // Before it enters the world (its instances' reset and init read it): its volume, which
    // places it as the scene did, its COBs linked to the world's instances (the scene's, by its
    // object and .coi), its visuals the scene's draws
    LyN::Objects::GameObject* o = enter(
        std::move(read), &so.transform,
        [&](LyN::Objects::GameObject& g) {
            g.volume = so.volume;
            g.level = true;
            g.worldKey = so.worldKey;
            for (const auto& m : g.modifiers()) {
                if (auto* c = dynamic_cast<LyN::CollisionObject::Modifier*>(m.get()); c && collision_) {
                    for (LyN::CollisionObject::Instance& i : collision_->instances)
                        if (i.objectKey == so.objectKey && i.coiKey == c->fileKey()) {
                            c->link(&i);
                            break;
                        }
                }

                if (auto* v = dynamic_cast<LyN::K3D::VisualModifier*>(m.get())) v->sceneDrawnSet();
            }
        },
        levelLoad_ == LevelLoad::Adding);
    if (o) {
        level_.push_back(o);
        lists_.invalidate();
    }

    return o;
}

LyN::Objects::GameObject* Objects::levelObject(u32 key, bool model) {
    if (!key) return nullptr;
    for (LyN::Objects::GameObject* o : level_)
        if (o->key() == key && !o->destroyed) return o;

    // An object the world loaded from that file itself (a kit's: Triggers.obj, the managers), not a copy
    // A destroyed ActivatorEvent can run its stop triggers while flush() is
    // erasing objects. std::remove_if moves unique_ptrs before their final
    // destructors run, so this search can see a moved-from (null) slot.
    for (const auto& o : objects_)
        if (o && o->key() == key && !o->duplicated && !o->destroyed && !o->appliedByOwner) return o.get();
    if (placed_) {
        if (auto it = placedIndex_.find(key); it != placedIndex_.end()) {
            // During the level load's adds the object isn't added before its turn (levelLoadBegin)
            if (levelLoad_ == LevelLoad::Adding) return readAhead((*placed_)[it->second]);
            if (LyN::Objects::GameObject* o = takeIn((*placed_)[it->second])) {
                linkLevelHierarchy();
                return o;
            }
        }
    }

    const bool held = loaderHolds(key);  // (ZD_LOG_UNLOADED notes a key it doesn't hold)
    return model && held ? this->model(key) : nullptr;
}

bool Objects::loaderHolds(u32 key) const {
    // 0xB88A00: the loader's table, which holds what the state's loads made (wor::loadedObjects)
    if (!key) return false;
    if (loaded_.empty() || loaded_.count(key) || loadedKits_.count(key)) return true;
    for (const auto& o : objects_)
        if (o && o->key() == key && !o->duplicated && !o->destroyed) return true;
    if (Gear::traceOn(Gear::Channel::Unloaded) && unloadedLogged_.insert(key).second)
        Gear::trace(Gear::Channel::Unloaded,
                    "object %08X (%s): no world of the level state loads it, the lookup finds none\n", key,
                    library_.nameOf(key).c_str());

    return false;
}

LyN::Objects::GameObject* Objects::loadedObject(u32 key) const {
    if (!key) return nullptr;
    for (const auto& object : objects_)
        if (object->key() == key && !object->destroyed && !object->unloaded && object->inWorld()) return object.get();

    return nullptr;
}

LyN::Objects::GameObject* Objects::loadedObjectBySerial(u32 serial) const {
    const auto found = serialObjects_.find(serial);
    if (found == serialObjects_.end() || found->second->destroyed) return nullptr;
    return found->second;
}

u32 Objects::scrObjectWord(const LyN::Objects::GameObject* object) {
    if (!object || object->destroyed) return 0;
    const u32 serial = object->debugSerialGet();
    if (const auto found = scrSerialTokens_.find(serial); found != scrSerialTokens_.end()) return found->second;

    // These words stand for pointers. Avoid every shipped resource key so a literal object
    // and a resolved object never share a word.
    for (u32 count = 0; count < 0x0FFFFFFFu; ++count) {
        const u32 token = nextScrToken_++;
        if (!token || library_.find(token) || scrTokenSerials_.contains(token)) continue;
        scrTokenSerials_.emplace(token, serial);
        scrSerialTokens_.emplace(serial, token);

        return token;
    }

    return 0;
}

LyN::Objects::GameObject* Objects::scrObject(u32 word) {
    if (!word) return nullptr;
    if (const auto found = scrTokenSerials_.find(word); found != scrTokenSerials_.end())
        return loadedObjectBySerial(found->second);
    return levelObject(word, false);
}

size_t Objects::listCount(u32 list) const {
    if (!placed_ || list >= 16) return 0;
    const u16 bit = u16(1u << list);
    return size_t(std::count_if(placed_->begin(), placed_->end(),
                                [bit](const LyN::K3D::SceneAiObject& o) { return (o.listFlagInit & bit) != 0; }));
}

LyN::Objects::GameObject* Objects::listObject(u32 list, size_t index) {
    if (!placed_ || list >= 16) return nullptr;
    const u16 bit = u16(1u << list);
    for (const LyN::K3D::SceneAiObject& o : *placed_) {
        if (!(o.listFlagInit & bit)) continue;
        if (index-- == 0) return levelObject(o.objectKey, false);
    }

    return nullptr;
}

LyN::Objects::GameObject* Objects::kitObject(u32 key) const {
    if (!key) return nullptr;
    for (const auto& o : objects_)
        if (o && o->key() == key && !o->duplicated && !o->destroyed) return o.get();
    return nullptr;
}

std::optional<Gear::Mat4> Objects::hierarchyWorld(const LyN::K3D::SceneAiObject& child) const {
    // 0x62F250 marks the hierarchy's children dirty when a father moves; 0x62F340 -> 0x62EB80 composes each local
    // transform with that father's current matrix. A placed object's result is kept in its slot for the call (the
    // slot is its key's first placed index, as the key's entry in the cache was); a loop and a missing father
    // answer none.
    if (!child.fatherKey) return std::nullopt;
    const size_t own = placedIndex_.find(child.objectKey)->second;
    if (hierarchySlots_[own].stamp == hierarchyStamp_) return hierarchySlots_[own].world;
    if (hierarchySlots_[own].visiting) return std::nullopt;
    hierarchySlots_[own].visiting = true;
    std::optional<Gear::Mat4> parent;
    if (const LyN::Objects::GameObject* father = lists_.levelObjectByKey(child.fatherKey)) {
        parent = father->matrix;
    } else if (auto it = placedIndex_.find(child.fatherKey); it != placedIndex_.end()) {
        parent = hierarchyWorld((*placed_)[it->second]);
    }

    HierarchySlot& slot = hierarchySlots_[own];
    slot.visiting = false;
    slot.stamp = hierarchyStamp_;
    slot.world = parent ? std::optional<Gear::Mat4>(LyN::Math::mul(child.hierarchyLocal, *parent)) : std::nullopt;

    return slot.world;
}

const std::vector<LyN::K3D::ObjectPlacement>& Objects::placements() const {
    lists_.update(objects_, level_);

    // (ZD_CHECK_OBJECT_LISTS: the original function's answer, to compare with this one's)
    const std::vector<LyN::K3D::ObjectPlacement> expected =
        ObjectsCheck::enabled() ? ObjectsCheck::placements(*this) : std::vector<LyN::K3D::ObjectPlacement>{};
    std::vector<LyN::K3D::ObjectPlacement>& out = placements_;
    size_t count = 0;

    // The entries are reused from call to call: each one is set in full, its vectors emptied and refilled
    auto next = [&]() -> LyN::K3D::ObjectPlacement& {
        if (count == out.size()) out.emplace_back();
        return out[count++];
    };
    for (const ObjectLists::LevelEntry& e : lists_.level()) {
        const LyN::Objects::GameObject* o = e.object;
        if (o->destroyed) continue;
        LyN::K3D::ObjectPlacement& p = next();
        p.objectKey = o->key();
        p.transform = o->matrix;
        p.sectors = o->sectors;
        p.hiddenVisuals.clear();
        p.viewports.clear();
        p.lightsVisible = (o->flags & LyN::Objects::GameObject::kFlagLights) != 0;
        p.lightMultipliers.clear();
        p.lensFlares.clear();
        p.precompGroups.reset();
        for (u32 i = e.lights[0]; i < e.lights[1]; i++) {
            const LyN::K3D::LightModifier* l = lists_.levelLights()[i];
            p.lightMultipliers.emplace_back(l->fileKey(), l->multiplier());
        }

        for (u32 i = e.flares[0]; i < e.flares[1]; i++) {
            const LyN::K3D::LensFlareModifier* f = lists_.levelFlares()[i];
            p.lensFlares.push_back({f->fileKey(), f->registered(), f->intensity()});
        }

        if (const LyN::RenderParams::Modifier* r = e.renderParams)
            p.precompGroups = std::array<f32, 4>{r->settings().precompGroups[0], r->settings().precompGroups[1],
                                                 r->settings().precompGroups[2], r->settings().precompGroups[3]};

        // A visual whose modifier doesn't render, or whose object isn't asked to render (control
        // 0x20, the scene's rule at load), is out of the visibility manager (0x63F550)
        for (u32 i = e.visuals[0]; i < e.visuals[1]; i++) {
            const LyN::K3D::VisualModifier* v = lists_.levelVisuals()[i];
            if (!v->sceneDrawn()) continue;
            if (!v->rendered() || !(o->flags & LyN::Objects::GameObject::kFlagVisuals) || v->drawnAsItem())
                p.hiddenVisuals.push_back(v->fileKey());
            p.viewports.emplace_back(v->fileKey(), v->viewportVisibility());
        }
    }

    // 0x62F250 marks the hierarchy's children dirty when a father moves;
    // 0x62F340 -> 0x62EB80 composes each local transform with that father's
    // current matrix. The scene's non-AI objects aren't run by this host world,
    // so carry their render placements through the same file hierarchy here.
    // This also works after a continue: the live door has its restored matrix,
    // while placed_ holds the newly loaded area's original local child matrix.
    if (placed_) {
        if (hierarchySlots_.size() != placed_->size()) hierarchySlots_.assign(placed_->size(), HierarchySlot{});
        if (childPlacements_.size() != placed_->size()) childPlacements_.assign(placed_->size(), ChildPlacement{});
        if (++hierarchyStamp_ == 0) {  // (the counter wrapped: no slot's stamp is this call's)
            for (HierarchySlot& slot : hierarchySlots_) slot.stamp = 0;
            hierarchyStamp_ = 1;
        }

        for (size_t index : placedChildren_) {
            const auto& child = (*placed_)[index];
            if (lists_.levelObjectByKey(child.objectKey) || !child.renderedAtLoad) continue;
            const auto world = hierarchyWorld(child);
            if (!world) continue;
            LyN::K3D::ObjectPlacement& p = next();
            p.objectKey = child.objectKey;
            p.transform = *world;
            p.hiddenVisuals.clear();
            p.viewports.clear();
            p.lightsVisible = true;
            p.lightMultipliers.clear();
            p.lensFlares.clear();
            p.precompGroups.reset();
            p.sectors = LyN::K3D::SectorList{};
            if (sectors_ && (!sectors_->empty() || !child.sectoExceptions.empty())) {
                // The sectors its volume overlaps at that matrix: a function of the placed object and the matrix,
                // so kept while the matrix is the same
                ChildPlacement& kept = childPlacements_[index];
                if (!kept.valid || std::memcmp(kept.world.m, world->m, sizeof(world->m)) != 0) {
                    kept.world = *world;
                    kept.sectors = LyN::K3D::placeObject(*sectors_, child.volume, child.controlFlags, child.sectoMask,
                                                         child.sectoExceptions, *world)
                                       .sectors;
                    kept.valid = true;
                }

                p.sectors = kept.sectors;
            }
        }
    }

    // The level objects destroyed (a picked-up item): their scene draws hidden for good
    for (const LyN::K3D::ObjectPlacement& g : gone_) next() = g;
    out.resize(count);
    if (ObjectsCheck::enabled()) ObjectsCheck::comparePlacements(out, expected);

    return out;
}

LyN::Objects::GameObject* Objects::add(std::unique_ptr<LyN::Objects::GameObject> o) {
    // The object's init (0x632250, unless its control bit 0x4000000, which 0x633320 sets on a copy and
    // GameObject::duplicate answers by taking the model's bits instead): its pause
    // flags (+0x18 & 0x300000, and 0xC000) cleared, then set from the world's pauses for a pausable
    // object, so an object made while the world is paused (an area change's, during the loading) waits
    // for the unpause
    o->flags &= ~0x30C000u;
    if ((flags_ & 0x1000u) && !(o->control & 0x4000u)) o->flags |= 0x100000u;
    if ((flags_ & 0x2000u) && !(o->control & 0x8000u)) o->flags |= 0x200000u;
    o->serial = ++serial_;
    o->maker = applying_;
    serialObjects_.emplace(o->serial, o.get());
    objects_.push_back(std::move(o));
    lists_.invalidate();

    return objects_.back().get();
}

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
