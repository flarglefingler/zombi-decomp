#pragma once

#include "Abi/AiEngineInterface.h"

namespace LyN::World {
class Objects;
class WorldCallbacks;
}  // namespace LyN::World

// The engine's ai::EngineInterface (the exe's ai::Engine, Abi/AiEngineInterface.h): the AI
// function table (AiNative/function_table.h), the AI modifiers' instances and callbacks, and the
// stand-ins that resolve the gamecode's reflection references (curves and model objects by key).
namespace LyN::AiNative {

class Engine final : public ::ai::EngineInterface {
public:
    Engine(LyN::World::Objects& objects, LyN::World::WorldCallbacks& callbacks);

    const ::ai::AIFunctionTable* functionTableGet() override;
    ::ai::Model* modelGet(MDF* aiModifier) override;
    void callbackAdd(MDF* modifier, u32 id, MDF* aiModifier, ::ai::ModifierCallback callback) override;
    void callbackRemove(MDF* modifier, u32 id, MDF* aiModifier, ::ai::ModifierCallback callback) override;
    void worldCallbackAdd(MDF* aiModifier, u32 list, u32 event, ::ai::ModifierCallback callback) override;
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
    LyN::World::Objects& objects_;
    LyN::World::WorldCallbacks& callbacks_;
};

}  // namespace LyN::AiNative
