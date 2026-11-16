#pragma once

#include <string>
#include <unordered_map>

#include "Abi/Library.h"

// The engine's interface registry (Abi/Library.h): the interfaces an AI library can ask for by
// name when it starts ("ai::EngineInterface", "physics::Interface",
// "reflx::ClassRegistratorInterface").
namespace LyN::AiNative {

class InterfaceRegistryImplementation final : public InterfaceRegistry {
public:
    void add(const std::string& name, void* iface) { interfaces_[name] = iface; }
    void* interfaceGet(const char* name) override;

private:
    std::unordered_map<std::string, void*> interfaces_;
};

}  // namespace LyN::AiNative
