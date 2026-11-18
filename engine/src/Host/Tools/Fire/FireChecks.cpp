#include "Tools/Fire/FireChecks.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "FIRe/ActionScript/NumberString.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/X87.h"
#include "FIRe/Draw.h"
#include "FIRe/Matrix.h"
#include "FIRe/Tessellation/Edge.h"
#include "FIRe/Tessellation/Fix16Math.h"
#include "FIRe/Tessellation/Mesh.h"
#include "FIRe/Tessellation/Stroke.h"

// FireChecks (source): the golden-file checks of zd_fire, run on cases that ZOMBI.exe's own code produced under an
// x86 emulator (docs/formats/fire.md 8.7 to 8.13).
//   fireMatrixCheck   (--matrix-check)  16.16 matrices: concatenation, inverse, points, stage matrix, scale/rotation
//   fireNumberCheck   (--number-check)  the ActionScript number formatter and parser, x87 arithmetic at 3 precisions
//   fireRampCheck     (--ramp-check)    the gradient ramp's size and texels; fireRampPrint (--ramp) prints one ramp
//   fireTessCheck     (--tess-check)    the tessellator: fills, strokes and the scale routines, and its branch coverage
// Each reads the golden file, runs the engine's code on the same inputs and counts the cases that differ.
// Was: fire_matrix.cpp, fire_number.cpp, fire_ramp.cpp, fire_tess.cpp.

namespace Host::Tools {

namespace {

using LyN::FIRe::ActionScript::x87::Extended;
using LyN::FIRe::ActionScript::x87::Precision;

// ---- the golden files' shape ----

// A golden file's line "out <result>" holds the exe's result for the request line before it
constexpr size_t kOutPrefixLength = 4;

// How many failing cases a check prints (the others are only counted)
constexpr int kMaxPrintedFailures = 25;       // the matrix and number checks
constexpr int kMaxPrintedFailuresShort = 20;  // the ramp and tessellation checks

// ---- the x87 precision control, as the golden files give it ----

// The mantissa width a request names: 24 bits is the single precision, 53 the double, any other the extended
constexpr int kSinglePrecisionBits = 24;
constexpr int kDoublePrecisionBits = 53;

// An 80-bit extended value, as the golden files write it (ten bytes)
constexpr int kExtendedBytes = 10;

// ---- FNV-1a over the 32-bit words, as the generator hashes the exe's output ----

constexpr u64 kFnvOffsetBasis = 0xCBF29CE484222325ull;
constexpr u64 kFnvPrime = 0x100000001B3ull;
constexpr int kBytesPerWord = 4;

// ---- helpers shared by the checks ----

Precision precisionOfControlWord(int precisionBits) {
    switch (precisionBits) {
        case kSinglePrecisionBits:
            return Precision::Single;
        case kDoublePrecisionBits:
            return Precision::Double;
        default:
            return Precision::Extended;
    }
}

f64 doubleOf(const std::string& hex) {
    const u64 bits = std::strtoull(hex.c_str(), nullptr, 16);
    f64 value;
    std::memcpy(&value, &bits, sizeof value);

    return value;
}

u64 doubleBits(f64 value) {
    u64 bits;
    std::memcpy(&bits, &value, sizeof bits);

    return bits;
}

u32 floatBits(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof bits);

    return bits;
}

u64 hashWords(const std::vector<u32>& words) {
    u64 hash = kFnvOffsetBasis;
    for (u32 word : words) {
        for (int i = 0; i < kBytesPerWord; i++) {
            hash ^= (word >> (8 * i)) & 0xFF;
            hash *= kFnvPrime;
        }
    }

    return hash;
}

}  // namespace

// ================================ the matrix check ================================

namespace {

// The kinds of case a matrix golden file holds, in the order the summary line counts them
enum MatrixCase {
    CaseConcatenation,
    CaseInverse,
    CasePoint,
    CaseVector,
    CaseStageMatrix,
    CaseScaleRefresh,
    CaseScaleSet,
    CaseKindCount,
};

// The ActionScript property numbers a "script" request sets (_xscale, _yscale, _rotation)
constexpr int kPropertyXScale = 2;
constexpr int kPropertyYScale = 3;
constexpr int kPropertyRotation = 10;

// One word of a request, written in hex
i32 hexWord(std::istringstream& stream) {
    std::string token;
    stream >> token;

    return i32(u32(std::strtoul(token.c_str(), nullptr, 16)));
}

LyN::FIRe::Matrix readMatrix(std::istringstream& stream) {
    LyN::FIRe::Matrix matrix;
    matrix.a = hexWord(stream);
    matrix.b = hexWord(stream);
    matrix.c = hexWord(stream);
    matrix.d = hexWord(stream);
    matrix.tx = hexWord(stream);
    matrix.ty = hexWord(stream);

    return matrix;
}

// The words as the golden file prints them: 8 hex digits each, a space between
std::string wordsText(const std::vector<i32>& words) {
    std::string text;
    char piece[16];
    for (size_t i = 0; i < words.size(); i++) {
        std::snprintf(piece, sizeof piece, i ? " %08x" : "%08x", u32(words[i]));
        text += piece;
    }

    return text;
}

std::vector<i32> matrixWords(const LyN::FIRe::Matrix& matrix) {
    return {matrix.a, matrix.b, matrix.c, matrix.d, matrix.tx, matrix.ty};
}

std::string bitsText(f64 value) {
    char text[24];
    std::snprintf(text, sizeof text, "%016llx", (unsigned long long)doubleBits(value));

    return text;
}

std::string hex32(i32 value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", u32(value));

    return text;
}

}  // namespace

int fireMatrixCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "can't read %s\n", file);
        return 2;
    }

    std::string line;
    std::string request;
    int cases = 0;
    int failures = 0;
    int counts[CaseKindCount] = {};
    while (std::getline(in, line)) {
        if (line.compare(0, kOutPrefixLength, "out ") != 0) {
            request = line;
            continue;
        }

        std::istringstream requestStream(request);
        std::string kind;
        requestStream >> kind;

        std::string got;
        const std::string want = line.substr(kOutPrefixLength);
        if (kind == "mul") {
            const LyN::FIRe::Matrix left = readMatrix(requestStream);
            const LyN::FIRe::Matrix right = readMatrix(requestStream);
            got = wordsText(matrixWords(LyN::FIRe::Matrix::concat(left, right)));
            counts[CaseConcatenation]++;
        } else if (kind == "inv") {
            got = wordsText(matrixWords(readMatrix(requestStream).inverse()));
            counts[CaseInverse]++;
        } else if (kind == "pt" || kind == "vec") {
            const LyN::FIRe::Matrix matrix = readMatrix(requestStream);
            const i32 x = hexWord(requestStream);
            const i32 y = hexWord(requestStream);
            i32 outX = 0;
            i32 outY = 0;

            if (kind == "pt") {
                matrix.apply(x, y, outX, outY);
                counts[CasePoint]++;
            } else {
                matrix.applyVector(x, y, outX, outY);
                counts[CaseVector]++;
            }

            got = wordsText({outX, outY});
        } else if (kind == "stage") {
            LyN::FIRe::StageRect stage;
            LyN::FIRe::StageRect display;
            stage.xMin = hexWord(requestStream);
            stage.xMax = hexWord(requestStream);
            stage.yMin = hexWord(requestStream);
            stage.yMax = hexWord(requestStream);
            display.xMin = hexWord(requestStream);
            display.xMax = hexWord(requestStream);
            display.yMin = hexWord(requestStream);
            display.yMax = hexWord(requestStream);

            u32 shift = 0;
            u32 mode = 0;
            requestStream >> shift >> mode;
            const LyN::FIRe::Matrix user = readMatrix(requestStream);
            got = wordsText(matrixWords(LyN::FIRe::computeStageMatrix(stage, display, shift, mode, user)));
            counts[CaseStageMatrix]++;
        } else if (kind == "refresh") {
            LyN::FIRe::Matrix matrix;
            matrix.a = hexWord(requestStream);
            matrix.b = hexWord(requestStream);
            matrix.c = hexWord(requestStream);
            matrix.d = hexWord(requestStream);

            const LyN::FIRe::ScaleRotation scaleRotation = LyN::FIRe::scaleRotationOf(matrix);
            got = bitsText(scaleRotation.xscale) + " " + bitsText(scaleRotation.yscale) + " " +
                  bitsText(scaleRotation.rotation) + " " + hex32(scaleRotation.rotation16) + " " +
                  hex32(scaleRotation.yRotation16);
            counts[CaseScaleRefresh]++;
        } else if (kind == "script") {
            int precisionBits = 0;
            int property = 0;
            std::string xscaleBits;
            std::string yscaleBits;
            std::string rotationBits;
            std::string valueBits;

            requestStream >> precisionBits >> property >> xscaleBits >> yscaleBits >> rotationBits;
            LyN::FIRe::ScaleRotation scaleRotation;
            scaleRotation.xscale = doubleOf(xscaleBits);
            scaleRotation.yscale = doubleOf(yscaleBits);
            scaleRotation.rotation = doubleOf(rotationBits);
            scaleRotation.rotation16 = hexWord(requestStream);
            scaleRotation.yRotation16 = hexWord(requestStream);
            requestStream >> valueBits;

            if (property == kPropertyXScale) scaleRotation.xscale = doubleOf(valueBits);
            if (property == kPropertyYScale) scaleRotation.yscale = doubleOf(valueBits);
            if (property == kPropertyRotation) scaleRotation.rotation = doubleOf(valueBits);

            LyN::FIRe::ActionScript::x87::PrecisionScope scope(precisionOfControlWord(precisionBits));
            const LyN::FIRe::Matrix matrix = LyN::FIRe::matrixFromScaleRotation(LyN::FIRe::Matrix{}, scaleRotation);
            got = wordsText({matrix.a, matrix.b, matrix.c, matrix.d}) + " " + bitsText(scaleRotation.xscale) + " " +
                  bitsText(scaleRotation.yscale) + " " + bitsText(scaleRotation.rotation);
            counts[CaseScaleSet]++;
        } else {
            continue;
        }

        cases++;
        if (got != want) {
            failures++;
            if (failures <= kMaxPrintedFailures)
                std::printf("FAIL %s: got '%s', exe '%s'\n", request.c_str(), got.c_str(), want.c_str());
        }
    }

    std::printf("matrix check: %d cases (%d concatenations, %d inverses, %d points, %d vectors, %d stage matrices, "
                "%d scale refreshes, %d scale sets), %d differ\n",
                cases, counts[CaseConcatenation], counts[CaseInverse], counts[CasePoint], counts[CaseVector],
                counts[CaseStageMatrix], counts[CaseScaleRefresh], counts[CaseScaleSet], failures);

    return failures ? 1 : 0;
}

// ================================ the number check ================================

namespace {

// The kinds of case a number golden file holds, in the order the summary line counts them
enum NumberCase {
    CaseFormat,
    CaseParse,
    CaseOperation,
    CaseScaling,
    CaseTruncation,
    CaseNumberKindCount,
};

// The result's text of a "parse" request: "<parsed 0/1> <the double's bits, 16 hex digits>" (at most 64 characters)
constexpr size_t kParseResultSize = 64;

std::string hexBytes(const u8* bytes, int count) {
    std::string text;
    char piece[3];
    for (int i = 0; i < count; i++) {
        std::snprintf(piece, sizeof piece, "%02x", bytes[i]);
        text += piece;
    }

    return text;
}

// A parse request's text is hex bytes ("-" for the empty text)
std::string unhex(const std::string& hex) {
    std::string text;
    if (hex == "-") return text;

    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        text.push_back(char(std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16)));

    return text;
}

}  // namespace

int fireNumberCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "can't read %s\n", file);
        return 2;
    }

    std::string line;
    std::string request;
    int cases = 0;
    int failures = 0;
    int counts[CaseNumberKindCount] = {};
    while (std::getline(in, line)) {
        if (line.compare(0, kOutPrefixLength, "out ") != 0) {
            request = line;
            continue;
        }

        std::istringstream requestStream(request);
        std::string kind;
        int precisionBits = 0;

        requestStream >> kind >> precisionBits;
        LyN::FIRe::ActionScript::x87::PrecisionScope scope(precisionOfControlWord(precisionBits));
        bool ok = false;
        std::string got;
        const std::string want = line.substr(kOutPrefixLength);

        if (kind == "fmt") {
            std::string valueBits;
            requestStream >> valueBits;
            got = LyN::FIRe::ActionScript::numberToString(doubleOf(valueBits));
            ok = got == want;
            counts[CaseFormat]++;
        } else if (kind == "parse") {
            int strict = 0;
            std::string hexText;
            requestStream >> strict >> hexText;

            f64 value = 0;
            const std::string decoded = unhex(hexText);
            const bool parsed = LyN::FIRe::ActionScript::parseDecimal(decoded.c_str(), strict != 0, value);
            char result[kParseResultSize];

            std::snprintf(result, sizeof result, "%d %016llx", parsed ? 1 : 0,
                          (unsigned long long)(parsed ? doubleBits(value) : 0));
            got = result;
            ok = got == want;
            counts[CaseParse]++;
        } else if (kind == "op") {
            std::string name;
            std::string leftBits;
            std::string rightBits;

            requestStream >> name >> leftBits >> rightBits;

            const Extended left = Extended::fromDouble(doubleOf(leftBits));
            const Extended right = Extended::fromDouble(doubleOf(rightBits));
            const Precision precision = precisionOfControlWord(precisionBits);
            Extended result;

            if (name == "add")
                result = Extended::add(left, right, precision);
            else if (name == "sub")
                result = Extended::sub(left, right, precision);
            else if (name == "mul")
                result = Extended::mul(left, right, precision);
            else
                result = Extended::div(left, right, precision);

            u8 extendedBytes[kExtendedBytes];
            result.toBytes(extendedBytes);
            char buffer[32];
            std::snprintf(buffer, sizeof buffer, "%016llx ", (unsigned long long)doubleBits(result.toDouble()));
            got = buffer + hexBytes(extendedBytes, kExtendedBytes);
            ok = got == want;
            counts[CaseOperation]++;
        } else if (kind == "scale") {
            int exponent = 0;
            std::string valueBits;

            requestStream >> exponent >> valueBits;
            u8 extendedBytes[kExtendedBytes];
            LyN::FIRe::ActionScript::scale10(exponent, doubleOf(valueBits)).toBytes(extendedBytes);
            got = hexBytes(extendedBytes, kExtendedBytes);
            ok = got == want;
            counts[CaseScaling]++;
        } else if (kind == "ftol") {
            std::string valueBits;
            requestStream >> valueBits;

            char result[16];
            std::snprintf(result, sizeof result, "%08x",
                          (unsigned)LyN::FIRe::ActionScript::x87::ftol(Extended::fromDouble(doubleOf(valueBits))));
            got = result;
            ok = got == want;
            counts[CaseTruncation]++;
        } else {
            continue;
        }

        cases++;
        if (!ok) {
            failures++;
            if (failures <= kMaxPrintedFailures)
                std::printf("FAIL %s: got '%s', exe '%s'\n", request.c_str(), got.c_str(), want.c_str());
        }
    }

    std::printf("%d cases against the exe's code (%d formats, %d parses, %d operations, %d scalings, %d truncations), "
                "%d differ\n",
                cases, counts[CaseFormat], counts[CaseParse], counts[CaseOperation], counts[CaseScaling],
                counts[CaseTruncation], failures);

    return failures ? 1 : 0;
}

// ================================ the ramp check ================================

namespace {

// A gradient's stops: a ratio is two hex digits, "-" stands for no stops
constexpr size_t kRatioHexDigits = 2;

// The golden's status for a ramp whose texture size the exe gives as 0 or over 0x1000: no texels were made
// (tools/fire_ramp_golden.py), so only the size is compared
constexpr i32 kStatusNoTexels = -99;

// The texels fireRampPrint lists at most, and how many it puts on one line
constexpr size_t kMaxTexelsPrinted = 4096;
constexpr size_t kTexelsPerLine = 8;

bool parseKey(u32 mode, const std::string& ratios, const std::vector<std::string>& colors,
              LyN::FIRe::GradientKey& key) {
    key = LyN::FIRe::GradientKey{};
    key.mode = u8(mode);

    const size_t stopCount = ratios == "-" ? 0 : ratios.size() / kRatioHexDigits;
    if (stopCount > LyN::FIRe::GradientKey::kMaxStops || colors.size() != stopCount) return false;

    key.count = u8(stopCount);
    for (auto& stop : key.rgba)
        stop[3] = 255;  // the unused stops, as tag 250's reader leaves them (0xAE3FD0: 0xFF000000)
    for (size_t i = 0; i < stopCount; i++) {
        key.ratio[i] = u8(std::strtoul(ratios.substr(i * kRatioHexDigits, kRatioHexDigits).c_str(), nullptr, 16));

        const u32 color = u32(std::strtoul(colors[i].c_str(), nullptr, 16));
        key.rgba[i][0] = u8(color >> 24);
        key.rgba[i][1] = u8(color >> 16);
        key.rgba[i][2] = u8(color >> 8);
        key.rgba[i][3] = u8(color);
    }

    return true;
}

}  // namespace

int fireRampCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "can't read %s\n", file);
        return 2;
    }

    std::string line;
    LyN::FIRe::GradientKey key;
    int cases = 0;
    int failures = 0;
    int radial = 0;
    int linear = 0;
    int refused = 0;
    bool haveKey = false;
    while (std::getline(in, line)) {
        std::istringstream lineStream(line);
        std::string tag;
        lineStream >> tag;
        if (tag == "ramp") {
            u32 mode = 0;
            u32 count = 0;
            std::string ratios;

            lineStream >> mode >> count >> ratios;

            std::vector<std::string> colors;
            for (std::string color; lineStream >> color;)
                if (color != "-") colors.push_back(color);

            haveKey = parseKey(mode, ratios, colors, key);
        } else if (tag == "out" && haveKey) {
            u32 width = 0;
            u32 height = 0;
            i32 status = 0;
            std::string hash;

            lineStream >> width >> height >> status >> hash;
            cases++;

            LyN::FIRe::GradientRamp ramp = LyN::FIRe::makeGradientRamp(key);
            const u64 expected = std::strtoull(hash.c_str(), nullptr, 16);
            const bool sizeOk = ramp.width == width && ramp.height == height;
            const bool texelsOk =
                status == kStatusNoTexels || (ramp.refused == (status != 0) && hashWords(ramp.pixels) == expected);

            if (key.mode)
                radial++;
            else
                linear++;

            if (ramp.refused) refused++;
            if (!sizeOk || !texelsOk) {
                failures++;
                if (failures <= kMaxPrintedFailuresShort)
                    std::printf("FAIL case %d (mode %u, %u stops): size %ux%u vs %ux%u, texels %s\n", cases, key.mode,
                                key.count, ramp.width, ramp.height, width, height, texelsOk ? "match" : "differ");
            }

            haveKey = false;
        }
    }

    std::printf("%d ramps (%d linear, %d radial, %d refused) against the exe's code, %d differ\n", cases, linear,
                radial, refused, failures);
    return failures ? 1 : 0;
}

// argv: <mode> <ratios hex> then the stops' colours
int fireRampPrint(int argc, char** argv) {
    if (argc < 2) return 2;

    std::vector<std::string> colors;
    for (int i = 2; i < argc; i++) colors.push_back(argv[i]);

    LyN::FIRe::GradientKey key;
    if (!parseKey(u32(std::atoi(argv[0])), argv[1], colors, key)) return 2;

    const LyN::FIRe::GradientRamp ramp = LyN::FIRe::makeGradientRamp(key);
    std::printf("%ux%u%s\n", ramp.width, ramp.height, ramp.refused ? " refused" : "");
    for (size_t i = 0; i < ramp.pixels.size() && i < kMaxTexelsPrinted; i++)
        std::printf("%08x%c", ramp.pixels[i], (i % kTexelsPerLine == kTexelsPerLine - 1) ? '\n' : ' ');

    std::printf("\n");

    return 0;
}

// ================================ the tessellation check ================================

namespace {

using namespace LyN::FIRe::Tessellation;

// A matrix in a "mscale" or "stroke" request: the four words a, b, c, d
constexpr int kMatrixWords = 4;

// Counts the cases and the failures of the run, and prints the first failures
struct Counter {
    int cases = 0;
    int failures = 0;

    void fail(const std::string& what) {
        failures++;
        if (failures <= kMaxPrintedFailuresShort) std::printf("FAIL %s\n", what.c_str());
    }
};

// "<count> <x0> <y0>" and then count - 1 nodes of "<cx> <cy> <ex> <ey>"
Path readPath(std::istringstream& stream) {
    int nodeCount = 0;
    Path path;
    stream >> nodeCount >> path.x0 >> path.y0;
    for (int i = 1; i < nodeCount; i++) {
        PathNode node;
        stream >> node.cx >> node.cy >> node.ex >> node.ey;
        path.nodes.push_back(node);
    }

    return path;
}

}  // namespace

// One function on purpose (about 190 lines): cutting the "fills" and "stroke" arms and the coverage list into
// functions made the compiler inline them into this one with another stack frame and register assignment, which
// cleanup_asm_compare.py reports as a differing function, so the arms stay here.
int fireTessCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::printf("fire-tess-check: can't open %s\n", file);
        return 1;
    }

    Counter counter;
    std::string line;
    std::vector<std::string> pending;
    while (std::getline(in, line)) pending.push_back(line);

    size_t lineIndex = 0;
    while (lineIndex < pending.size()) {
        std::istringstream stream(pending[lineIndex]);
        std::string tag;
        stream >> tag;
        if (tag.empty() || tag[0] == '#') {
            lineIndex++;
            continue;
        }

        long long first = 0;
        long long second = 0;
        long long fourth = 0;
        long long expected = 0;

        if (tag == "isqrt") {
            stream >> first >> expected;
            counter.cases++;
            if (isqrt(u32(first)) != u32(expected)) counter.fail(Gear::format("isqrt %lld", first));
            lineIndex++;
        } else if (tag == "mscale") {
            long long third;
            stream >> first >> second >> third >> fourth >> expected;

            const i32 matrix[kMatrixWords] = {i32(first), i32(second), i32(third), i32(fourth)};
            counter.cases++;
            if (matrixScale(matrix) != u32(expected))
                counter.fail(Gear::format("mscale %lld %lld %lld %lld", first, second, third, fourth));

            lineIndex++;
        } else if (tag == "exp") {
            stream >> first >> second >> expected;
            counter.cases++;
            if (scaleExponent(i32(first), i32(second)) != int(expected))
                counter.fail(Gear::format("exp %lld %lld", first, second));

            lineIndex++;
        } else if (tag == "at") {
            stream >> first >> second >> expected;
            counter.cases++;
            if (scaleAtExponent(i32(second), int(first)) != i32(expected))
                counter.fail(Gear::format("at %lld %lld", first, second));

            lineIndex++;
        } else if (tag == "inv") {
            stream >> first >> expected;
            counter.cases++;
            if (inverseScale(i32(first)) != u32(expected)) counter.fail(Gear::format("inv %lld", first));

            lineIndex++;
        } else if (tag == "fills") {
            long long scale = 0;
            long long count = 0;
            stream >> scale >> count;

            std::vector<FillPaths> fills;
            std::vector<u64> expectedHash;
            std::vector<size_t> expectedSize;
            const std::string head = pending[lineIndex++];
            while (lineIndex < pending.size()) {
                std::istringstream lineStream(pending[lineIndex]);
                std::string lineTag;
                lineStream >> lineTag;
                if (lineTag == "fill") {
                    int flags = 0;
                    int pathCount = 0;
                    lineStream >> flags >> pathCount;
                    fills.emplace_back();
                    fills.back().flags = u8(flags);
                } else if (lineTag == "path") {
                    fills.back().paths.push_back(readPath(lineStream));
                } else if (lineTag == "out") {
                    size_t size;
                    std::string hash;
                    lineStream >> size >> hash;
                    expectedSize.push_back(size);
                    expectedHash.push_back(std::stoull(hash, nullptr, 16));
                } else {
                    break;
                }

                lineIndex++;
            }

            counter.cases++;
            const auto triangles = tessellateFills(fills, u32(scale));
            std::vector<std::vector<u32>> mine;
            for (const auto& fillTriangles : triangles) {
                if (fillTriangles.empty()) continue;

                std::vector<u32> bits;
                for (f32 value : fillTriangles) bits.push_back(floatBits(value));

                mine.push_back(std::move(bits));
            }

            bool ok = mine.size() == expectedHash.size();
            for (size_t k = 0; ok && k < mine.size(); k++)
                ok = mine[k].size() == expectedSize[k] && hashWords(mine[k]) == expectedHash[k];

            if (!ok) counter.fail(head);
        } else if (tag == "stroke") {
            long long width = 0;
            long long nodes = 0;
            long long third;
            i32 matrix[kMatrixWords];
            std::string hash;

            stream >> width >> first >> second >> third >> fourth >> nodes >> hash;
            matrix[0] = i32(first);
            matrix[1] = i32(second);
            matrix[2] = i32(third);
            matrix[3] = i32(fourth);

            FillPaths record;
            const std::string head = pending[lineIndex++];
            while (lineIndex < pending.size()) {
                std::istringstream lineStream(pending[lineIndex]);
                std::string lineTag;
                lineStream >> lineTag;
                if (lineTag != "path") break;

                record.paths.push_back(readPath(lineStream));
                lineIndex++;
            }

            counter.cases++;
            Arena arena;
            EdgeNode* oldest = strokeEdges(arena, matrix, record, u16(width));
            std::vector<EdgeNode*> chain;

            for (EdgeNode* edge = oldest; edge; edge = edge->order) chain.push_back(edge);
            std::reverse(chain.begin(), chain.end());  // the exe's list, newest first

            std::vector<u32> words;
            for (const EdgeNode* edge : chain) {
                words.insert(words.end(),
                             {u32(edge->x0), u32(edge->y0), u32(edge->cx), u32(edge->cy), u32(edge->x1), u32(edge->y1),
                              u32(edge->straight), u32(edge->level), u32(u8(edge->direction))});
            }

            if (chain.size() != size_t(nodes) || hashWords(words) != std::stoull(hash, nullptr, 16)) counter.fail(head);
        } else {
            lineIndex++;
        }
    }

    std::printf("fire-tess-check: %d cases, %d differences\n", counter.cases, counter.failures);
    std::printf("branches reached by the cases:\n%s", coverage().describe().c_str());

    // the branches the nine movies' shapes reach (zd_fire --tess-all --tess-coverage, the regression's
    // fire_tess_reached) must be among the cases'
    const Coverage& reached = coverage();
    const struct {
        const char* name;
        u64 count;
    } required[] = {
        {"halvings", reached.halvings},
        {"clampedControls", reached.clampedControls},
        {"flatCurves", reached.flatCurves},
        {"swappedEdges", reached.swappedEdges},
        {"flushes", reached.flushes},
        {"windingFlushes", reached.windingFlushes},
        {"startFlushes", reached.startFlushes},
        {"endFlushes", reached.endFlushes},
        {"orderFlushes", reached.orderFlushes},
        {"resorts", reached.resorts},
        {"bandsExtended", reached.bandsExtended},
        {"bandsContinued", reached.bandsContinued},
        {"regionsNew", reached.regionsNew},
        {"turnRounds", reached.turnRounds},
        {"hairlineFans", reached.hairlineFans},
        {"strokes", reached.strokes},
        {"strokeLines", reached.strokeLines},
        {"strokeHinted", reached.strokeHinted},
        {"joinArcs", reached.joinArcs},
        {"joinLines", reached.joinLines},
        {"capsOpen", reached.capsOpen},
        {"pathsClosed", reached.pathsClosed},
    };

    for (const auto& branch : required) {
        if (branch.count == 0) {
            std::printf("FAIL the movies reach %s and no case does\n", branch.name);
            counter.failures++;
        }
    }

    return counter.failures ? 1 : 0;
}

}  // namespace Host::Tools
