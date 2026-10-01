#include "wor/objects.h"

#include <algorithm>

#include "act/modifier.h"
#include "ai/class_registrator.h"
#include "ai/instance.h"
#include "ai/modifier.h"
#include "core/log.h"
#include "dyn/modifier.h"
#include "k3d/light_modifier.h"
#include "lyn/user_manager.h"
#include "obj/modifier_header.h"
#include "obj/object.h"
#include "skl/modifier.h"
#include "snd/kit_modifier.h"
#include "wor/world.h"
#include "txt/modifier.h"
#include "zde/modifier.h"

namespace wor {

namespace {
// The ID in a component file's modifier header; -1 when it has none that can be read.
i32 modifierId(const big::Library& library, u32 key) {
    try {
        auto bytes = library.read(key);
        return bytes ? obj::readModifierHeader(res::Resource(std::move(*bytes))).id : -1;
    } catch (const std::exception&) {
        return -1;
    }
}
}  // namespace

Objects::~Objects() = default;

std::unique_ptr<obj::GameObject> Objects::read(u32 key, bool inWorld) {
    auto bytes = library_.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", key));
    const obj::Object file = obj::parse(res::Resource(std::move(*bytes)));
    auto o = std::make_unique<obj::GameObject>(*this, key, inWorld);
    // (a child's transform is relative to its father's; the objects loaded here have none [I])
    o->matrix = file.transform.matrix();
    o->applyRank = file.applyPrio;
    o->customBits = file.customBitsInit;  // +0x20 from mu32_CustomBitsInit (+0x1C), 0x632250
    o->sectoMask = file.sectoMask;
    o->sectoExceptions = file.sectoExceptions;
    // The run-time control flags (0x632250): the file's, with bit 0x20 (render) from 0x10
    // (rendered from load, 0x6322AC), bit 8 (apply) from 4, and 0x1000 cleared
    u32 control = file.controlFlags;
    control = (control & obj::kControlRenderInit) ? (control | obj::GameObject::kControlRender)
                                                   : (control & ~obj::GameObject::kControlRender);
    control = (control & 4) ? (control | 8) : (control & ~8u);
    o->control = control & ~0x1000u;
    // Its components, in the file's order (zd_OBJ_Load 0x6E9850 loads each with its class's
    // loader). A component that can't be read is logged and kept empty, so the list stays whole.
    for (const res::Ref& ref : file.refs) {
        auto failed = [&](const std::exception& e) {
            // (once per component file: the level's objects share theirs)
            if (failedComponents_.insert(ref.key).second)
                LOG_WARN("%s: component %08X %s: %s", library_.nameOf(key).c_str(), ref.key, library_.nameOf(ref.key).c_str(),
                         e.what());
        };
        switch (ref.role) {
            case skl::kComponent:
                try {
                    o->modifierAdd(skl::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<skl::Modifier>(ref.key, key, 0, skl::Skeleton{}));
                }
                break;
            case dyn::kComponent:
                try {
                    o->modifierAdd(dyn::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<dyn::Modifier>(dyn::Dyn{}, ref.key, key));
                }
                break;
            case ai::kComponent:
                try {
                    o->modifierAdd(ai::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<ai::Modifier>(ai::Component{}, ref.key, key));
                }
                break;
            case k3d::kComponentLight:
                try {
                    o->modifierAdd(k3d::LightModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<obj::Modifier>(ref.role, ref.key, key));
                }
                break;
            case snd::kComponentSoundKit:
                try {
                    o->modifierAdd(snd::KitModifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<obj::Modifier>(ref.role, ref.key, key));
                }
                break;
            case txt::kComponent:
                try {
                    o->modifierAdd(txt::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<obj::Modifier>(ref.role, ref.key, key));
                }
                break;
            case zde::kComponent:
                try {
                    o->modifierAdd(zde::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<obj::Modifier>(ref.role, ref.key, key));
                }
                break;
            case act::kComponent:
                try {
                    o->modifierAdd(act::Modifier::load(library_, ref.key, key));
                } catch (const std::exception& e) {
                    failed(e);
                    o->modifierAdd(std::make_unique<act::Modifier>(ref.key, key, nullptr, 0));
                }
                break;
            default: o->modifierAdd(std::make_unique<obj::Modifier>(ref.role, ref.key, key)); break;
        }
        o->modifiers().back()->setId(modifierId(library_, ref.key));
    }
    place(*o);
    return o;
}

obj::GameObject* Objects::model(u32 key) {
    if (auto it = models_.find(key); it != models_.end()) return it->second.get();
    std::unique_ptr<obj::GameObject> o;
    try {
        o = read(key, false);
    } catch (const std::exception& e) {
        LOG_WARN("object %08X (%s): %s", key, library_.nameOf(key).c_str(), e.what());
    }
    return models_.emplace(key, std::move(o)).first->second.get();
}

obj::GameObject* Objects::load(u32 key, const core::Mat4* world) {
    std::unique_ptr<obj::GameObject> read;
    try {
        read = this->read(key, true);
    } catch (const std::exception& e) {
        LOG_WARN("object %08X (%s): %s", key, library_.nameOf(key).c_str(), e.what());
        return nullptr;
    }
    if (world) {
        read->matrix = *world;
        place(*read);
    }
    obj::GameObject* o = add(std::move(read));
    for (const auto& m : o->modifiers()) m->enterWorld();
    for (const auto& m : o->modifiers()) m->init();
    return o;
}

size_t Objects::loadLevel(const std::vector<k3d::SceneAiObject>& objects) {
    size_t n = 0;
    for (const k3d::SceneAiObject& so : objects) {
        bool registered = false;
        try {
            auto bytes = library_.read(so.objectKey);
            if (!bytes) continue;
            const obj::Object file = obj::parse(res::Resource(std::move(*bytes)));
            for (const res::Ref* ref : file.components(ai::kComponent))
                if (classes_.find(ai::readComponent(library_, ref->key).className)) registered = true;
        } catch (const std::exception& e) {
            LOG_WARN("object %08X (%s): %s", so.objectKey, library_.nameOf(so.objectKey).c_str(), e.what());
            continue;
        }
        if (registered && load(so.objectKey, &so.transform)) n++;
    }
    return n;
}

obj::GameObject* Objects::add(std::unique_ptr<obj::GameObject> o) {
    objects_.push_back(std::move(o));
    return objects_.back().get();
}

size_t Objects::loadWorldModifiers(u32 worldKey) {
    size_t n = 0;
    try {
        auto bytes = library_.read(worldKey);
        if (!bytes) throw core::LoadError("not in the archives");
        const wor::World world = wor::parse(worldKey, res::Resource(std::move(*bytes)));
        for (const res::Ref& ref : world.refs) {
            auto mdf = library_.read(ref.key);
            if (!mdf) continue;
            const res::Resource list(std::move(*mdf));
            if (list.tag() != "MDF_") continue;
            for (const res::Ref& m : list.refs()) {
                auto file = library_.read(m.key);
                if (!file) continue;
                const res::Resource r(std::move(*file));
                if (r.tag() != "AI") continue;
                // [I] Applied at start: the header's flag 1 (the world applies the modifiers with its
                // run-time flag 2, 0x6A21D0)
                if (!(obj::readModifierHeader(r).flags & 1)) continue;
                auto ai = ai::Modifier::load(library_, m.key, worldKey);
                ai->setId(modifierId(library_, m.key));
                ai->instantiate(*this);
                ai->init();
                worldModifiers_.push_back(std::move(ai));
                n++;
            }
        }
    } catch (const std::exception& e) {
        LOG_WARN("world %08X (%s): %s", worldKey, library_.nameOf(worldKey).c_str(), e.what());
    }
    return n;
}

void Objects::pass(f32 dt) {
    // 0x601010: first every world's own modifiers (0x6A21D0: each applied one's apply, then its
    // after-apply callbacks), then the objects
    for (const auto& m : worldModifiers_) {
        m->apply(dt);
        m->callbacksRun(ai::kCallbackAfterApply);
    }
    std::vector<obj::GameObject*> order;
    for (const auto& o : objects_) order.push_back(o.get());
    std::stable_sort(order.begin(), order.end(),
                     [](const obj::GameObject* a, const obj::GameObject* b) { return a->applyRank < b->applyRank; });
    for (obj::GameObject* o : order) o->apply(dt);
    // (the physics steps, 0xB690A0 / 0xB68FA0 / 0xB68CA0: MOTION isn't implemented)
    if (users_) users_->objectPassEnd();  // 0x4632E0
}

void Objects::endFrame() {
    for (const auto& o : objects_)
        for (const auto& m : o->modifiers()) m->frameEnd();
}

void Objects::prepare() {
    // 0x63B9C0 -> 0x63D8B0 on each visible object: its modifiers whose flags have 0x2002, vt+0x3C.
    // [I] Every object in the world, every modifier: the visible objects' lists (+0x453C, by
    // sector) and the modifier flags aren't mirrored
    for (const auto& o : objects_)
        for (const auto& m : o->modifiers()) m->prepare();
}

void Objects::changed(obj::GameObject& o, u32 flags) {
    // 0x62F3F0: queued when it had no change pending (0x60CEB0)
    if (o.pendingChanges == 0) changed_.push_back(&o);
    o.pendingChanges |= flags;
}

void Objects::flush() {
    // 0x610AE0
    const std::vector<obj::GameObject*> list = std::move(changed_);
    changed_.clear();
    for (obj::GameObject* o : list) {
        const u32 c = o->pendingChanges;
        if (c & ~1u) o->stateChange(c & ~1u);
        if (c & 7) place(*o);  // 0x63E1E0
        if (c & 1) o->stateChange(c & 1);
        o->pendingChanges = 0;
    }
}

void Objects::place(obj::GameObject& o) const {
    // 0x63E1E0: an object without a secto mask stays in sector 0 unless its exceptions add
    // sectors; with one, the sectors its volume overlaps. [I] The volume from its modifiers (the
    // object's +0x64, 0x63DB30 flag 4) isn't computed: its position is queried.
    const core::Vec3 pos{o.matrix.at(0, 3), o.matrix.at(1, 3), o.matrix.at(2, 3)};
    if (sectors_ && !sectors_->empty()) {
        o.sectors = sectors_->objectSectors(o.sectoMask, o.sectoExceptions, nullptr, false, pos);
    } else {
        o.sectors = k3d::SectorList{};
    }
}

std::vector<k3d::LightItem> Objects::lightItems() const {
    std::vector<k3d::LightItem> items;
    for (const auto& o : objects_)
        for (const auto& m : o->modifiers())
            if (const auto* l = dynamic_cast<const k3d::LightModifier*>(m.get()); l && l->registered()) items.push_back(l->item());
    return items;
}

}  // namespace wor
