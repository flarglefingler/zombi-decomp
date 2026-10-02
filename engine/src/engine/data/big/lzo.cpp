#include "big/lzo.h"

#include <cstring>

// LZO1X stream format, as a state machine. Instruction bytes:
//   0..15   at the top level:    literal run of t + 3 bytes (t == 0: extended length)
//           after a literal run: 3-byte match, distance 0x801 + (t >> 2) + (next << 2)
//           after a match:       2-byte match, distance 1 + (t >> 2) + (next << 2)
//   16..31  M4: long-distance match; a distance of 0 marks the end of the stream
//   32..63  M3: medium match with a 14-bit distance
//   64..255 M2: short match of 3..8 bytes with an 11-bit distance
// The low 2 bits of the byte that ends a match give 0..3 literals that follow it.
// With 0 trailing literals the next byte is a top-level instruction; otherwise it's
// the next match.

namespace big {
namespace {

class Decoder {
public:
    Decoder(const u8* in, size_t inSize, u8* out, size_t outCap)
        : ip_(in), ipEnd_(in + inSize), out_(out), op_(out), opEnd_(out + outCap) {}

    long run() {
        enum class State { Instruction, AfterLiterals, Match };
        State state = State::Instruction;
        u32 t = 0;

        if (!have(1)) return -1;
        if (*ip_ > 17) {
            t = *ip_++ - 17u;
            if (!literals(t)) return -1;
            if (t < 4) {
                if (!byte(t)) return -1;
                state = State::Match;
            } else {
                state = State::AfterLiterals;
            }
        }

        for (;;) {
            u32 low = 0;  // byte whose low 2 bits give the trailing literal count

            if (state == State::Instruction) {
                if (!byte(t)) return -1;
                if (t < 16) {
                    size_t len = t;
                    if (len == 0 && !extend(15, len)) return -1;
                    if (!literals(len + 3)) return -1;
                    state = State::AfterLiterals;
                    continue;
                }
                state = State::Match;
            }

            if (state == State::AfterLiterals) {
                if (!byte(t)) return -1;
                if (t < 16) {
                    u32 b;
                    if (!byte(b)) return -1;
                    if (!copyMatch(1 + 0x800 + (t >> 2) + (b << 2), 3)) return -1;
                    low = t;
                } else {
                    state = State::Match;
                }
            }

            if (state == State::Match) {
                size_t dist, len;
                if (t >= 64) {
                    u32 b;
                    if (!byte(b)) return -1;
                    dist = 1 + ((t >> 2) & 7) + (b << 3);
                    len = (t >> 5) + 1;
                    low = t;
                } else if (t >= 32) {
                    len = t & 31;
                    if (len == 0 && !extend(31, len)) return -1;
                    u32 b0, b1;
                    if (!byte(b0) || !byte(b1)) return -1;
                    dist = 1 + (b0 >> 2) + (b1 << 6);
                    len += 2;
                    low = b0;
                } else if (t >= 16) {
                    size_t high = size_t(t & 8) << 11;
                    len = t & 7;
                    if (len == 0 && !extend(7, len)) return -1;
                    u32 b0, b1;
                    if (!byte(b0) || !byte(b1)) return -1;
                    dist = high + (b0 >> 2) + (b1 << 6);
                    if (dist == 0) {
                        return ip_ == ipEnd_ ? long(op_ - out_) : -1;  // end of stream
                    }
                    dist += 0x4000;
                    len += 2;
                    low = b0;
                } else {
                    u32 b;
                    if (!byte(b)) return -1;
                    dist = 1 + (t >> 2) + (b << 2);
                    len = 2;
                    low = t;
                }
                if (!copyMatch(dist, len)) return -1;
            }

            u32 count = low & 3;
            if (count == 0) {
                state = State::Instruction;
            } else {
                if (!literals(count) || !byte(t)) return -1;
                state = State::Match;
            }
        }
    }

private:
    bool have(size_t n) const { return size_t(ipEnd_ - ip_) >= n; }

    bool byte(u32& v) {
        if (!have(1)) return false;
        v = *ip_++;
        return true;
    }

    // Extended length: each zero byte adds 255, the first non-zero byte ends it.
    bool extend(size_t base, size_t& len) {
        size_t add = 0;
        for (;;) {
            if (!have(1)) return false;
            u8 b = *ip_++;
            if (b != 0) {
                len = base + add + b;
                return true;
            }
            add += 255;
        }
    }

    bool literals(size_t n) {
        if (!have(n) || size_t(opEnd_ - op_) < n) return false;
        std::memcpy(op_, ip_, n);
        op_ += n;
        ip_ += n;
        return true;
    }

    // A match may overlap its own output (distance < length), so copy byte by byte.
    bool copyMatch(size_t dist, size_t len) {
        if (dist == 0 || dist > size_t(op_ - out_) || size_t(opEnd_ - op_) < len) return false;
        const u8* src = op_ - dist;
        for (size_t i = 0; i < len; i++) op_[i] = src[i];
        op_ += len;
        return true;
    }

    const u8* ip_;
    const u8* const ipEnd_;
    u8* const out_;
    u8* op_;
    u8* const opEnd_;
};

}  // namespace

long lzo1xDecompress(const u8* in, size_t inSize, u8* out, size_t outCapacity) {
    return Decoder(in, inSize, out, outCapacity).run();
}

}  // namespace big
