#pragma once

#include "Abi/SnlInterface.h"

// The engine's snl::Interface (Abi/SnlInterface.h; the exe's snl::Implementation, vtable
// 0xC8FFA4): the music's SNL modifier (Sound/Snl/SnlModifier.h) behind the handle. A handle that isn't
// an SNL modifier does nothing (the original would read another modifier's memory).
namespace LyN::Sound {

class SnlInterface final : public snl::Interface {
public:
    bool start(MDF* snl, u32 name) override;                    // 0x6E5920
    void stop(MDF* snl) override;                               // 0x6E5960
    i32 statusGet(MDF* snl) override;                           // 0x6E58F0
    void posSet(MDF* snl, const Gear::Vec3* position) override; // 0x6E5980
};

}  // namespace LyN::Sound
