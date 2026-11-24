#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

#include "Abi/AiEngineInterface.h"
#include "Abi/Reflection.h"

// Engine (header): the two interfaces the engine hands the gamecode besides the function table.
//   ClassRegistrator   the class registry (the exe's reflx::ClassRegistrator): the gamecode registers its classes,
//                      methods, records and the script event runners with it at start
//   Engine             the exe's ai::Engine (ai::EngineInterface): the function table, the AI modifiers' models and
//                      callbacks, and the lookups of curves and model objects by key
// docs/gameplay/flow/scripts.md 2 (the method table), docs/conventions.md (the engine/gamecode boundary).
// Was: ClassRegistrator.h (ClassRegistrator), Engine.h (Engine)

namespace LyN::AiNative {

// The engine's class registry (the exe's reflx::ClassRegistrator), which the gamecode registers
// its classes with at start (Abi/Reflection.h) and the AI modifiers create instances through.
class ClassRegistrator final : public reflx::ClassRegistratorInterface {
public:
    bool classIsRegistered(u32 hash) override { return hashes_.count(hash) != 0; }
    void classRegister(u32 hash, const char* name, reflx::CreateFn create) override;

    // The method table (docs/gameplay/flow/scripts.md 2): each class's methods by their name's hash
    void methodRegister(u32 classHash, const reflx::Method* method) override;
    const reflx::Method* methodGet(u32 classHash, u32 methodHash) override;
    void eventTriggerRegister(reflx::EventTriggerFn run) override { eventTrigger_ = run; }
    void triggerStockRegister(reflx::TriggerStockFn create) override { triggerStock_ = create; }
    std::unique_ptr<reflx::TriggerStock> triggerStock(const reflx::Resource& resource) const {
        return triggerStock_ ? triggerStock_(resource) : nullptr;
    }

    void eventDialogueRegister(reflx::EventDialogueFn run) override { eventDialogue_ = run; }
    void recordRegister(const reflx::RecordDescriptor& record) override;
    const reflx::RecordDescriptor* record(u32 hash) const;
    i32 eventTriggerRun(const u8* stock, u64 size, OBJ* owner) const {
        return eventTrigger_ ? eventTrigger_(stock, size, owner) : -2;
    }

    i32 eventDialogueRun(const u8* stock, u64 size, OBJ* owner, u32 lineKey, f32 cueDuration) const {
        return eventDialogue_ ? eventDialogue_(stock, size, owner, lineKey, cueDuration) : -2;
    }

    const reflx::Method* method(u32 classHash, u32 methodHash) const;

    // (tools) every registered method, by class hash then name hash
    const std::unordered_map<u32, std::unordered_map<u32, const reflx::Method*>>& methods() const { return methods_; }

    // (tools) every registered class, by name hash
    const std::unordered_map<u32, std::string>& classNames() const { return hashes_; }

    // The name a class registered under, null for a hash none did
    const std::string* className(u32 hash) const {
        const auto it = hashes_.find(hash);
        return it == hashes_.end() ? nullptr : &it->second;
    }

    // The registered class of that name, null if none.
    reflx::CreateFn find(std::string_view name) const;

private:
    std::unordered_map<u32, std::string> hashes_;
    std::unordered_map<std::string, reflx::CreateFn> byName_;
    std::unordered_map<u32, std::unordered_map<u32, const reflx::Method*>> methods_;
    reflx::TriggerStockFn triggerStock_ = nullptr;
    reflx::EventTriggerFn eventTrigger_ = nullptr;
    reflx::EventDialogueFn eventDialogue_ = nullptr;
    std::unordered_map<u32, reflx::RecordDescriptor> records_;
};

}  // namespace LyN::AiNative

namespace LyN::World {
class Objects;
class WorldCallbacks;
}  // namespace LyN::World

// The engine's ai::EngineInterface (the exe's ai::Engine, Abi/AiEngineInterface.h): the AI
// function table (AiNative/LibraryLoading.h), the AI modifiers' instances and callbacks, and the
// stand-ins that resolve the gamecode's reflection references (curves and model objects by key).
namespace LyN::AiNative {

class Engine final : public ::ai::EngineInterface {
public:
    Engine(LyN::World::Objects& objects, LyN::World::WorldCallbacks& callbacks);

    // The exe reads AIFunctionsMapping.txt from its install folder at start (0x61E5F0 -> 0x6DAFD0 -> 0x6DB3D0) and
    // fills its function table by the names in it. The gamecode here is compiled against the table's own layout
    // (Abi/AiFunctionTable.h), so the file is only a check: each member's index against the file's. A name whose
    // index differs logs [AI]WAR9006 and the compiled table stays in use; no file (a copy of the Data folder alone
    // has none) is silent. Returns the number of names that differ.
    static size_t verifyFunctionsMapping(const std::string& path);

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
    void visualShReset(OBJ* object) override;  // [I] T360
    bool modelValuesRead(MDF* aiModifier, ModelValuesFn read, void* context) override;

private:
    LyN::World::Objects& objects_;
    LyN::World::WorldCallbacks& callbacks_;
};

}  // namespace LyN::AiNative
