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
    // The named file erased (the save manager's erase state 0xC, 0x101BEAE0's jobs; [I] the exe's
    // job interface isn't mirrored, docs/deviations.md T129); true when it's gone
    virtual bool zd_Erase(const char* name) = 0;
    virtual bool zd_Busy() const = 0;

protected:
    ~SaveInterface() = default;
};
}  // namespace savegame
