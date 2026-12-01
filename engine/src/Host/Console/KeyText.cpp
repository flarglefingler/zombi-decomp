// KeyText (source): a key's character on a US keyboard (KeyText.h). Ours.
#include "Console/KeyText.h"

namespace Host::Console {

namespace {

// The Windows virtual keys of the letters and digits are their ASCII codes
constexpr u8 kLetterFirst = 'A';
constexpr u8 kLetterLast = 'Z';
constexpr u8 kDigitFirst = '0';
constexpr u8 kDigitLast = '9';
constexpr u8 kSpace = 0x20;

// A key of the main block that is not a letter or a digit, with what it types plain and with Shift (US layout)
struct Symbol {
    u8 virtualKey;
    char plain;
    char shifted;
};

constexpr Symbol kSymbols[] = {
    {0xBA, ';', ':'},   // VK_OEM_1
    {0xBB, '=', '+'},   // VK_OEM_PLUS
    {0xBC, ',', '<'},   // VK_OEM_COMMA
    {0xBD, '-', '_'},   // VK_OEM_MINUS
    {0xBE, '.', '>'},   // VK_OEM_PERIOD
    {0xBF, '/', '?'},   // VK_OEM_2
    {0xC0, '`', '~'},   // VK_OEM_3
    {0xDB, '[', '{'},   // VK_OEM_4
    {0xDC, '\\', '|'},  // VK_OEM_5
    {0xDD, ']', '}'},   // VK_OEM_6
    {0xDE, '\'', '"'},  // VK_OEM_7
};

// The symbols above the digits, 0 to 9, with Shift
constexpr char kShiftedDigits[] = {')', '!', '@', '#', '$', '%', '^', '&', '*', '('};

}  // namespace

std::string keyText(u8 virtualKey, bool shift) {
    if (virtualKey >= kLetterFirst && virtualKey <= kLetterLast)
        return std::string(1, char(shift ? virtualKey : virtualKey - kLetterFirst + 'a'));
    if (virtualKey >= kDigitFirst && virtualKey <= kDigitLast)
        return std::string(1, shift ? kShiftedDigits[virtualKey - kDigitFirst] : char(virtualKey));
    if (virtualKey == kSpace) return " ";
    for (const Symbol& symbol : kSymbols)
        if (symbol.virtualKey == virtualKey) return std::string(1, shift ? symbol.shifted : symbol.plain);

    return "";
}

}  // namespace Host::Console
