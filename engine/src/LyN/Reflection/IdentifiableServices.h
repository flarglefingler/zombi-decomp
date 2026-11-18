#pragma once

#include <span>

#include "Abi/ReflectionIdentifiable.h"
#include "Abi/ReflectionValue.h"

// The engine's IdentifiableServices (0xBB1080, vtable 0xD14E6C): the reflection service the gamecode's save and
// settings classes go through. It builds a default node tree for a registered record (construct), writes a node
// tree out as the reflection stream restricted to the fields a mask selects (write), and reads such a stream
// back into an existing tree, skipping unknown classes and fields (read). streamWrite / streamRead are
// the node tree's byte format (the leaves 0x701550 / 0x700BF0, the containers 0xBB3790 / 0xBB1A70).
// Was: IdentifiableServices.h/.cpp (the service), NodeStream.h/.cpp (the node tree's byte stream).
// Specified by docs/formats/reflection.md (the KUHC stream) and docs/player.md (the save records).

namespace LyN::Reflection {

// 0x701550 / 0x700BF0 (leaves), 0xBB3790 / 0xBB1A70 (containers).
std::vector<u8> streamWrite(const ::reflx::Node& root);
::reflx::Node streamRead(std::span<const u8> data);

}  // namespace LyN::Reflection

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
