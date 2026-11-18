#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#ifdef __APPLE__
#include <pthread/qos.h>
#endif

// Types: the base vocabulary every file of the engine and the gamecode includes (the hub header of Gear).
//  - The global fixed-width aliases (u8 .. u64, i8 .. i64, f32, f64), LoadError (what a loader throws when data cannot
//    be parsed) and format (printf into a std::string).
//  - The little-endian byte readers (readU16, readU32, readU64, readF32) that every format parser uses.
//  - InlineVec, a short list that lives on the stack until it outgrows its inline storage.
//  - ThreadQos and setThreadQos: the macOS quality of service of the calling thread (nothing in the original).
// Was: types.h, bytes.h, inline_vec.h, thread_qos.h. Specified by docs/conventions.md (names) and
// docs/performance_report.md F16 (the thread quality of service).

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

// Little-endian readers. All PC game data is little-endian.
// The byte at offset 0 is the lowest: each next byte is shifted up by 8 bits (16 and 24 for the third and fourth).
inline u16 readU16(const u8* p) { return u16(p[0] | (p[1] << 8)); }

inline u32 readU32(const u8* p) { return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24); }

// The low word first, then the high word four bytes on (shifted up by 32 bits).
inline u64 readU64(const u8* p) { return u64(readU32(p)) | (u64(readU32(p + 4)) << 32); }

// The four bytes read as a u32, then the same bits taken as a float (no conversion).
inline f32 readF32(const u8* p) {
    u32 v = readU32(p);
    f32 f;
    std::memcpy(&f, &v, 4);
    return f;
}

// A short list that lives on the stack and moves to the heap only past `N` entries, for the
// per-frame lists whose length is small and bounded in practice (the callbacks a modifier runs,
// the sectors a query finds): the same entries in the same order as a std::vector would hold, with
// no allocation in the common case. Only for trivially copyable entries.
template <class T, size_t N>
class InlineVec {
    static_assert(std::is_trivially_copyable_v<T>, "InlineVec holds trivially copyable entries");

public:
    using iterator = T*;
    using const_iterator = const T*;

    size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    T* data() { return heap_.empty() ? inline_ : heap_.data(); }
    const T* data() const { return heap_.empty() ? inline_ : heap_.data(); }
    T* begin() { return data(); }
    T* end() { return data() + size_; }
    const T* begin() const { return data(); }
    const T* end() const { return data() + size_; }
    T& operator[](size_t i) { return data()[i]; }
    const T& operator[](size_t i) const { return data()[i]; }

    void clear() {
        size_ = 0;
        heap_.clear();
    }

    void push_back(const T& value) {
        if (heap_.empty()) {
            if (size_ < N) {
                inline_[size_++] = value;
                return;
            }

            // The inline storage is full: move to the heap, with room for twice as many entries.
            heap_.reserve(2 * N);
            heap_.assign(inline_, inline_ + size_);
        }

        heap_.push_back(value);
        size_++;
    }

    // Keeps the first `n` entries (n <= size()).
    void resize(size_t n) {
        if (!heap_.empty()) heap_.resize(n);
        size_ = n;
    }

    // Removes the entry at `it` and keeps the order of the others.
    void erase(const T* it) {
        T* first = const_cast<T*>(it);
        std::memmove(first, first + 1, size_t(end() - first - 1) * sizeof(T));
        if (!heap_.empty()) heap_.pop_back();
        size_--;
    }

private:
    T inline_[N]{};
    std::vector<T> heap_;  // used (non-empty) once the list outgrew `inline_`
    size_t size_ = 0;
};

// The quality of service of the calling thread: where macOS runs it (the efficiency cores for
// Utility). The game's own background threads (the loader's worker, the sound streamer, the archive
// decoders) set it so they don't wake the performance cores for work nobody waits for. Nothing in the
// original: the PC build has no such notion (docs/performance_report.md, F16).
enum class ThreadQos {
    UserInitiated,  // work the player waits for (a level's load)
    Utility,        // background work that can take its time (streaming sound)
};

inline void setThreadQos(ThreadQos qos) {
#ifdef __APPLE__
    pthread_set_qos_class_self_np(qos == ThreadQos::Utility ? QOS_CLASS_UTILITY : QOS_CLASS_USER_INITIATED, 0);
#else
    (void)qos;
#endif
}

}  // namespace Gear
