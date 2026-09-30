#pragma once

#include "abi/ai_engine_interface.h"
#include "ai/curves.h"

namespace wor {
class Objects;
}

// The engine's ai::EngineInterface (the exe's ai::Engine, abi/ai_engine_interface.h): the AI
// function table (ai/function_table.h), the AI modifiers' instances and callbacks, and the
// stand-ins that resolve the gamecode's reflection references (curves and model objects by key).
namespace ai {

class Engine final : public EngineInterface {
public:
    explicit Engine(wor::Objects& objects);

    const AIFunctionTable* zd_FunctionTableGet() override;
    Model* zd_ModelGet(zd_MDF* aiModifier) override;
    void zd_CallbackAdd(zd_MDF* modifier, u32 id, zd_MDF* aiModifier, ModifierCallback callback) override;
    zd_MTH_tt_Curve* zd_CurveGet(u32 key) override;
    zd_OBJ* zd_ObjectGet(u32 key) override;
    zd_OBJ* zd_ObjectGetByName(const char* name) override;

private:
    wor::Objects& objects_;
    Curves curves_;
};

}  // namespace ai
