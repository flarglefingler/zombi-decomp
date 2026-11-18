#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"

// SaveGame: the file side of savegame::SaveInterface (exe global 0x1039A114). The DLL's save manager
// queues named-file jobs through this interface; the host owns the filesystem and STMF envelope.
// The synchronous file calls come first; then the original's asynchronous operations (vtable
// 0xD112B8, polled by the DLL job at 0x101C0240), each with its slot and exe address.
// Specified by docs/conventions.md (the engine / gamecode boundary) and docs/engine.md.
namespace savegame {

class SaveInterface {
public:
    virtual bool write(const char* name, const u8* payload, u32 size, u32 version) = 0;
    virtual bool read(const char* name, std::vector<u8>& payload, u32 version) = 0;
    virtual bool exists(const char* name) const = 0;

    // Synchronous host helpers used by direct-start probes; gamecode queues operations below.
    virtual bool erase(const char* name) = 0;

    // 0xD112B8: asynchronous operations, polled by the DLL job at 0x101C0240.
    virtual bool beginWork() = 0;                                  // vt+0x14, 0xB98360
    virtual bool commitWork() = 0;                                 // vt+0x18, 0xB983F0
    virtual bool saveStart(const char* name, const std::vector<u8>& payload) = 0; // +0x20
    virtual bool loadStart(const char* name) = 0;                   // vt+0x28, 0xB985F0
    virtual bool enumerate() = 0;                                 // vt+0x30, 0xB98550
    virtual bool deleteFiles(const std::vector<std::string>& names) = 0; // vt+0x34, 0xB98480
    virtual bool reset() = 0;                                     // vt+0x3C, 0x6278E0
    virtual const std::vector<u8>& readBuffer() const = 0;          // vt+0x44, 0xB97CD0
    virtual void readBufferRelease() = 0;                         // vt+0x48, 0xB97F80
    virtual const std::vector<std::string>& fileList() const = 0;   // vt+0x4C, 0xB97CB0
    virtual bool busy() const = 0;                                // vt+0x50, 0xB97D00
    virtual u32 result() const = 0;                               // vt+0x54, 0x76D850
    virtual void update() = 0;                                    // vt+0x58, 0xB97E70

protected:
    ~SaveInterface() = default;
};
}  // namespace savegame
