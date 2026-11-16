#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i8 = int8_t;
using i16 = int16_t;
using i32 = int32_t;
using i64 = int64_t;
using f32 = float;
using f64 = double;

namespace Gear {

// Thrown by loaders when data can't be parsed. Scene assembly catches it per asset,
// so one bad file skips one object instead of the whole level.
class LoadError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

std::string format(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace Gear
