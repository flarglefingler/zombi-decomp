#include "BigFile/Lzo.h"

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

namespace LyN::BigFile {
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
                fast();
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

    // Both copies below write whole 8 or 16-byte blocks when the buffers have the room for the overrun
    // (the bytes past the run are written again by what follows, or lie past the stream's end within the
    // capacity, which a caller that checks the length read ignores), and fall back to exact copies at the
    // ends of the buffers. The decoded bytes are the same ones, in the same places.
    static void copy16(u8* dst, const u8* src) {
        u8 block[16];
        std::memcpy(block, src, 16);
        std::memcpy(dst, block, 16);
    }

    static void copy8(u8* dst, const u8* src) {
        u8 block[8];
        std::memcpy(block, src, 8);
        std::memcpy(dst, block, 8);
    }

    // The same decoding for the common instructions, with the bounds checked once for a whole run of them
    // instead of at each byte: while at least kFastIn input bytes and kFastOut output bytes are left, no
    // instruction can read or write past either end, so it reads and writes unchecked (in blocks, as
    // copy16 says). It starts and stops at an instruction boundary (the state `Instruction`) and does
    // nothing the checked decoder wouldn't: whatever it doesn't take (a length that needs the extension
    // bytes, a distance the output hasn't reached, the end-of-stream mark, the ends of the buffers) it
    // leaves for the checked decoder, from the last boundary, which decodes the same bytes again.
    static constexpr size_t kFastIn = 48, kFastOut = 100;

    void fast() {
        for (;;) {
            if (size_t(ipEnd_ - ip_) <= kFastIn || size_t(opEnd_ - op_) <= kFastOut) return;
            const u8* ip = ip_;
            u8* op = op_;
            u32 t = *ip++;
            u32 low;

            if (t < 16) {  // a literal run of t + 3 (t == 0: extended, left to the checked decoder)
                if (t == 0) return;
                const size_t len = size_t(t) + 3;
                copy16(op, ip);
                if (len > 16) copy16(op + 16, ip + 16);
                op += len;
                ip += len;
                t = *ip++;
                if (t < 16) {  // after literals: a 3-byte match, 0x801 on
                    const u32 b = *ip++;
                    if (!fastMatch(op, 0x801 + (t >> 2) + (b << 2), 3)) return;
                    low = t;
                    goto trailing;
                }
            }

            for (;;) {  // t >= 16, or a 2-byte match after a match
                size_t dist, len;
                if (t >= 64) {
                    const u32 b = *ip++;
                    dist = 1 + ((t >> 2) & 7) + (b << 3);
                    len = (t >> 5) + 1;
                    low = t;
                } else if (t >= 32) {
                    len = t & 31;
                    if (len == 0) return;
                    const u32 b0 = *ip++, b1 = *ip++;
                    dist = 1 + (b0 >> 2) + (b1 << 6);
                    len += 2;
                    low = b0;
                } else if (t >= 16) {
                    len = t & 7;
                    if (len == 0) return;
                    const u32 b0 = *ip++, b1 = *ip++;
                    dist = (size_t(t & 8) << 11) + (b0 >> 2) + (b1 << 6);
                    if (dist == 0) return;  // the end of the stream
                    dist += 0x4000;
                    len += 2;
                    low = b0;
                } else {
                    const u32 b = *ip++;
                    dist = 1 + (t >> 2) + (b << 2);
                    len = 2;
                    low = t;
                }

                if (!fastMatch(op, dist, len)) return;
            trailing:
                const u32 count = low & 3;
                if (count == 0) break;
                std::memcpy(op, ip, 4);
                op += count;
                ip += count;
                t = *ip++;
                if (size_t(ipEnd_ - ip) <= kFastIn || size_t(opEnd_ - op) <= kFastOut) return;
            }

            ip_ = ip;
            op_ = op;
        }
    }

    // One match of at most 33 bytes at `op` (advancing it), false when its distance reaches before the output
    bool fastMatch(u8*& op, size_t dist, size_t len) {
        if (dist > size_t(op - out_)) return false;
        const u8* src = op - dist;
        if (dist >= 16) {
            copy16(op, src);
            if (len > 16) copy16(op + 16, src + 16);
            if (len > 32) copy16(op + 32, src + 32);
        } else if (dist >= 8) {
            for (size_t i = 0; i < len; i += 8) copy8(op + i, src + i);
        } else if (dist == 1) {
            std::memset(op, *src, len);
        } else {
            for (size_t i = 0; i < len; i++) op[i] = src[i];
        }

        op += len;
        return true;
    }

    bool literals(size_t n) {
        if (!have(n) || size_t(opEnd_ - op_) < n) return false;
        if (n <= 16 && size_t(ipEnd_ - ip_) >= 16 && size_t(opEnd_ - op_) >= 16) {
            copy16(op_, ip_);
        } else {
            std::memcpy(op_, ip_, n);
        }

        op_ += n;
        ip_ += n;
        return true;
    }

    // A match may overlap its own output (distance < length): each byte read is one already written, so
    // a copy in blocks of `dist` bytes or fewer keeps that order.
    bool copyMatch(size_t dist, size_t len) {
        if (dist == 0 || dist > size_t(op_ - out_) || size_t(opEnd_ - op_) < len) return false;
        const u8* src = op_ - dist;
        const size_t room = size_t(opEnd_ - op_);

        if (dist >= 16 && room >= len + 16) {
            u8* dst = op_;
            u8* const end = op_ + len;
            do {
                copy16(dst, src);
                dst += 16;
                src += 16;
            } while (dst < end);
        } else if (dist >= 8 && room >= len + 8) {
            u8* dst = op_;
            u8* const end = op_ + len;
            do {
                copy8(dst, src);
                dst += 8;
                src += 8;
            } while (dst < end);
        } else if (dist == 1) {
            std::memset(op_, *src, len);
        } else {
            for (size_t i = 0; i < len; i++) op_[i] = src[i];
        }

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

}  // namespace LyN::BigFile
