#pragma once

#include "Abi/ReflectionIdentifiable.h"

namespace LyN::AiNative {
class ClassRegistrator;
}

namespace reflx {

class IdentifiableServices final : public IdentifiableServicesInterface {
public:
    explicit IdentifiableServices(const LyN::AiNative::ClassRegistrator& classes) : classes_(classes) {}
    Node construct(u32 classHash) const override;
    std::vector<u8> write(const Node& value, u32 classHash, u32 kind, u8 mask) const override;
    void read(const std::vector<u8>& stream, Node& value, u8 mask) const override;

private:
    Node writeClass(const Node& value, u32 classHash, u32 kind, u8 mask) const;
    void readClass(const Node& source, Node& target, u8 mask) const;
    const LyN::AiNative::ClassRegistrator& classes_;
};

}  // namespace reflx
