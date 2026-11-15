#include "ai/engine.h"

#include "ai/function_table.h"
#include "ai/modifier.h"
#include "ai/reflection_files.h"
#include "gear/log.h"
#include "io/input.h"
#include "obj/game_object.h"
#include "wor/objects.h"
#include "wor/world_callbacks.h"

namespace ai {

Engine::Engine(wor::Objects& objects, wor::WorldCallbacks& callbacks)
    : objects_(objects), callbacks_(callbacks) {}

const AIFunctionTable* Engine::zd_FunctionTableGet() { return &functionTable(); }

Model* Engine::zd_ModelGet(zd_MDF* aiModifier) {
    if (!objects_.modifierHandleLive(aiModifier)) return nullptr;
    obj::Modifier* m = obj::Modifier::from(aiModifier);
    return m ? m->model() : nullptr;
}

void Engine::zd_CallbackAdd(zd_MDF* modifier, u32 id, zd_MDF* aiModifier, ModifierCallback callback) {
    if (modifier && aiModifier && callback)
        obj::Modifier::from(modifier)->callbackAdd(id, obj::Modifier::from(aiModifier), callback);
}

void Engine::zd_CallbackRemove(zd_MDF* modifier, u32 id, zd_MDF* aiModifier, ModifierCallback callback) {
    if (objects_.modifierHandleLive(modifier))
        obj::Modifier::from(modifier)->callbackRemove(id, obj::Modifier::from(aiModifier), callback);
}

void Engine::zd_WorldCallbackAdd(zd_MDF* aiModifier, u32 list, u32 event, ModifierCallback callback) {
    // 0x6DA230 -> 0x60C860 on the world
    callbacks_.add(obj::Modifier::from(aiModifier), list, event, callback);
}

void Engine::zd_WorldCallbacksRemove(zd_MDF* aiModifier) {
    // 0x6DB900 -> 0x6059A0 on the world
    if (aiModifier) callbacks_.remove(obj::Modifier::from(aiModifier));
}

bool Engine::zd_ApplicationActive() {
    // [I] The host's window focus (io::Input::windowActive, the platform's) for the exe's three
    // conditions (docs/deviations.md T124)
    return io::current().windowActive;
}

zd_MTH_tt_Curve* Engine::zd_CurveGet(u32 key) {
    // the world's cache, which the SCR's curve natives share
    return reinterpret_cast<zd_MTH_tt_Curve*>(objects_.curves().getMutable(key));
}

zd_OBJ* Engine::zd_ObjectGet(u32 key) {
    // The exe's vt+0x18 (0x6DAB30) is the loader's lookup (loa::Interface vt+0x28): an object the
    // level state's load made, else none; the model stands in for the object (T9)
    return key && objects_.loaderHolds(key) ? objects_.model(key) : nullptr;
}

zd_OBJ* Engine::zd_LevelObjectGet(u32 key) { return key ? objects_.levelObject(key) : nullptr; }

zd_OBJ* Engine::zd_KitObjectGet(u32 key) { return key ? objects_.kitObject(key) : nullptr; }

zd_OBJ* Engine::zd_ScrObjectGet(u32 word) { return objects_.scrObject(word); }

u32 Engine::zd_ScrObjectWordGet(zd_OBJ* object) {
    return objects_.scrObjectWord(obj::GameObject::from(object));
}

bool Engine::zd_ModelValuesRead(zd_MDF* aiModifier, ModelValuesFn read, void* context) {
    const auto* m = aiModifier ? dynamic_cast<const Modifier*>(obj::Modifier::from(aiModifier)) : nullptr;
    if (!m || !read || m->component().className.empty()) return false;
    try {
        const ReflectionFiles files(objects_.library(), m->component().reflxKey, m->component().className);
        read(context, &files.instance(), files.defaults());
    } catch (const std::exception& e) {
        LOG_WARN("%s: %s", m->component().className.c_str(), e.what());
        return false;
    }
    return true;
}

const char* Engine::zd_ModelClassNameGet(zd_MDF* aiModifier) {
    const auto* m = aiModifier ? dynamic_cast<const Modifier*>(obj::Modifier::from(aiModifier)) : nullptr;
    return m ? m->component().className.c_str() : nullptr;
}

zd_OBJ* Engine::zd_ObjectGetByName(const char* name) {
    const u32 key = objects_.library().keyByName(name);
    if (!key) {
        LOG_WARN("no %s in the archives", name);
        return nullptr;
    }
    return objects_.model(key);
}

}  // namespace ai
