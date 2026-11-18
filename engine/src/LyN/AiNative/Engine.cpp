#include "AiNative/Engine.h"

#include "AiNative/LibraryLoading.h"
#include "AiNative/AiNativeModifier.h"
#include "AiNative/UniverseConfig.h"
#include "Gear/Logging/Log.h"
#include "Input/Input.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "World/World.h"

// Engine (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Engine.cpp                         (no class of its own)
//   ClassRegistrator.cpp               (no class of its own)

namespace LyN::AiNative {

Engine::Engine(LyN::World::Objects& objects, LyN::World::WorldCallbacks& callbacks)
    : objects_(objects), callbacks_(callbacks) {}

const ::ai::AIFunctionTable* Engine::functionTableGet() { return &functionTable(); }

::ai::Model* Engine::modelGet(MDF* aiModifier) {
    if (!objects_.modifierHandleLive(aiModifier)) return nullptr;
    LyN::Objects::Modifier* m = LyN::Objects::Modifier::from(aiModifier);
    return m ? m->model() : nullptr;
}

void Engine::callbackAdd(MDF* modifier, u32 id, MDF* aiModifier, ::ai::ModifierCallback callback) {
    if (modifier && aiModifier && callback)
        LyN::Objects::Modifier::from(modifier)->callbackAdd(id, LyN::Objects::Modifier::from(aiModifier), callback);
}

void Engine::callbackRemove(MDF* modifier, u32 id, MDF* aiModifier, ::ai::ModifierCallback callback) {
    if (objects_.modifierHandleLive(modifier))
        LyN::Objects::Modifier::from(modifier)->callbackRemove(id, LyN::Objects::Modifier::from(aiModifier), callback);
}

void Engine::worldCallbackAdd(MDF* aiModifier, u32 list, u32 event, ::ai::ModifierCallback callback) {
    // 0x6DA230 -> 0x60C860 on the world
    callbacks_.add(LyN::Objects::Modifier::from(aiModifier), list, event, callback);
}

void Engine::worldCallbacksRemove(MDF* aiModifier) {
    // 0x6DB900 -> 0x6059A0 on the world
    if (aiModifier) callbacks_.remove(LyN::Objects::Modifier::from(aiModifier));
}

bool Engine::applicationActive() {
    // [I] The host's window focus (io::Input::windowActive, the platform's) for the exe's three
    // conditions (docs/deviations.md T124)
    return LyN::Input::current().windowActive;
}

MathCurve* Engine::curveGet(u32 key) {
    // the world's cache, which the SCR's curve natives share
    return reinterpret_cast<MathCurve*>(objects_.curves().getMutable(key));
}

OBJ* Engine::objectGet(u32 key) {
    // The exe's vt+0x18 (0x6DAB30) is the loader's lookup (loa::Interface vt+0x28): an object the
    // level state's load made, else none; the model stands in for the object (T9)
    return key && objects_.loaderHolds(key) ? objects_.model(key) : nullptr;
}

OBJ* Engine::levelObjectGet(u32 key) { return key ? objects_.levelObject(key) : nullptr; }

OBJ* Engine::kitObjectGet(u32 key) { return key ? objects_.kitObject(key) : nullptr; }

OBJ* Engine::scrObjectGet(u32 word) { return objects_.scrObject(word); }

u32 Engine::scrObjectWordGet(OBJ* object) { return objects_.scrObjectWord(LyN::Objects::GameObject::from(object)); }

bool Engine::modelValuesRead(MDF* aiModifier, ModelValuesFn read, void* context) {
    const auto* m = aiModifier ? dynamic_cast<const Modifier*>(LyN::Objects::Modifier::from(aiModifier)) : nullptr;
    if (!m || !read || m->component().className.empty()) return false;
    try {
        const ReflectionFiles files(objects_.library(), m->component().reflxKey, m->component().className);
        read(context, &files.instance(), files.defaults());
    } catch (const std::exception& e) {
        Gear::logCoded("AI", Gear::Severity::Warning, 9001, "class instance %s: %s", m->component().className.c_str(),
                       e.what());
        return false;
    }

    return true;
}

const char* Engine::modelClassNameGet(MDF* aiModifier) {
    const auto* m = aiModifier ? dynamic_cast<const Modifier*>(LyN::Objects::Modifier::from(aiModifier)) : nullptr;
    return m ? m->component().className.c_str() : nullptr;
}

OBJ* Engine::objectGetByName(const char* name) {
    const u32 key = objects_.library().keyByName(name);
    if (!key) {
        Gear::logCoded("AI", Gear::Severity::Warning, 9002, "no %s in the archives", name);
        return nullptr;
    }

    return objects_.model(key);
}

void ClassRegistrator::recordRegister(const reflx::RecordDescriptor& record) {
    records_.insert_or_assign(record.hash, record);
}

const reflx::RecordDescriptor* ClassRegistrator::record(u32 hash) const {
    const auto found = records_.find(hash);
    return found == records_.end() ? nullptr : &found->second;
}

void ClassRegistrator::classRegister(u32 hash, const char* name, reflx::CreateFn create) {
    hashes_[hash] = name;
    byName_[name] = create;
}

void ClassRegistrator::methodRegister(u32 classHash, const reflx::Method* method) {
    // vt+0x28: the record kept under the class (a second record of the same hash replaces the first)
    if (method) methods_[classHash][method->hash] = method;
}

const reflx::Method* ClassRegistrator::methodGet(u32 classHash, u32 methodHash) {
    // vt+0x48
    return method(classHash, methodHash);
}

const reflx::Method* ClassRegistrator::method(u32 classHash, u32 methodHash) const {
    const auto c = methods_.find(classHash);
    if (c == methods_.end()) return nullptr;
    const auto m = c->second.find(methodHash);
    return m == c->second.end() ? nullptr : m->second;
}

reflx::CreateFn ClassRegistrator::find(std::string_view name) const {
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? nullptr : it->second;
}

}  // namespace LyN::AiNative
