#pragma once

#include "abi/snl_interface.h"

// The engine's snl::Interface (abi/snl_interface.h; the exe's snl::Implementation, vtable
// 0xC8FFA4): the music's SNL modifier (snd/snl/modifier.h) behind the handle. A handle that isn't
// an SNL modifier does nothing (the original would read another modifier's memory).
namespace snd {

class SnlInterface final : public snl::Interface {
public:
    bool zd_Start(zd_MDF* snl, u32 name) override;                    // 0x6E5920
    void zd_Stop(zd_MDF* snl) override;                               // 0x6E5960
    i32 zd_StatusGet(zd_MDF* snl) override;                           // 0x6E58F0
    void zd_PosSet(zd_MDF* snl, const core::Vec3* position) override; // 0x6E5980
};

}  // namespace snd
