#include "DataPack/LzoEncode.h"

#include <cstdint>

namespace Host::DataPack {

// Two passes: the input is parsed into tokens (a literal run and the match after it), then the tokens are written.
//   literal runs  the stream's first run as one byte (17 + count, count <= 238); 1 to 3 literals after a match in that
//                 match's low two bits (the "trailing literals"); otherwise 0000LLLL (count - 3, or 0 and the extended
//                 length)
//   matches       at least 3 bytes: M2 (3 to 8 bytes, distance up to 2048), M3 (distance up to 16384), M4 (distance up
//                 to 49151)
//   the end       0x11 0x00 0x00 (an M4 of distance 16384)
// The parser is a hash chain over 3-byte prefixes with one step of lazy matching: a match is put off by a byte when the
// next position has one longer by 2 or more.

namespace {

constexpr size_t kMinMatch = 3;
constexpr size_t kMaxM2Length = 8;
constexpr size_t kMaxM2Distance = 2048;
constexpr size_t kMaxM3Distance = 16384;
constexpr size_t kMaxM4Distance = 49151;
constexpr size_t kM4DistanceBase = 16384;
constexpr size_t kMaxFirstRun = 238;     // the first byte 17 + count stays a byte
constexpr size_t kMaxShortRun = 18;      // 0000LLLL: count - 3 in the low four bits
constexpr size_t kMaxTrailingLiterals = 3;
constexpr u8 kM3Marker = 0x20;
constexpr u8 kM4Marker = 0x10;
constexpr size_t kM3LengthBits = 31;  // M3's length field, before the extended length
constexpr size_t kM4LengthBits = 7;
constexpr u8 kFirstRunBias = 17;
constexpr int kHashBits = 16;
constexpr u32 kHashMultiplier = 2654435761u;
constexpr u8 kEndMarker[] = {0x11, 0x00, 0x00};

struct Token {
    size_t literalStart = 0;
    size_t literalCount = 0;
    size_t matchLength = 0;  // 0: the trailing literals of the block, no match
    size_t matchDistance = 0;
};

u32 hash3(const u8* p) { return ((u32(p[0]) << 16 | u32(p[1]) << 8 | p[2]) * kHashMultiplier) >> (32 - kHashBits); }

// An extended length: a zero byte per 255, then the remainder (1 to 255)
void appendLength(std::vector<u8>& out, size_t rest) {
    while (rest > 255) {
        out.push_back(0);
        rest -= 255;
    }

    out.push_back(u8(rest));
}

class Parser {
public:
    Parser(std::span<const u8> input, int depth)
        : in_(input.data()), size_(input.size()), depth_(depth), head_(size_t(1) << kHashBits, -1),
          previous_(input.size(), -1) {}

    std::vector<Token> parse() {
        std::vector<Token> tokens;
        size_t position = 0, literalStart = 0;
        while (position + kMinMatch <= size_) {
            size_t length, distance;
            find(position, length, distance);
            if (length == kMinMatch && distance > kMaxM2Distance) length = 0;  // 3 bytes for 3: no gain

            if (length == 0) {
                insert(position);
                position++;
                continue;
            }

            insert(position);
            if (position + 1 + kMinMatch <= size_) {
                size_t nextLength, nextDistance;
                find(position + 1, nextLength, nextDistance);
                if (nextLength > length + 1) {
                    position++;
                    continue;
                }
            }

            tokens.push_back({literalStart, position - literalStart, length, distance});
            for (size_t i = 1; i < length; i++) insert(position + i);
            position += length;
            literalStart = position;
        }

        tokens.push_back({literalStart, size_ - literalStart, 0, 0});
        return tokens;
    }

private:
    void insert(size_t position) {
        if (position + kMinMatch > size_) return;
        const u32 hash = hash3(in_ + position);
        previous_[position] = head_[hash];
        head_[hash] = long(position);
    }

    void find(size_t position, size_t& bestLength, size_t& bestDistance) const {
        bestLength = 0;
        bestDistance = 0;
        if (position + kMinMatch > size_) return;

        long candidate = head_[hash3(in_ + position)];
        for (int step = 0; candidate >= 0 && step < depth_; step++, candidate = previous_[size_t(candidate)]) {
            const size_t distance = position - size_t(candidate);
            if (distance > kMaxM4Distance) break;
            if (position + bestLength >= size_) break;
            if (bestLength && in_[size_t(candidate) + bestLength] != in_[position + bestLength]) continue;

            size_t length = 0;
            while (position + length < size_ && in_[size_t(candidate) + length] == in_[position + length]) length++;
            if (length > bestLength) {
                bestLength = length;
                bestDistance = distance;
            }
        }

        if (bestLength < kMinMatch) bestLength = 0;
    }

    const u8* in_;
    size_t size_;
    int depth_;
    std::vector<long> head_;
    std::vector<long> previous_;
};

}  // namespace

std::vector<u8> lzo1xCompress(std::span<const u8> input, int searchDepth) {
    const std::vector<Token> tokens = Parser(input, searchDepth).parse();
    std::vector<u8> out;
    out.reserve(input.size() + input.size() / 16 + 64);
    size_t trailingByte = SIZE_MAX;  // the byte of the previous match whose low two bits count trailing literals

    for (size_t t = 0; t < tokens.size(); t++) {
        const Token& token = tokens[t];
        const size_t count = token.literalCount;
        if (count > 0) {
            if (t == 0 && count <= kMaxFirstRun) {
                out.push_back(u8(count + kFirstRunBias));
            } else if (trailingByte != SIZE_MAX && count <= kMaxTrailingLiterals) {
                out[trailingByte] |= u8(count);
            } else if (count <= kMaxShortRun) {  // 4 or more here
                out.push_back(u8(count - 3));
            } else {
                out.push_back(0);
                appendLength(out, count - kMaxShortRun);
            }

            out.insert(out.end(), input.begin() + token.literalStart, input.begin() + token.literalStart + count);
        }

        if (token.matchLength == 0) break;

        const size_t length = token.matchLength, distance = token.matchDistance;
        if (length <= kMaxM2Length && distance <= kMaxM2Distance) {
            trailingByte = out.size();
            out.push_back(u8(((length - 1) << 5) | (((distance - 1) & 7) << 2)));
            out.push_back(u8((distance - 1) >> 3));
        } else if (distance <= kMaxM3Distance) {
            if (length - 2 <= kM3LengthBits) {
                out.push_back(u8(kM3Marker | (length - 2)));
            } else {
                out.push_back(kM3Marker);
                appendLength(out, length - 2 - kM3LengthBits);
            }

            trailingByte = out.size();
            out.push_back(u8(((distance - 1) & 0x3F) << 2));
            out.push_back(u8((distance - 1) >> 6));
        } else {
            const size_t offset = distance - kM4DistanceBase;
            const u8 high = u8(((offset >> 14) & 1) << 3);
            if (length - 2 <= kM4LengthBits) {
                out.push_back(u8(kM4Marker | high | (length - 2)));
            } else {
                out.push_back(u8(kM4Marker | high));
                appendLength(out, length - 2 - kM4LengthBits);
            }

            trailingByte = out.size();
            out.push_back(u8((offset & 0x3F) << 2));
            out.push_back(u8((offset >> 6) & 0xFF));
        }
    }

    out.insert(out.end(), std::begin(kEndMarker), std::end(kEndMarker));
    return out;
}

}  // namespace Host::DataPack
