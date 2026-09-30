#include "ai/engine.h"

#include "ai/function_table.h"
#include "core/log.h"
#include "obj/game_object.h"
#include "wor/objects.h"

namespace ai {

Engine::Engine(wor::Objects& objects) : objects_(objects), curves_(objects.library()) {}

const AIFunctionTable* Engine::zd_FunctionTableGet() { return &functionTable(); }

Model* Engine::zd_ModelGet(zd_MDF* aiModifier) {
    obj::Modifier* m = obj::Modifier::from(aiModifier);
    return m ? m->model() : nullptr;
}

void Engine::zd_CallbackAdd(zd_MDF* modifier, u32 id, zd_MDF* aiModifier, ModifierCallback callback) {
    if (modifier && aiModifier && callback)
        obj::Modifier::from(modifier)->callbackAdd(id, obj::Modifier::from(aiModifier), callback);
}

zd_MTH_tt_Curve* Engine::zd_CurveGet(u32 key) {
    return reinterpret_cast<zd_MTH_tt_Curve*>(const_cast<k3d::Curve*>(curves_.get(key)));
}

zd_OBJ* Engine::zd_ObjectGet(u32 key) { return key ? objects_.model(key) : nullptr; }

zd_OBJ* Engine::zd_ObjectGetByName(const char* name) {
    const u32 key = objects_.library().keyByName(name);
    if (!key) {
        LOG_WARN("no %s in the archives", name);
        return nullptr;
    }
    return objects_.model(key);
}

}  // namespace ai
