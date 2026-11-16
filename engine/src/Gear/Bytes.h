#pragma once

#include <cstring>

#include "Gear/Core/Types.h"

// Little-endian readers. All PC game data is little-endian.
namespace Gear {

inline u16 readU16(const u8* p) { return u16(p[0] | (p[1] << 8)); }
inline u32 readU32(const u8* p) { return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24); }
inline u64 readU64(const u8* p) { return u64(readU32(p)) | (u64(readU32(p + 4)) << 32); }
inline f32 readF32(const u8* p) {
    u32 v = readU32(p);
    f32 f;
    std::memcpy(&f, &v, 4);
    return f;
}

}  // namespace Gear
