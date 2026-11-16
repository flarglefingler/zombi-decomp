#include "Tools/Fire/fire_number.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/NumberString.h"
#include "FIRe/ActionScript/X87.h"

namespace Host::Tools {

namespace {

using LyN::FIRe::ActionScript::x87::Extended;
using LyN::FIRe::ActionScript::x87::Precision;

Precision precisionOf(int pc) {
    switch (pc) {
        case 24:
            return Precision::Single;
        case 53:
            return Precision::Double;
        default:
            return Precision::Extended;
    }
}

f64 doubleOf(const std::string& hex) {
    const u64 bits = std::strtoull(hex.c_str(), nullptr, 16);
    f64 d;
    std::memcpy(&d, &bits, 8);
    return d;
}

u64 bitsOf(f64 d) {
    u64 b;
    std::memcpy(&b, &d, 8);
    return b;
}

std::string hexBytes(const u8* p, int n) {
    std::string s;
    char b[3];
    for (int i = 0; i < n; i++) {
        std::snprintf(b, sizeof b, "%02x", p[i]);
        s += b;
    }

    return s;
}

std::string unhex(const std::string& s) {
    std::string out;
    if (s == "-") return out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(char(std::strtoul(s.substr(i, 2).c_str(), nullptr, 16)));
    return out;
}

}  // namespace

int fireNumberCheck(const char* file) {
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "can't read %s\n", file);
        return 2;
    }

    std::string line, request;
    int cases = 0, failures = 0, counts[5] = {};
    while (std::getline(in, line)) {
        if (line.compare(0, 4, "out ") != 0) {
            request = line;
            continue;
        }

        std::istringstream rq(request);
        std::string kind;
        int pc = 0;

        rq >> kind >> pc;
        LyN::FIRe::ActionScript::x87::PrecisionScope scope(precisionOf(pc));
        bool ok = false;
        std::string got;
        const std::string want = line.substr(4);

        if (kind == "fmt") {
            std::string bits;
            rq >> bits;
            got = LyN::FIRe::ActionScript::numberToString(doubleOf(bits));
            ok = got == want;
            counts[0]++;
        } else if (kind == "parse") {
            int strict = 0;
            std::string text;
            rq >> strict >> text;
            f64 value = 0;
            const std::string t = unhex(text);
            const bool parsed = LyN::FIRe::ActionScript::parseDecimal(t.c_str(), strict != 0, value);
            char b[64];

            std::snprintf(b, sizeof b, "%d %016llx", parsed ? 1 : 0, (unsigned long long)(parsed ? bitsOf(value) : 0));
            got = b;
            ok = got == want;
            counts[1]++;
        } else if (kind == "op") {
            std::string name, a, b;
            rq >> name >> a >> b;
            const Extended x = Extended::fromDouble(doubleOf(a)), y = Extended::fromDouble(doubleOf(b));
            const Precision p = precisionOf(pc);
            Extended r;

            if (name == "add")
                r = Extended::add(x, y, p);
            else if (name == "sub")
                r = Extended::sub(x, y, p);
            else if (name == "mul")
                r = Extended::mul(x, y, p);
            else
                r = Extended::div(x, y, p);
            u8 ext[10];
            r.toBytes(ext);
            char buf[32];
            std::snprintf(buf, sizeof buf, "%016llx ", (unsigned long long)bitsOf(r.toDouble()));
            got = buf + hexBytes(ext, 10);
            ok = got == want;
            counts[2]++;
        } else if (kind == "scale") {
            int n = 0;
            std::string bits;

            rq >> n >> bits;
            u8 ext[10];
            LyN::FIRe::ActionScript::scale10(n, doubleOf(bits)).toBytes(ext);
            got = hexBytes(ext, 10);
            ok = got == want;
            counts[3]++;
        } else if (kind == "ftol") {
            std::string bits;
            rq >> bits;
            char b[16];
            std::snprintf(b, sizeof b, "%08x",
                          (unsigned)LyN::FIRe::ActionScript::x87::ftol(Extended::fromDouble(doubleOf(bits))));
            got = b;
            ok = got == want;
            counts[4]++;
        } else {
            continue;
        }

        cases++;
        if (!ok) {
            failures++;
            if (failures <= 25)
                std::printf("FAIL %s: got '%s', exe '%s'\n", request.c_str(), got.c_str(), want.c_str());
        }
    }

    std::printf(
        "%d cases against the exe's code (%d formats, %d parses, %d operations, %d scalings, %d truncations), %d differ\n",
        cases, counts[0], counts[1], counts[2], counts[3], counts[4], failures);
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
