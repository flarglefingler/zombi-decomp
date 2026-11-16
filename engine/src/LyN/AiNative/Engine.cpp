#include "AiNative/Engine.h"

#include "AiNative/function_table.h"
#include "AiNative/AiNativeModifier.h"
#include "AiNative/reflection_files.h"
#include "Gear/Logging/Log.h"
#include "Input/Input.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "World/WorldCallbacks.h"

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

}  // namespace LyN::AiNative
