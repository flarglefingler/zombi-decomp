#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"

// TextCharacters (header): which characters the overlay's text has and how a string is read into them, for the text renderers
// that are portable code (Overlay/FreeType). The same two functions are in Overlay/MacOS/TextRenderer.mm, which keeps its own
// copy so that its object code does not change (its comments say why: the callers inline them); the lists agree.
//   nextChar     the next character of a string from byte i: a valid UTF-8 sequence, or the byte as Latin-1
//   atlasChars   the characters of the glyph atlas: printable ASCII, Latin-1 from the no-break space, and the symbols the
//                engine's log prints
// Ours, not the original's.

namespace Host::Overlay {

// UTF-8: the first byte of a sequence says how long it is. Bytes below 0x80 are ASCII; 0xC2 to 0xDF start a
// two-byte sequence, 0xE0 to 0xEF three bytes, 0xF0 to 0xF4 four bytes (0xC0, 0xC1 and above 0xF4 never start one)
constexpr int kAsciiLimit = 0x80;
constexpr int kTwoByteFirst = 0xC2;
constexpr int kTwoByteLast = 0xDF;
constexpr int kThreeByteFirst = 0xE0;
constexpr int kThreeByteLast = 0xEF;
constexpr int kFourByteFirst = 0xF0;
constexpr int kFourByteLast = 0xF4;

// The payload bits of a sequence's first byte (by its length) and of a continuation byte, and the marker of a
// continuation byte (10xxxxxx)
constexpr int kContinuationMask = 0xC0;
constexpr int kContinuationMarker = 0x80;
constexpr int kContinuationPayload = 0x3F;
constexpr int kTwoBytePayload = 0x1F;
constexpr int kThreeBytePayload = 0x0F;
constexpr int kFourBytePayload = 0x07;

inline u32 nextChar(const std::string& s, size_t& i) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(s.data());
    const unsigned char first = bytes[i];
    const size_t length = first < kAsciiLimit                                     ? 1
                          : (first >= kTwoByteFirst && first <= kTwoByteLast)     ? 2
                          : (first >= kThreeByteFirst && first <= kThreeByteLast) ? 3
                          : (first >= kFourByteFirst && first <= kFourByteLast)   ? 4
                                                                                  : 0;
    bool valid = length != 0 && i + length <= s.size();

    for (size_t k = 1; valid && k < length; k++) valid = (bytes[i + k] & kContinuationMask) == kContinuationMarker;
    if (!valid) {
        i++;
        return first;
    }

    u32 codePoint = length == 1   ? first
                    : length == 2 ? (first & kTwoBytePayload)
                    : length == 3 ? (first & kThreeBytePayload)
                                  : (first & kFourBytePayload);

    for (size_t k = 1; k < length; k++) codePoint = (codePoint << 6) | (bytes[i + k] & kContinuationPayload);
    i += length;
    return codePoint;
}

// The characters of the atlas: printable ASCII (32 to 126), Latin-1 from the no-break space (160 to 255), and the symbols
// below
constexpr u32 kFirstAtlasAscii = 32;
constexpr u32 kEndAtlasAscii = 127;
constexpr u32 kFirstAtlasLatin1 = 160;
constexpr u32 kEndAtlasLatin1 = 256;

inline std::vector<u32> atlasChars() {
    std::vector<u32> out;
    for (u32 c = kFirstAtlasAscii; c < kEndAtlasAscii; c++) out.push_back(c);
    for (u32 c = kFirstAtlasLatin1; c < kEndAtlasLatin1; c++) out.push_back(c);

    // The symbols, in the order the atlas lays them out: arrows (right, left, up, down), minus, ellipsis,
    // comparisons (<=, >=, !=, ~=), square root, infinity, dashes, quotes, bullet, Greek (alpha, beta, theta, pi,
    // Delta), subscripts 0 to 2, superscript 2 and 0, triangles (up, down) and the full block
    for (u32 c : {0x2192u, 0x2190u, 0x2191u, 0x2193u, 0x2212u, 0x2026u, 0x2264u, 0x2265u, 0x2260u, 0x2248u, 0x221Au,
                  0x221Eu, 0x2013u, 0x2014u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x2022u, 0x03B1u, 0x03B2u, 0x03B8u,
                  0x03C0u, 0x0394u, 0x2080u, 0x2081u, 0x2082u, 0x00B2u, 0x2070u, 0x25B2u, 0x25BCu, 0x2588u})
        out.push_back(c);

    return out;
}

}  // namespace Host::Overlay
