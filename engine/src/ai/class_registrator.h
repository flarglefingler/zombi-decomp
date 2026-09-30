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

    // The registered class of that name, null if none.
    reflx::zd_CreateFn find(std::string_view name) const;

private:
    std::unordered_map<u32, std::string> hashes_;
    std::unordered_map<std::string, reflx::zd_CreateFn> byName_;
};

}  // namespace ai
