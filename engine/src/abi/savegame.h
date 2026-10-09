#pragma once

#include <vector>

#include "core/types.h"

// The file side of savegame::SaveInterface (exe global 0x1039A114). The DLL's save manager
// queues named-file jobs through this interface; the host owns the filesystem and STMF envelope.
namespace savegame {
class SaveInterface {
public:
    virtual bool zd_Write(const char* name, const u8* payload, u32 size, u32 version) = 0;
    virtual bool zd_Read(const char* name, std::vector<u8>& payload, u32 version) = 0;
    virtual bool zd_Exists(const char* name) const = 0;
    virtual bool zd_Busy() const = 0;

protected:
    ~SaveInterface() = default;
};
}  // namespace savegame
