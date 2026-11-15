#pragma once

#include "gear/types.h"

// loading::Interface: the exe's level state loader as the gamecode sees it, the interface the DLL
// asks the registry for under that name (its global 0x1039A0E4; the exe registers it at 0x609490,
// vtable 0xC8FF3C). The loading manager (rabbids::LoadingManager, docs/gameplay/flow/streaming.md)
// drives it: a request names the state's key and the session's kits, the loader loads them keeping
// the current worlds, waits for the permission to commit, commits, and its status says where it
// is. Slots are the original's; zd_ names because the methods' own aren't known.
namespace loading {

// The loader's status (vt+0x18, 0x60F340)
enum zd_Status : i32 {
    kIdle = 0,       // no load (+0x4034 clear)
    kLoading = 1,    // reading or creating
    kLoaded = 2,     // loaded, waiting for the permission to commit (vt+0xC)
    kCommitting = 3,
    kCommitted = 4,
};

class Interface {
public:
    // vt+0xC (0x6E4200): the loaded state may commit (+0x407C = 1)
    virtual void zd_CommitAllow() = 0;

    // vt+0x10 (0x6E42D0 -> 0x610F30(keys, count, 1, 1)): loads the states and worlds of `keys` (the
    // state first, then the kits; 0x101B2040 builds the list), keeping the current worlds
    virtual void zd_Request(const u32* keys, u32 count) = 0;

    // vt+0x14 (0x6E41D0): the load cancelled (0x60E7A0 with false, 0x60E7D0 with true)
    virtual void zd_Cancel(bool force) = 0;

    // vt+0x18 (0x6E42B0 -> 0x60F340)
    virtual zd_Status zd_StatusGet() = 0;

    // vt+0x1C (0x6E4290): how many states are loaded (+0x4070)
    virtual u32 zd_StateCountGet() = 0;

    // vt+0x20 (0x6E4220): the loaded state `index` (+0x406C), the null key past the end
    virtual u32 zd_StateGet(u32 index) = 0;

protected:
    ~Interface() = default;
};

}  // namespace loading
