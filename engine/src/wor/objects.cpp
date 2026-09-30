#include "wor/objects.h"

#include <algorithm>

#include "act/modifier.h"
#include "ai/modifier.h"
#include "core/log.h"
#include "dyn/modifier.h"
#include "obj/modifier_header.h"
#include "obj/object.h"
#include "skl/modifier.h"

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
    // Its components, in the file's order (zd_OBJ_Load 0x6E9850 loads each with its class's
    // loader). A component that can't be read is logged and kept empty, so the list stays whole.
    for (const res::Ref& ref : file.refs) {
        auto failed = [&](const std::exception& e) {
            LOG_WARN("%s: component %s: %s", library_.nameOf(key).c_str(), library_.nameOf(ref.key).c_str(), e.what());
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
            case act::kComponent: o->modifierAdd(std::make_unique<act::Modifier>(ref.key, key)); break;
            default: o->modifierAdd(std::make_unique<obj::Modifier>(ref.role, ref.key, key)); break;
        }
        o->modifiers().back()->setId(modifierId(library_, ref.key));
    }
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

obj::GameObject* Objects::load(u32 key) {
    std::unique_ptr<obj::GameObject> read;
    try {
        read = this->read(key, true);
    } catch (const std::exception& e) {
        LOG_WARN("object %08X (%s): %s", key, library_.nameOf(key).c_str(), e.what());
        return nullptr;
    }
    obj::GameObject* o = add(std::move(read));
    for (const auto& m : o->modifiers()) m->enterWorld();
    for (const auto& m : o->modifiers()) m->init();
    return o;
}

obj::GameObject* Objects::add(std::unique_ptr<obj::GameObject> o) {
    objects_.push_back(std::move(o));
    return objects_.back().get();
}

void Objects::pass(f32 dt) {
    std::vector<obj::GameObject*> order;
    for (const auto& o : objects_) order.push_back(o.get());
    std::stable_sort(order.begin(), order.end(),
                     [](const obj::GameObject* a, const obj::GameObject* b) { return a->applyRank < b->applyRank; });
    for (obj::GameObject* o : order) o->apply(dt);
}

void Objects::endFrame() {
    for (const auto& o : objects_)
        for (const auto& m : o->modifiers()) m->frameEnd();
}

}  // namespace wor
