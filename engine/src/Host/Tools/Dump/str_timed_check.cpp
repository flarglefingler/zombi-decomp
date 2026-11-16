#include "str_timed_check.h"

#include <bit>
#include <optional>
#include <vector>
#include <cstdio>

#include "Gear/Math/Math.h"
#include "Strings/FontData.h"
#include "Strings/Layout.h"
#include "Strings/StringNatives.h"
#include "Strings/StringSystem.h"

namespace Host::Tools {

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

u32 bits(f32 seconds) { return std::bit_cast<u32>(seconds); }

}  // namespace

int strTimedCheck() {
    // The STR store's timed entries (0x517C30 stores the display's option as the entry's time, +0x18;
    // 0x4AAF70 counts it down by each frame's dt and releases the entry one frame late, 0x4AA9A0 drawing
    // it once more) and the handle STR_DisplayViewport_W (0x6758F0) returns
    LyN::Strings::System& store = LyN::Strings::system();
    store.reset();
    const Gear::Vec3 middle{0.5f, 0.5f, 0.0f};

    // A two second text, drawn while its time lasts and once more in the frame it runs out
    const i64 timed = LyN::Strings::STR_DisplayViewport_W(u"HI", &middle, i64(bits(2.0f)), 0);
    expect(timed == 0, "the first display takes slot 0");
    int frames = 0;
    while (store.entry(i32(timed)) && frames < 1000) {
        store.tick(1.0f / 60.0f);
        frames++;
    }

    const LyN::Strings::Entry& slot = store.entries()[size_t(timed)];
    expect(frames == 120 || frames == 121, "2 s at 60 fps runs out in the 120th or 121st count");
    expect(!slot.displayed && slot.expiring, "the entry in its last frame is no longer in use but is drawn once more");

    // It is laid out in that frame, as the render draws it (the menu pointer and the minimap's dots live
    // no longer: a layout of an entry that is not "in use" would draw none of them), and not after
    std::vector<std::optional<LyN::Strings::GlyphSource>> fonts(1);
    fonts[0].emplace();
    fonts[0]->width = fonts[0]->height = 16;
    fonts[0]->textureKey = 1;
    for (auto& uv : fonts[0]->uv) uv = {0.0f, 0.1f, 0.0f, 0.1f};
    expect(LyN::Strings::layout(slot, fonts, 1280, 720).glyphs.size() == 2,
           "the entry in its last frame is laid out (HI: 2 glyphs)");
    store.tick(1.0f / 60.0f);
    expect(!slot.displayed && !slot.expiring, "the next count clears it");
    expect(LyN::Strings::layout(slot, fonts, 1280, 720).glyphs.empty(), "and laid out no more");

    // The menu pointer: 1e-5 s, gone after its first count, its slot taken again at once
    const i64 pointer = LyN::Strings::STR_DisplayViewport_W(u"/FFFFFFFF/+", &middle, 0x3727C5AC, 0);
    expect(pointer == 0, "a free slot is taken again");
    store.tick(1.0f / 60.0f);
    expect(store.entries()[size_t(pointer)].expiring, "1e-5 s is spent by one count");
    const i64 next = LyN::Strings::STR_DisplayViewport_W(u"/FFFFFFFF/+", &middle, 0x3727C5AC, 0);
    expect(next == 0, "an expired entry's slot is free for the next frame's display");

    // A negative time stays; a zero dt counts nothing
    const i64 stays = LyN::Strings::STR_DisplayViewport_W(u"STAY", &middle, i64(bits(-1.0f)), 0);
    for (int i = 0; i < 600; i++) store.tick(1.0f / 60.0f);
    expect(store.entry(i32(stays)) != nullptr, "a negative time is never counted down");
    const i64 still = LyN::Strings::STR_DisplayViewport_W(u"STILL", &middle, i64(bits(0.0f)), 0);
    store.tick(0.0f);
    expect(store.entry(i32(still)) != nullptr, "a count of 0 s spends nothing");

    // STR_InsText_W puts markup in front of a displayed text, and fails on a number that isn't
    LyN::Strings::STR_InsText_W(still, 0, u"/jxcyc//S2.0/");
    expect(store.string(i32(still)) == std::u16string_view(u"/jxcyc//S2.0/STILL"), "the text inserted at its start");
    LyN::Strings::STR_InsText_W(-1, 0, u"x");
    expect(LyN::Strings::STR_DisplayViewport_W(nullptr, &middle, 0, 0) == -1,
           "no text gives -1, which inserts nothing");

    // Exec_DisplayText with an empty text for 2 s (the data's one call)
    const i64 empty = LyN::Strings::STR_DisplayViewport_W(u"", &middle, i64(bits(2.0f)), 0);
    LyN::Strings::STR_InsText_W(empty, 0, u"/jxcyc//S2.0/");
    expect(store.string(i32(empty)) == std::u16string_view(u"/jxcyc//S2.0/"), "an empty text takes the markup alone");

    store.reset();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
