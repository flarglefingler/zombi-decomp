#include "App/DisplayStart.h"

#include <algorithm>
#include <array>

#include "App/ExeOptions.h"

// DisplayStart (source): 0x6D81B0 over the global profile's payload, and the window's start state taken from it.
// Specified by docs/formats/engine_options.md (1).

namespace Host::App {

namespace {

// The profile's record: the signature `DMC_`, a version word and six values (SaveManager::optionsCapture writes it; the
// words are little-endian). The exe copies eight words (0x6D81B0: the loop of 8) and takes the record when word 1 is 2
constexpr u32 kRecordSignature = 0x5F434D44;  // 0x6D81B0: 0x5f434d44
constexpr u32 kRecordVersion = 2;
constexpr size_t kRecordWords = 8;
constexpr size_t kWordBytes = 4;
constexpr size_t kVersionWord = 1;
constexpr size_t kFullscreenWord = 2;
constexpr size_t kWidthWord = 3;
constexpr size_t kHeightWord = 4;
constexpr size_t kVsyncWord = 7;  // (words 5 and 6 are the two languages, DAT_00D326EC / DAT_00D326E8)

// 0x6D81B0 scans a 0x800-byte buffer
constexpr size_t kScanBytes = 0x800;

// The values it sets when the profile can't be read (the else branch of 0x6D81B0)
constexpr i32 kNoProfileWidth = 0x500;
constexpr i32 kNoProfileHeight = 0x2D0;

}  // namespace

DisplayStart displayStartFromProfile(const std::vector<u8>* profile) {
    DisplayStart start;

    // The profile's read failed (the file is missing, empty or its envelope invalid): full screen at 1280 by 720
    if (!profile) {
        start.fullscreen = true;
        start.width = kNoProfileWidth;
        start.height = kNoProfileHeight;
        start.vsync = 0;
        return start;
    }

    // Every byte offset is tried (the exe's loop steps by one), the last record of version 2 wins. The exe reads the
    // whole file into the buffer and the bytes past its end are the stack's; only the file's bytes are scanned here
    const size_t scanned = std::min(profile->size(), kScanBytes);
    for (size_t offset = 0; offset + kWordBytes <= scanned; ++offset) {
        if (Gear::readU32(profile->data() + offset) != kRecordSignature) continue;

        // A record that is cut short by the end of the file has no words to copy
        if (offset + kRecordWords * kWordBytes > profile->size()) continue;

        std::array<u32, kRecordWords> words;
        for (size_t i = 0; i < kRecordWords; ++i) words[i] = Gear::readU32(profile->data() + offset + i * kWordBytes);

        if (words[kVersionWord] != kRecordVersion) continue;

        start.fullscreen = words[kFullscreenWord] != 0;
        start.width = i32(words[kWidthWord]);
        start.height = i32(words[kHeightWord]);
        start.vsync = i32(words[kVsyncWord]);
    }

    return start;
}

void displayStartOptionsApply(DisplayStart& display, const ExeOptions& options) {
    // 0x5FEA10: /fullscreen (a word that starts with it), /res (width and height as given, -1 when not) and /vsync
    if (options.fullscreen) display.fullscreen = true;
    if (options.width != -1) display.width = options.width;
    if (options.height != -1) display.height = options.height;
    if (options.wasGiven("vsync")) display.vsync = options.vsync;
}

WindowStart windowStart(const DisplayStart& display, bool plainLaunch, u32 defaultWidth, u32 defaultHeight) {
    WindowStart start;
    start.width = defaultWidth;
    start.height = defaultHeight;
    if (!plainLaunch) return start;

    start.fullscreen = display.fullscreen;
    start.vsync = display.vsync != 0;

    // The windowed mode's size is the saved one (0x45B590: the client area of that size), when there is one
    if (!display.fullscreen && display.width > 0 && display.height > 0) {
        start.width = u32(display.width);
        start.height = u32(display.height);
    }

    return start;
}

}  // namespace Host::App
