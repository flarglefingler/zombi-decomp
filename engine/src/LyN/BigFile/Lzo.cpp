#include "BigFile/Lzo.h"

#include <cstring>

// The LZO1X decompressor the archives' chunks go through (.bfz chunks hold raw LZO1X blocks, no header):
//   Decoder         the checked state machine (every read and write is bounds-checked), plus a fast path that
//                   takes the common instructions in blocks while both buffers have room to spare
//   lzo1xDecompress the one entry point: decodes a block and returns the number of bytes written, or -1
// Was: lzo.h / lzo.cpp.
// The decoder is a state machine with goto-like jumps between its states (the stream's own structure): its
// control flow is kept as it is. Specified by the format description below (LZO1X, the stream's own
// layout) and docs/engine.md (the archive reader).
//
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

// The instruction ranges (see the format above): an instruction byte below kM4First is a literal run (at the
// top level) or an M1 match (after a literal run or a match)
constexpr u32 kM4First = 16;
constexpr u32 kM3First = 32;
constexpr u32 kM2First = 64;

// The first byte of a stream above this value is a literal run of (byte - this value) bytes
constexpr int kInitialLiteralThreshold = 17;

// An initial literal run shorter than this is followed by a match straight away
constexpr u32 kInitialShortRun = 4;

// The 2 low bits of the byte that ends a match: the number of literals that follow it
constexpr u32 kTrailingLiteralBits = 2;
constexpr u32 kTrailingLiteralMask = 3;

// A literal run is its instruction value + 3 bytes long
constexpr size_t kLiteralRunBias = 3;

// Extended lengths: a length field of 0 is continued by bytes (each zero adds 255, the first other byte ends it)
// that are added to this base, which is the field's own maximum (the literal run's instruction below 16, M3's
// length mask, M4's length mask)
constexpr size_t kLiteralExtendBase = 15;
constexpr u32 kM3LengthMask = 31;
constexpr u32 kM4LengthMask = 7;
constexpr size_t kExtendZeroByteAdd = 255;

// M1 (instructions below 16 that follow a literal run or a match)
constexpr u32 kM1FarDistanceBase = 0x801;  // after a literal run: 1 + 0x800
constexpr size_t kM1AfterLiteralsLength = 3;
constexpr size_t kM1AfterMatchLength = 2;
constexpr u32 kM1DistanceHighShift = 2;  // the next byte's place in the distance

// M2: bits 2..4 of the instruction are the distance's low 3 bits, bits 5..7 the length - 1, the next byte
// the distance's high bits
constexpr u32 kM2DistanceMask = 7;
constexpr u32 kM2DistanceHighShift = 3;
constexpr u32 kM2LengthShift = 5;

// M3: the distance is the next two bytes' 14 bits, shifted past the 2 trailing-literal bits
constexpr u32 kM3DistanceHighShift = 6;

// M4: bit 3 of the instruction is bit 14 of the distance (kM4DistanceBitShift places it), the rest as M3's; a
// distance of 0 ends the stream, any other is offset by kM4DistanceBias
constexpr u32 kM4DistanceBitMask = 8;
constexpr u32 kM4DistanceBitShift = 11;
constexpr size_t kM4DistanceBias = 0x4000;

// M3 and M4 lengths are the field + 2
constexpr size_t kLongMatchLengthBias = 2;

// The block sizes the copies work in: whole 16 or 8-byte blocks
constexpr size_t kWideBlockBytes = 16;
constexpr size_t kNarrowBlockBytes = 8;

// The fast path copies this many bytes of the following literals (at most 3 of them count)
constexpr size_t kTrailingLiteralsCopyBytes = 4;

class Decoder {
public:
    Decoder(const u8* input, size_t inputSize, u8* output, size_t outputCapacity)
        : inputCursor_(input), inputEnd_(input + inputSize), outputStart_(output), outputCursor_(output),
          outputEnd_(output + outputCapacity) {}

    long run() {
        enum class State { Instruction, AfterLiterals, Match };
        State state = State::Instruction;
        u32 opcode = 0;

        if (!have(1)) return -1;

        if (*inputCursor_ > kInitialLiteralThreshold) {
            opcode = *inputCursor_++ - u32(kInitialLiteralThreshold);
            if (!literals(opcode)) return -1;

            if (opcode < kInitialShortRun) {
                if (!byte(opcode)) return -1;
                state = State::Match;
            } else {
                state = State::AfterLiterals;
            }
        }

        for (;;) {
            u32 lowByte = 0;  // byte whose low 2 bits give the trailing literal count

            if (state == State::Instruction) {
                fast();
                if (!byte(opcode)) return -1;

                if (opcode < kM4First) {
                    size_t length = opcode;
                    if (length == 0 && !extend(kLiteralExtendBase, length)) return -1;
                    if (!literals(length + kLiteralRunBias)) return -1;
                    state = State::AfterLiterals;

                    continue;
                }

                state = State::Match;
            }

            if (state == State::AfterLiterals) {
                if (!byte(opcode)) return -1;

                if (opcode < kM4First) {
                    u32 nextByte;
                    if (!byte(nextByte)) return -1;

                    const size_t distance =
                        kM1FarDistanceBase + (opcode >> kTrailingLiteralBits) + (nextByte << kM1DistanceHighShift);
                    if (!copyMatch(distance, kM1AfterLiteralsLength)) return -1;

                    lowByte = opcode;
                } else {
                    state = State::Match;
                }
            }

            if (state == State::Match) {
                size_t distance;
                size_t length;

                if (opcode >= kM2First) {
                    u32 nextByte;
                    if (!byte(nextByte)) return -1;

                    distance =
                        1 + ((opcode >> kTrailingLiteralBits) & kM2DistanceMask) + (nextByte << kM2DistanceHighShift);
                    length = (opcode >> kM2LengthShift) + 1;
                    lowByte = opcode;
                } else if (opcode >= kM3First) {
                    length = opcode & kM3LengthMask;
                    if (length == 0 && !extend(kM3LengthMask, length)) return -1;

                    u32 firstByte;
                    u32 secondByte;
                    if (!byte(firstByte) || !byte(secondByte)) return -1;

                    distance = 1 + (firstByte >> kTrailingLiteralBits) + (secondByte << kM3DistanceHighShift);
                    length += kLongMatchLengthBias;
                    lowByte = firstByte;
                } else if (opcode >= kM4First) {
                    size_t distanceHighBit = size_t(opcode & kM4DistanceBitMask) << kM4DistanceBitShift;
                    length = opcode & kM4LengthMask;
                    if (length == 0 && !extend(kM4LengthMask, length)) return -1;

                    u32 firstByte;
                    u32 secondByte;
                    if (!byte(firstByte) || !byte(secondByte)) return -1;

                    distance =
                        distanceHighBit + (firstByte >> kTrailingLiteralBits) + (secondByte << kM3DistanceHighShift);
                    if (distance == 0) {
                        return inputCursor_ == inputEnd_ ? long(outputCursor_ - outputStart_) : -1;  // end of stream
                    }

                    distance += kM4DistanceBias;
                    length += kLongMatchLengthBias;
                    lowByte = firstByte;
                } else {
                    u32 nextByte;
                    if (!byte(nextByte)) return -1;

                    distance = 1 + (opcode >> kTrailingLiteralBits) + (nextByte << kM1DistanceHighShift);
                    length = kM1AfterMatchLength;
                    lowByte = opcode;
                }

                if (!copyMatch(distance, length)) return -1;
            }

            u32 trailingLiterals = lowByte & kTrailingLiteralMask;
            if (trailingLiterals == 0) {
                state = State::Instruction;
            } else {
                if (!literals(trailingLiterals) || !byte(opcode)) return -1;
                state = State::Match;
            }
        }
    }

private:
    bool have(size_t count) const { return size_t(inputEnd_ - inputCursor_) >= count; }

    bool byte(u32& value) {
        if (!have(1)) return false;
        value = *inputCursor_++;
        return true;
    }

    // Extended length: each zero byte adds 255, the first non-zero byte ends it.
    bool extend(size_t base, size_t& length) {
        size_t extra = 0;

        for (;;) {
            if (!have(1)) return false;

            u8 nextByte = *inputCursor_++;
            if (nextByte != 0) {
                length = base + extra + nextByte;
                return true;
            }

            extra += kExtendZeroByteAdd;
        }
    }

    // Both copies below write whole 8 or 16-byte blocks when the buffers have the room for the overrun
    // (the bytes past the run are written again by what follows, or lie past the stream's end within the
    // capacity, which a caller that checks the length read ignores), and fall back to exact copies at the
    // ends of the buffers. The decoded bytes are the same ones, in the same places.
    static void copy16(u8* destination, const u8* source) {
        u8 block[kWideBlockBytes];
        std::memcpy(block, source, kWideBlockBytes);
        std::memcpy(destination, block, kWideBlockBytes);
    }

    static void copy8(u8* destination, const u8* source) {
        u8 block[kNarrowBlockBytes];
        std::memcpy(block, source, kNarrowBlockBytes);
        std::memcpy(destination, block, kNarrowBlockBytes);
    }

    // The same decoding for the common instructions, with the bounds checked once for a whole run of them
    // instead of at each byte: while at least kFastIn input bytes and kFastOut output bytes are left, no
    // instruction can read or write past either end, so it reads and writes unchecked (in blocks, as
    // copy16 says). It starts and stops at an instruction boundary (the state `Instruction`) and does
    // nothing the checked decoder wouldn't: whatever it doesn't take (a length that needs the extension
    // bytes, a distance the output hasn't reached, the end-of-stream mark, the ends of the buffers) it
    // leaves for the checked decoder, from the last boundary, which decodes the same bytes again.
    static constexpr size_t kFastIn = 48;
    static constexpr size_t kFastOut = 100;

    void fast() {
        for (;;) {
            if (size_t(inputEnd_ - inputCursor_) <= kFastIn || size_t(outputEnd_ - outputCursor_) <= kFastOut) return;

            const u8* inputCursor = inputCursor_;
            u8* outputCursor = outputCursor_;
            u32 opcode = *inputCursor++;
            u32 lowByte;

            if (opcode < kM4First) {  // a literal run of t + 3 (t == 0: extended, left to the checked decoder)
                if (opcode == 0) return;

                const size_t length = size_t(opcode) + kLiteralRunBias;
                copy16(outputCursor, inputCursor);
                if (length > kWideBlockBytes) copy16(outputCursor + kWideBlockBytes, inputCursor + kWideBlockBytes);
                outputCursor += length;
                inputCursor += length;
                opcode = *inputCursor++;

                if (opcode < kM4First) {  // after literals: a 3-byte match, 0x801 on
                    const u32 nextByte = *inputCursor++;
                    if (!fastMatch(outputCursor,
                                   kM1FarDistanceBase + (opcode >> kTrailingLiteralBits) +
                                       (nextByte << kM1DistanceHighShift),
                                   kM1AfterLiteralsLength)) {
                        return;
                    }

                    lowByte = opcode;
                    goto trailing;
                }
            }

            for (;;) {  // t >= 16, or a 2-byte match after a match
                size_t distance;
                size_t length;

                if (opcode >= kM2First) {
                    const u32 nextByte = *inputCursor++;
                    distance =
                        1 + ((opcode >> kTrailingLiteralBits) & kM2DistanceMask) + (nextByte << kM2DistanceHighShift);
                    length = (opcode >> kM2LengthShift) + 1;
                    lowByte = opcode;
                } else if (opcode >= kM3First) {
                    length = opcode & kM3LengthMask;
                    if (length == 0) return;

                    const u32 firstByte = *inputCursor++;
                    const u32 secondByte = *inputCursor++;
                    distance = 1 + (firstByte >> kTrailingLiteralBits) + (secondByte << kM3DistanceHighShift);
                    length += kLongMatchLengthBias;
                    lowByte = firstByte;
                } else if (opcode >= kM4First) {
                    length = opcode & kM4LengthMask;
                    if (length == 0) return;

                    const u32 firstByte = *inputCursor++;
                    const u32 secondByte = *inputCursor++;
                    distance = (size_t(opcode & kM4DistanceBitMask) << kM4DistanceBitShift) +
                               (firstByte >> kTrailingLiteralBits) + (secondByte << kM3DistanceHighShift);
                    if (distance == 0) return;  // the end of the stream

                    distance += kM4DistanceBias;
                    length += kLongMatchLengthBias;
                    lowByte = firstByte;
                } else {
                    const u32 nextByte = *inputCursor++;
                    distance = 1 + (opcode >> kTrailingLiteralBits) + (nextByte << kM1DistanceHighShift);
                    length = kM1AfterMatchLength;
                    lowByte = opcode;
                }

                if (!fastMatch(outputCursor, distance, length)) return;

            trailing:
                const u32 trailingLiterals = lowByte & kTrailingLiteralMask;
                if (trailingLiterals == 0) break;

                std::memcpy(outputCursor, inputCursor, kTrailingLiteralsCopyBytes);
                outputCursor += trailingLiterals;
                inputCursor += trailingLiterals;
                opcode = *inputCursor++;

                if (size_t(inputEnd_ - inputCursor) <= kFastIn || size_t(outputEnd_ - outputCursor) <= kFastOut) return;
            }

            inputCursor_ = inputCursor;
            outputCursor_ = outputCursor;
        }
    }

    // One match of at most 33 bytes at `outputCursor` (advancing it), false when its distance reaches before the output
    bool fastMatch(u8*& outputCursor, size_t distance, size_t length) {
        if (distance > size_t(outputCursor - outputStart_)) return false;

        const u8* source = outputCursor - distance;
        if (distance >= kWideBlockBytes) {
            copy16(outputCursor, source);
            if (length > kWideBlockBytes) copy16(outputCursor + kWideBlockBytes, source + kWideBlockBytes);
            if (length > 2 * kWideBlockBytes) copy16(outputCursor + 2 * kWideBlockBytes, source + 2 * kWideBlockBytes);
        } else if (distance >= kNarrowBlockBytes) {
            for (size_t i = 0; i < length; i += kNarrowBlockBytes) copy8(outputCursor + i, source + i);
        } else if (distance == 1) {
            std::memset(outputCursor, *source, length);
        } else {
            for (size_t i = 0; i < length; i++) outputCursor[i] = source[i];
        }

        outputCursor += length;
        return true;
    }

    bool literals(size_t count) {
        if (!have(count) || size_t(outputEnd_ - outputCursor_) < count) return false;

        if (count <= kWideBlockBytes && size_t(inputEnd_ - inputCursor_) >= kWideBlockBytes &&
            size_t(outputEnd_ - outputCursor_) >= kWideBlockBytes) {
            copy16(outputCursor_, inputCursor_);
        } else {
            std::memcpy(outputCursor_, inputCursor_, count);
        }

        outputCursor_ += count;
        inputCursor_ += count;
        return true;
    }

    // A match may overlap its own output (distance < length): each byte read is one already written, so
    // a copy in blocks of `distance` bytes or fewer keeps that order.
    bool copyMatch(size_t distance, size_t length) {
        if (distance == 0 || distance > size_t(outputCursor_ - outputStart_) ||
            size_t(outputEnd_ - outputCursor_) < length) {
            return false;
        }

        const u8* source = outputCursor_ - distance;
        const size_t room = size_t(outputEnd_ - outputCursor_);

        if (distance >= kWideBlockBytes && room >= length + kWideBlockBytes) {
            u8* destination = outputCursor_;
            u8* const end = outputCursor_ + length;
            do {
                copy16(destination, source);
                destination += kWideBlockBytes;
                source += kWideBlockBytes;
            } while (destination < end);
        } else if (distance >= kNarrowBlockBytes && room >= length + kNarrowBlockBytes) {
            u8* destination = outputCursor_;
            u8* const end = outputCursor_ + length;
            do {
                copy8(destination, source);
                destination += kNarrowBlockBytes;
                source += kNarrowBlockBytes;
            } while (destination < end);
        } else if (distance == 1) {
            std::memset(outputCursor_, *source, length);
        } else {
            for (size_t i = 0; i < length; i++) outputCursor_[i] = source[i];
        }

        outputCursor_ += length;
        return true;
    }

    const u8* inputCursor_;
    const u8* const inputEnd_;
    u8* const outputStart_;
    u8* outputCursor_;
    u8* const outputEnd_;
};

}  // namespace

long lzo1xDecompress(const u8* input, size_t inputSize, u8* output, size_t outputCapacity) {
    return Decoder(input, inputSize, output, outputCapacity).run();
}

}  // namespace LyN::BigFile
