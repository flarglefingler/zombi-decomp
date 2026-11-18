#pragma once

#include <span>

#include "Abi/ReflectionIdentifiable.h"
#include "Abi/ReflectionValue.h"

// IdentifiableServices (header): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   IdentifiableServices.h             (no class of its own)
//   NodeStream.h                       (no class of its own)

namespace LyN::Reflection {}  // namespace LyN::Reflection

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

namespace LyN::Reflection {

// 0x701550 / 0x700BF0 (leaves), 0xBB3790 / 0xBB1A70 (containers).
std::vector<u8> streamWrite(const ::reflx::Node& root);
::reflx::Node streamRead(std::span<const u8> data);

}  // namespace LyN::Reflection
