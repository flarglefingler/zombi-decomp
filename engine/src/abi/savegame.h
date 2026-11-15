#pragma once

#include <vector>
#include <string>

#include "gear/types.h"

// The file side of savegame::SaveInterface (exe global 0x1039A114). The DLL's save manager
// queues named-file jobs through this interface; the host owns the filesystem and STMF envelope.
namespace savegame {
class SaveInterface {
public:
    virtual bool zd_Write(const char* name, const u8* payload, u32 size, u32 version) = 0;
    virtual bool zd_Read(const char* name, std::vector<u8>& payload, u32 version) = 0;
    virtual bool zd_Exists(const char* name) const = 0;

    // Synchronous host helpers used by direct-start probes; gamecode queues operations below.
    virtual bool zd_Erase(const char* name) = 0;

    // 0xD112B8: asynchronous operations, polled by the DLL job at 0x101C0240.
    virtual bool zd_BeginWork() = 0;                                  // vt+0x14, 0xB98360
    virtual bool zd_CommitWork() = 0;                                 // vt+0x18, 0xB983F0
    virtual bool zd_SaveStart(const char* name, const std::vector<u8>& payload) = 0; // +0x20
    virtual bool zd_LoadStart(const char* name) = 0;                   // vt+0x28, 0xB985F0
    virtual bool zd_Enumerate() = 0;                                 // vt+0x30, 0xB98550
    virtual bool zd_Delete(const std::vector<std::string>& names) = 0; // vt+0x34, 0xB98480
    virtual bool zd_Reset() = 0;                                     // vt+0x3C, 0x6278E0
    virtual const std::vector<u8>& zd_ReadBuffer() const = 0;          // vt+0x44, 0xB97CD0
    virtual void zd_ReadBufferRelease() = 0;                         // vt+0x48, 0xB97F80
    virtual const std::vector<std::string>& zd_FileList() const = 0;   // vt+0x4C, 0xB97CB0
    virtual bool zd_Busy() const = 0;                                // vt+0x50, 0xB97D00
    virtual u32 zd_Result() const = 0;                               // vt+0x54, 0x76D850
    virtual void zd_Update() = 0;                                    // vt+0x58, 0xB97E70

protected:
    ~SaveInterface() = default;
};
}  // namespace savegame
