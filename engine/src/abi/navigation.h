#pragma once

#include "gear/math.h"
#include "gear/types.h"

// navigation::Interface: LyN's navigation over the Pilot middleware, as the DLL asks the registry
// for it under that name (global 0x1039A0BC, rabbids_Library_start 0x1000C584; the exe's object
// navigation::Implementation, constructor 0xB99A30, vtable 0xD1242C). Only what the gamecode calls
// is here (docs/gameplay/zombies.md 6.1): path objects, which compute a path synchronously and
// hand out its points, and the navlinks the Crossable_Gen objects add. Research:
// docs/formats/nav.md. zd_ names: the methods' own aren't known.
namespace navigation {

// A cost entry of a request (16 bytes): kind 0 a link state (id, the state bits, the cost), 1 an
// area, 2 a triangle to avoid (0xBD3620).
struct zd_PathFilterEntry {
    u32 kind = 0;
    u32 id = 0xFFFFFFFF;
    u16 state = 0;
    f32 cost = 0;
};

// A path request (0x58 bytes in the DLL, constructor 0x10093AF0, vtable 0x10324758). The exe turns
// it into Pilot's (0xBC4D90): both ends searched for along −up, `radius` how far off the navmesh an
// end may be, `layer` the navmesh layer (0, "ZombieBasic", for the zombies), `partial` a path to the
// nearest reached triangle when there's none.
class zd_PathRequest {
public:
    virtual ~zd_PathRequest() = default;

    // vt+4: whether the exe builds a cost filter from the entries (0xBC4060). The DLL's returns
    // false (0x1000B910), so its entries are never applied (docs/known-bugs.md #44).
    virtual bool zd_CostFilterWanted() const { return false; }

    core::Vec3 start;                 // +4
    core::Vec3 startUp{0, 0, 1};      // +0x10
    core::Vec3 dest;                  // +0x1C
    core::Vec3 destUp{0, 0, 1};       // +0x28
    f32 radius = 5.0f;                // +0x34
    u32 surface = 1;                  // +0x38
    u8 areaMask = 0xFF;               // +0x3C
    u8 layer = 0;                     // +0x3D
    u8 partial = 1;                   // +0x3E
    i32 linkTypeHigh = 0;             // +0x40
    u32 linkTypeLow = 0xFFFFFFFF;     // +0x44: the navlink types the path may use
    u16 linkState = 0;                // +0x48: the state bits a link must have (its high half)
    const zd_PathFilterEntry* filter = nullptr;  // +0x50
    u32 filterCount = 0;                         // +0x54
};

// A path point as the DLL keeps it (0x38 bytes, filled by 0xBC40E0).
struct zd_PathPoint {
    core::Vec3 pos;                 // +0
    core::Vec3 up{0, 0, 1};         // +0xC: (0, 0, 1) through a moving navmesh's frame
    u32 kind = 1;                   // +0x18: the navmesh's kind
    u32 isLink = 0;                 // +0x1C: the point starts a navlink
    u32 linkTypeHigh = 0;           // +0x20: the link's type's high half (0 for every link)
    u32 unknown24 = 0;              // +0x24 (not written)
    u64 linkClientId = ~u64(0);     // +0x28: the navlink's client id (a Crossable_Gen's)
    u32 index = 0;                  // +0x30: set by the getters
    u8 noActor = 1;                 // +0x34: the navmesh rides no actor
};

// A projection request (0x24 bytes, 0x100A6BC0).
struct zd_ProjectionRequest {
    core::Vec3 pos;             // +0
    core::Vec3 up{0, 0, 1};     // +0xC
    i32 surface = 1;            // +0x18 (callers set −1)
    u8 areaMask = 0xFF;         // +0x1C
    u8 layer = 0;               // +0x1D
    f32 radius = 5.0f;          // +0x20
};

// A navlink's descriptor (0x68 bytes; 0xB9A5F0 reads it, the .nav's LyN navlinks are the same
// record, 0x768C60).
struct zd_LinkDescriptor {
    u64 id = 0;           // +0: (owner << 32) | index, or a Crossable_Gen's client id
    u32 kind = 0;         // +8: 1 joins two segments (position2 used)
    u32 type = 1;         // +0xC
    u32 uniDirectional = 0;  // +0x10
    u8 layer = 0;         // +0x14
    struct Extremity {
        u32 surfaceType = 1;  // +0
        core::Vec3 position;  // +4
        core::Vec3 position2; // +0x10
        core::Vec3 normal;    // +0x1C
    } extremities[2];     // +0x18, +0x40
};

// What +0x1C answers about a link (0x1C bytes).
struct zd_LinkInfo {
    u64 id = 0;           // +0
    u32 unknown8 = 0;     // +8: the Pilot link's +0x18
    u32 type = 0;         // +0xC
    u32 flag10 = 0;       // +0x10: the Pilot link's +0x25 bit 0
    u32 enabled = 0;      // +0x14: its state's bit 0
    u8 layer = 0xFF;      // +0x18
};

// The path object (0x5C bytes, constructor 0xBC3DE0, vtable 0xD1964C).
class zd_Path {
public:
    virtual void zd_Release() = 0;                                // +0 (0xBC5380)

    // +8 (0xBC4820): synchronous; 0 a complete path, else none or a partial one (zd_HasPath)
    virtual i32 zd_Compute(const zd_PathRequest* req) = 0;
    virtual f32 zd_LengthGet() const = 0;                         // +0x18 (0xBC4A80)
    virtual bool zd_HasPath() const = 0;                          // +0x1C (0xBC5150)
    virtual bool zd_PointFirst(zd_PathPoint* out) = 0;            // +0x20 (0xBC4980)
    virtual bool zd_PointNext(zd_PathPoint* out) = 0;             // +0x24 (0xBC49F0)
    virtual u32 zd_PointCountGet() const = 0;                     // +0x28 (0xBC4A60)
    virtual bool zd_PointGet(u32 i, zd_PathPoint* out) const = 0; // +0x2C (0xBC4AA0)

    // +0x30 (0xBC45B0): a position put on the navmesh of the request's layer
    virtual bool zd_Project(const zd_ProjectionRequest* req, core::Vec3* out) = 0;

protected:
    ~zd_Path() = default;
};

class Interface {
public:
    virtual zd_Path* zd_PathNew() = 0;                                  // vt+0xC (0xB9C500)
    virtual bool zd_LinkCreate(const zd_LinkDescriptor* desc) = 0;     // vt+0x10 (0xB9A580)
    virtual bool zd_LinkRemove(u64 id) = 0;                             // vt+0x18 (0xB9D4C0)
    virtual bool zd_LinkInfoGet(u64 id, zd_LinkInfo* out) = 0;         // vt+0x1C (0xB9C380)
    virtual bool zd_LinkEnable(u64 id, bool on) = 0;                    // vt+0x20 (0xB9AEB0)

    // vt+0x28 (0xB9D600) / vt+0x2C (0xB9C580): the high 16 bits of the link's state, the gamecode's
    virtual bool zd_LinkStateSet(u64 id, u16 state) = 0;
    virtual bool zd_LinkStateGet(u64 id, u16* state) = 0;
    virtual u64 zd_LinkIdNext() = 0;                                    // vt+0x34 (0xB9B7F0), from 1

protected:
    ~Interface() = default;
};

}  // namespace navigation
