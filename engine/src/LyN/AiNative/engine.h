#pragma once

#include "Abi/ai_engine_interface.h"

namespace wor {
class Objects;
class WorldCallbacks;
}  // namespace wor

// The engine's ai::EngineInterface (the exe's ai::Engine, Abi/ai_engine_interface.h): the AI
// function table (AiNative/function_table.h), the AI modifiers' instances and callbacks, and the
// stand-ins that resolve the gamecode's reflection references (curves and model objects by key).
namespace ai {

class Engine final : public EngineInterface {
public:
    Engine(wor::Objects& objects, wor::WorldCallbacks& callbacks);

    const AIFunctionTable* functionTableGet() override;
    Model* modelGet(MDF* aiModifier) override;
    void callbackAdd(MDF* modifier, u32 id, MDF* aiModifier, ModifierCallback callback) override;
    void callbackRemove(MDF* modifier, u32 id, MDF* aiModifier, ModifierCallback callback) override;
    void worldCallbackAdd(MDF* aiModifier, u32 list, u32 event, ModifierCallback callback) override;
    void worldCallbacksRemove(MDF* aiModifier) override;
    const char* versionGet() override { return "----"; }  // 0x6DAB80: PTR_DAT_00D32904 -> 0xC77D54
    bool applicationActive() override;  // 0x6DB3B0 -> 0x462E70
    bool specialDoorReady(i32) override { return true; }  // 0xB84780: AL = 1 on PC
    MathCurve* curveGet(u32 key) override;
    OBJ* objectGet(u32 key) override;
    OBJ* objectGetByName(const char* name) override;
    const char* modelClassNameGet(MDF* aiModifier) override;
    OBJ* levelObjectGet(u32 key) override;
    OBJ* kitObjectGet(u32 key) override;
    OBJ* scrObjectGet(u32 word) override;
    u32 scrObjectWordGet(OBJ* object) override;
    bool modelValuesRead(MDF* aiModifier, ModelValuesFn read, void* context) override;

private:
    wor::Objects& objects_;
    wor::WorldCallbacks& callbacks_;
};

}  // namespace ai
