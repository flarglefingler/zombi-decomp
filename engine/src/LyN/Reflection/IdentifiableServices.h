#pragma once

#include "Abi/ReflectionIdentifiable.h"

namespace LyN::AiNative {
class ClassRegistrator;
}

namespace LyN::Reflection {

class IdentifiableServices final : public ::reflx::IdentifiableServicesInterface {
public:
    explicit IdentifiableServices(const LyN::AiNative::ClassRegistrator& classes) : classes_(classes) {}
    ::reflx::Node construct(u32 classHash) const override;
    std::vector<u8> write(const ::reflx::Node& value, u32 classHash, u32 kind, u8 mask) const override;
    void read(const std::vector<u8>& stream, ::reflx::Node& value, u8 mask) const override;

private:
    ::reflx::Node writeClass(const ::reflx::Node& value, u32 classHash, u32 kind, u8 mask) const;
    void readClass(const ::reflx::Node& source, ::reflx::Node& target, u8 mask) const;
    const LyN::AiNative::ClassRegistrator& classes_;
};

}  // namespace LyN::Reflection
