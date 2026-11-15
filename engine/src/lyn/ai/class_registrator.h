#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

#include "abi/reflx.h"

// The engine's class registry (the exe's reflx::ClassRegistrator), which the gamecode registers
// its classes with at start (abi/reflx.h) and the AI modifiers create instances through.
namespace ai {

class ClassRegistrator final : public reflx::ClassRegistratorInterface {
public:
    bool zd_ClassIsRegistered(u32 hash) override { return hashes_.count(hash) != 0; }
    void zd_ClassRegister(u32 hash, const char* name, reflx::zd_CreateFn create) override;

    // The method table (docs/gameplay/flow/scripts.md 2): each class's methods by their name's hash
    void zd_MethodRegister(u32 classHash, const reflx::zd_Method* method) override;
    const reflx::zd_Method* zd_MethodGet(u32 classHash, u32 methodHash) override;
    void zd_EventTriggerRegister(reflx::zd_EventTriggerFn run) override { eventTrigger_ = run; }
    void zd_TriggerStockRegister(reflx::zd_TriggerStockFn create) override { triggerStock_ = create; }
    std::unique_ptr<reflx::zd_TriggerStock> triggerStock(const reflx::zd_Resource& resource) const {
        return triggerStock_ ? triggerStock_(resource) : nullptr;
    }

    void zd_EventDialogueRegister(reflx::zd_EventDialogueFn run) override { eventDialogue_ = run; }
    void zd_RecordRegister(const reflx::zd_RecordDescriptor& record) override;
    const reflx::zd_RecordDescriptor* record(u32 hash) const;
    i32 eventTriggerRun(const u8* stock, u64 size, zd_OBJ* owner) const {
        return eventTrigger_ ? eventTrigger_(stock, size, owner) : -2;
    }

    i32 eventDialogueRun(const u8* stock, u64 size, zd_OBJ* owner, u32 lineKey, f32 cueDuration) const {
        return eventDialogue_ ? eventDialogue_(stock, size, owner, lineKey, cueDuration) : -2;
    }

    const reflx::zd_Method* method(u32 classHash, u32 methodHash) const;

    // (tools) every registered method, by class hash then name hash
    const std::unordered_map<u32, std::unordered_map<u32, const reflx::zd_Method*>>& methods() const {
        return methods_;
    }

    // (tools) every registered class, by name hash
    const std::unordered_map<u32, std::string>& classNames() const { return hashes_; }

    // The name a class registered under, null for a hash none did
    const std::string* className(u32 hash) const {
        const auto it = hashes_.find(hash);
        return it == hashes_.end() ? nullptr : &it->second;
    }

    // The registered class of that name, null if none.
    reflx::zd_CreateFn find(std::string_view name) const;

private:
    std::unordered_map<u32, std::string> hashes_;
    std::unordered_map<std::string, reflx::zd_CreateFn> byName_;
    std::unordered_map<u32, std::unordered_map<u32, const reflx::zd_Method*>> methods_;
    reflx::zd_TriggerStockFn triggerStock_ = nullptr;
    reflx::zd_EventTriggerFn eventTrigger_ = nullptr;
    reflx::zd_EventDialogueFn eventDialogue_ = nullptr;
    std::unordered_map<u32, reflx::zd_RecordDescriptor> records_;
};

}  // namespace ai
