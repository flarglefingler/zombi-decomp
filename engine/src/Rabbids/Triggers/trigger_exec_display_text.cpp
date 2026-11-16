// sharedLib::TriggerExec's Exec_DisplayText (0x1001B610 -> 0x1001F880): a script's text on the
// screen for a while (docs/gameplay/flow/scripts.md 2, Exec_DisplayText).

#include <bit>
#include <string>

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

namespace {
// The SCR stock (0x1001F880): the viewport at +0 and the time at +0x14; it carries no text
constexpr size_t kStockViewport = 0x00, kStockTime = 0x14;

// DisplayParams' m_StringToDisplay is UTF-16 in the file; the view hands it back as UTF-8
std::u16string wide(const std::string& utf8) {
    std::u16string out;
    for (size_t i = 0; i < utf8.size();) {
        const u8 c = u8(utf8[i]);
        u32 cp = c;
        size_t extra = 0;

        if (c >= 0xF0) {
            cp = c & 0x07;
            extra = 3;
        } else if (c >= 0xE0) {
            cp = c & 0x0F;
            extra = 2;
        } else if (c >= 0xC0) {
            cp = c & 0x1F;
            extra = 1;
        }

        for (size_t k = 1; k <= extra && i + k < utf8.size(); ++k) cp = (cp << 6) | (u8(utf8[i + k]) & 0x3F);
        i += extra + 1;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(char16_t(0xD800 + (cp >> 10)));
            out.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(char16_t(cp));
        }
    }

    return out;
}
}  // namespace

i32 displayText(ai::Model*, const reflx::MethodParams* p) {
    // 0x1001B610 -> 0x1001F880, DisplayParams (0x42312DD8, 0xC bytes, registration 0x10025A30):
    // m_Display +0 (an integer: the viewport), m_StringToDisplay +4, m_timedisplay +8 (a float). The SCR
    // stock gives the viewport and the time and no text (an empty one); without parameters 0. The text
    // goes to the screen's middle (0.5, 0.5, 0) through STR_DisplayViewport_W for that many seconds,
    // whose number STR_InsText_W takes to put "/jxcyc//S2.0/" (centred both ways, scale 2) in front of
    // it. Always 1.
    i32 viewport = 0;
    u32 timeBits = 0;
    std::u16string text;

    if (const auto stock = methodStock(p); !stock.empty()) {
        viewport = i32(stockWord(stock, kStockViewport));
        timeBits = stockWord(stock, kStockTime);
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        viewport = v->i32Field("m_Display").value_or(0);
        text = wide(v->stringField("m_StringToDisplay").value_or(std::string{}));
        timeBits = std::bit_cast<u32>(v->f32Field("m_timedisplay").value_or(0.0f));
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const core::Vec3 middle{0.5f, 0.5f, 0.0f};
    const i64 number = ai.STR_DisplayViewport_W(text.c_str(), &middle, i64(timeBits), i64(viewport));

    ai.STR_InsText_W(number, 0, u"/jxcyc//S2.0/");
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
