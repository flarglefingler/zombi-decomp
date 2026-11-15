#pragma once

#include "abi/ai_engine_interface.h"

namespace wor {
class Objects;
class WorldCallbacks;
}  // namespace wor

// The engine's ai::EngineInterface (the exe's ai::Engine, abi/ai_engine_interface.h): the AI
// function table (ai/function_table.h), the AI modifiers' instances and callbacks, and the
// stand-ins that resolve the gamecode's reflection references (curves and model objects by key).
namespace ai {

class Engine final : public EngineInterface {
public:
    Engine(wor::Objects& objects, wor::WorldCallbacks& callbacks);

    const AIFunctionTable* zd_FunctionTableGet() override;
    Model* zd_ModelGet(zd_MDF* aiModifier) override;
    void zd_CallbackAdd(zd_MDF* modifier, u32 id, zd_MDF* aiModifier, ModifierCallback callback) override;
    void zd_CallbackRemove(zd_MDF* modifier, u32 id, zd_MDF* aiModifier, ModifierCallback callback) override;
    void zd_WorldCallbackAdd(zd_MDF* aiModifier, u32 list, u32 event, ModifierCallback callback) override;
    void zd_WorldCallbacksRemove(zd_MDF* aiModifier) override;
    const char* zd_VersionGet() override { return "----"; }  // 0x6DAB80: PTR_DAT_00D32904 -> 0xC77D54
    bool zd_ApplicationActive() override;  // 0x6DB3B0 -> 0x462E70
    bool zd_SpecialDoorReady(i32) override { return true; }  // 0xB84780: AL = 1 on PC
    zd_MTH_tt_Curve* zd_CurveGet(u32 key) override;
    zd_OBJ* zd_ObjectGet(u32 key) override;
    zd_OBJ* zd_ObjectGetByName(const char* name) override;
    const char* zd_ModelClassNameGet(zd_MDF* aiModifier) override;
    zd_OBJ* zd_LevelObjectGet(u32 key) override;
    zd_OBJ* zd_KitObjectGet(u32 key) override;
    zd_OBJ* zd_ScrObjectGet(u32 word) override;
    u32 zd_ScrObjectWordGet(zd_OBJ* object) override;
    bool zd_ModelValuesRead(zd_MDF* aiModifier, ModelValuesFn read, void* context) override;

private:
    wor::Objects& objects_;
    wor::WorldCallbacks& callbacks_;
};

}  // namespace ai
