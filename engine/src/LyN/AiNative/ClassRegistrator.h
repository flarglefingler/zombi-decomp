#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

#include "Abi/Reflection.h"

// The engine's class registry (the exe's reflx::ClassRegistrator), which the gamecode registers
// its classes with at start (Abi/Reflection.h) and the AI modifiers create instances through.
namespace LyN::AiNative {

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
