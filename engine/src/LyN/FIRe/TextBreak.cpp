#include "FIRe/TextBreak.h"

#include <iterator>

namespace LyN::FIRe {

namespace {

// The exe's tables (0xD0A540.. and 0xD0A708..), sorted lists of UTF-16 code units the breaker
// binary-searches (0xB507F0). 0xD0A540 and 0xD0A708 hold the same 44 codes, 0xD0A688 / 0xD0A868 and
// 0xD0A6D0 / 0xD0A8B0 the same 35 and 28; 0xD0A598 has 119 codes and 0xD0A760 the same with ten
// zeros after them, which the search of 129 entries reads
// clang-format off
constexpr u16 kNoLineEnd[] = {  // 0xD0A708: no line may end after these (opening brackets, signs)
    40, 91, 123, 160, 3852, 3898, 3900, 5787, 8199, 8209, 8218, 8222, 8239, 8261, 8317, 8333, 9001, 12296, 12298,
    12300, 12302, 12304, 12308, 12310, 12312, 12314, 12317, 64830, 65077, 65079, 65081, 65083, 65085, 65087,
    65089, 65091, 65113, 65115, 65117, 65279, 65288, 65339, 65371, 65378};
constexpr u16 kNoLineStart[] = {  // 0xD0A598 (0xD0A760): no line may start with these (closing brackets, marks)
    33, 41, 44, 46, 58, 59, 63, 93, 125, 160, 1417, 3674, 3675, 3852, 3899, 3901, 5788, 6100, 6102, 6103, 6104,
    6105, 6106, 8199, 8209, 8239, 8252, 8260, 8262, 8318, 8334, 9002, 12289, 12290, 12293, 12297, 12299, 12301,
    12303, 12305, 12309, 12311, 12313, 12315, 12316, 12318, 12319, 12353, 12355, 12357, 12359, 12361, 12387,
    12419, 12421, 12423, 12430, 12443, 12444, 12445, 12446, 12449, 12451, 12453, 12455, 12457, 12483, 12515,
    12517, 12519, 12526, 12533, 12534, 12539, 12541, 64831, 65078, 65080, 65082, 65084, 65086, 65088, 65090,
    65092, 65104, 65106, 65108, 65109, 65110, 65111, 65114, 65116, 65118, 65279, 65281, 65289, 65292, 65294,
    65306, 65307, 65311, 65341, 65373, 65377, 65379, 65380, 65381, 65383, 65384, 65385, 65386, 65387, 65388,
    65389, 65390, 65391, 65392, 65438, 65439, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr u16 kPrefixSigns[] = {  // 0xD0A868 (0xD0A688): signs that stay with the digits after them
    45, 36, 43, 92, 163, 164, 165, 177, 2546, 2547, 3647, 6107, 8352, 8353, 8354, 8355, 8356, 8357, 8358, 8360,
    8361, 8362, 8363, 8364, 8365, 8366, 8367, 8470, 8722, 8723, 65129, 65284, 65505, 65509, 65510};
constexpr u16 kSuffixSigns[] = {  // 0xD0A8B0 (0xD0A6D0): signs that stay with the digits before them
    37, 162, 176, 8240, 8241, 8242, 8243, 8244, 8245, 8246, 8247, 8359, 8451, 8457, 8486, 65130, 65285, 65504,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
// clang-format on

// 0xB507F0: a binary search of the first `count` entries (the exe's reads the table as it lies)
bool inTable(const u16* table, u32 count, u16 c) {
    int hi = int(count) - 1, lo = 0;
    while (lo <= hi) {
        const int mid = (hi + lo) >> 1;
        if (c == table[mid]) return true;
        if (c < table[mid])
            hi = mid - 1;
        else
            lo = mid + 1;
    }
    return false;
}

// 0xB028D0: Arabic, Syriac and Arabic presentation forms
bool isArabic(u16 c) {
    return (c >= 0x600 && c <= 0x6ff) || (c >= 0x750 && c <= 0x77f) || (c >= 0xfb50 && c <= 0xfdff) ||
           (c >= 0xfe70 && c <= 0xfeff);
}

// 0xB02A10: not Arabic and not one of ! . ?
bool joinsBreak(u16 c) { return !isArabic(c) && c != 0x21 && c != 0x2e && c != 0x3f; }

// The breakers' "both are Latin, Greek, Cyrillic or Hebrew" tests: the first character below 0x500,
// in 0x530..(limit) or 0x1E00..0x22FF (wrapped as a 16-bit sum); the second below 0x500, in 0x530..(limit)
// or 0x1E00..0x22FF. `limit` is 0x700 in 0xB50840, 0x600 in 0xB509F0 and 0xB506E0
bool latinFirst(u16 c, u16 limit) { return c < 0x500 || (c > 0x52f && c < limit) || u16(c + 0xe200) < 0x500; }
bool latinSecond(u16 c, u16 limit) { return c < 0x500 || (c > 0x52f && c < limit) || (c > 0x1dff && c < 0x2300); }

bool isDigit(u16 c) { return u16(c - 0x30) < 10; }

// 0xB50970: the East Asian line breaking (kinsoku): no break after an opening bracket, before a
// closing mark, between a sign and its digits
bool eastAsianBreak(u16 c, u16 n) {
    if (inTable(kNoLineEnd, 0x2c, c)) return false;
    if (inTable(kNoLineStart, 0x77, n)) return false;
    if (isDigit(n) && inTable(kPrefixSigns, 0x23, c)) return false;
    if (isDigit(c) && inTable(kSuffixSigns, 0x1c, n)) return false;
    return true;
}

// 0xB506E0: a break between two characters outside the Latin range
bool otherScriptBreak(u16 c, u16 n) {
    if (latinFirst(c, 0x600) && latinSecond(n, 0x600)) return c == 0x20 || c == 0x2d || n == 0x20 || n == 0x2d;
    if (inTable(kNoLineEnd, 0x2c, c)) return false;
    if (inTable(kNoLineStart, 0x81, n)) return false;
    if (isDigit(n) && inTable(kPrefixSigns, 0x23, c)) return false;
    if (isDigit(c) && inTable(kSuffixSigns, 0x1c, n)) return false;
    return true;
}

}  // namespace

bool breakFirstSearch(char32_t cc, char32_t nn) {
    const u16 c = u16(cc), n = u16(nn);
    if (latinFirst(c, 0x700) && latinSecond(n, 0x700)) return c == 0x2d || c == 0x20 || n == 0x20 || c == 9 || n == 9;
    if (!isArabic(c) && !isArabic(n)) return eastAsianBreak(c, n);
    return joinsBreak(c) || joinsBreak(n);
}

bool breakBetween(char32_t cc, char32_t nn, bool complex) {
    const u16 c = u16(cc), n = u16(nn);
    if (!complex) return c == 0x20 || c == 0x2d;
    if (latinFirst(c, 0x600) && latinSecond(n, 0x600)) return c == 0x20 || c == 0x2d || n == 0x20;
    if (!isArabic(c) && !isArabic(n)) return otherScriptBreak(c, n);
    return joinsBreak(c) || joinsBreak(n);
}

}  // namespace LyN::FIRe
