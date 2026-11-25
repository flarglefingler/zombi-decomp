#include "DisplayStartCheck.h"

#include <cstdio>
#include <string>
#include <vector>

#include "App/DisplayStart.h"
#include "App/ExeOptions.h"

// The display's start state (docs/formats/engine_options.md, 1; Host/App/DisplayStart.h): displayStartFromProfile is
// 0x6D81B0 over the payload of `ZombiU_global`, windowStart the window's state taken from it. displayStartCheck is the body
// of `zd_dump <Data dir> --check-display-start`: for each state of the profile (missing, a record of each window mode, the
// shapes of record the exe's scan does and does not take) it prints what the exe's variables hold and what the window does,
// and compares them with what 0x6D81B0 and 0x45B590 do for it. It needs no game data and touches no file.
namespace Host::Tools {
namespace {

using Host::App::DisplayStart;
using Host::App::WindowStart;

int failureCount = 0;

constexpr u32 kSignature = 0x5F434D44;  // `DMC_`
constexpr u32 kDefaultWidth = 1600;     // the window's own size when the profile has none
constexpr u32 kDefaultHeight = 900;
constexpr size_t kScanBytes = 0x800;
constexpr u32 kBitsPerByte = 8;
constexpr u32 kWordBytes = 4;

void putWord(std::vector<u8>& bytes, u32 word) {
    for (u32 i = 0; i < kWordBytes; i++) bytes.push_back(u8(word >> (kBitsPerByte * i)));
}

// A record as SaveManager::optionsCapture writes it: signature, version, fullscreen, width, height, two languages, vsync
void putRecord(std::vector<u8>& bytes, u32 version, u32 fullscreen, u32 width, u32 height, u32 vsync) {
    for (u32 word : {kSignature, version, fullscreen, width, height, 0u, 0u, vsync}) putWord(bytes, word);
}

// Some bytes that are not a record
void putFiller(std::vector<u8>& bytes, size_t count) {
    constexpr u8 kFirstFiller = 0x41;
    constexpr size_t kFillerPeriod = 7;
    for (size_t i = 0; i < count; i++) bytes.push_back(u8(kFirstFiller + (i % kFillerPeriod)));
}

std::string describe(const DisplayStart& start) {
    char text[96];
    std::snprintf(text, sizeof(text), "%s %dx%d vsync %d", start.fullscreen ? "fullscreen" : "windowed", start.width,
                  start.height, start.vsync);
    return text;
}

std::string describe(const WindowStart& start) {
    char text[96];
    std::snprintf(text, sizeof(text), "%s %ux%u", start.fullscreen ? "fullscreen" : "windowed", start.width,
                  start.height);
    return text;
}

void expect(const std::string& got, const std::string& want, const char* what) {
    const bool same = got == want;
    std::printf("%s %s: %s\n", same ? "ok  " : "FAIL", what, got.c_str());
    if (!same) {
        std::printf("     wanted: %s\n", want.c_str());
        failureCount++;
    }
}

void profileCase(const std::vector<u8>* profile, const std::string& want, const char* what) {
    expect(describe(Host::App::displayStartFromProfile(profile)), want, what);
}

void windowCase(const DisplayStart& display, bool plainLaunch, const std::string& want, const char* what) {
    expect(describe(Host::App::windowStart(display, plainLaunch, kDefaultWidth, kDefaultHeight)), want, what);
}

void optionsCase(DisplayStart display, const char* text, const std::string& want, const char* what) {
    Host::App::displayStartOptionsApply(display, Host::App::parseExeOptions(text));
    expect(describe(display), want, what);
}

void windowVsyncCase(const DisplayStart& display, const std::string& want, const char* what) {
    const WindowStart start = Host::App::windowStart(display, true, kDefaultWidth, kDefaultHeight);
    char text[96];
    std::snprintf(text, sizeof(text), "%s %ux%u vsync %s", start.fullscreen ? "fullscreen" : "windowed", start.width,
                  start.height, start.vsync ? "on" : "off");
    expect(text, want, what);
}

}  // namespace

int displayStartCheck() {
    failureCount = 0;

    // 0x6D81B0: no readable file is the else branch: full screen, 0x500 by 0x2D0, no vsync
    profileCase(nullptr, "fullscreen 1280x720 vsync 0", "no profile file (the first launch)");

    // The statics when the file is read and holds no record: windowed, no size, no vsync
    std::vector<u8> none;
    putFiller(none, 100);
    profileCase(&none, "windowed -1x-1 vsync 0", "a profile with no record");
    const std::vector<u8> empty;
    profileCase(&empty, "windowed -1x-1 vsync 0", "an empty payload");

    // The record, each window mode
    std::vector<u8> fullscreen;
    putFiller(fullscreen, 37);
    putRecord(fullscreen, 2, 1, 1920, 1080, 1);
    putFiller(fullscreen, 50);
    profileCase(&fullscreen, "fullscreen 1920x1080 vsync 1", "a record: full screen 1920x1080, vsync on");
    std::vector<u8> windowed;
    putFiller(windowed, 5);
    putRecord(windowed, 2, 0, 1280, 720, 0);
    profileCase(&windowed, "windowed 1280x720 vsync 0", "a record: windowed 1280x720");

    // The flag is a test against 0 (`!= 0`), not a bit
    std::vector<u8> flagTwo;
    putRecord(flagTwo, 2, 2, 800, 600, 0);
    profileCase(&flagTwo, "fullscreen 800x600 vsync 0", "a record with the flag 2");

    // The scan's rules: the version must be 2, the last record wins, 0x800 bytes are scanned, a record is eight words
    std::vector<u8> versionOne;
    putRecord(versionOne, 1, 1, 1920, 1080, 1);
    profileCase(&versionOne, "windowed -1x-1 vsync 0", "a record of version 1 is skipped");
    std::vector<u8> twoRecords;
    putRecord(twoRecords, 2, 1, 1920, 1080, 1);
    putRecord(twoRecords, 2, 0, 640, 480, 0);
    profileCase(&twoRecords, "windowed 640x480 vsync 0", "the last record wins");
    std::vector<u8> versionAfter;
    putRecord(versionAfter, 2, 1, 1920, 1080, 1);
    putRecord(versionAfter, 3, 0, 640, 480, 0);
    profileCase(&versionAfter, "fullscreen 1920x1080 vsync 1", "a later record of another version leaves the first");
    std::vector<u8> late;
    putFiller(late, kScanBytes - kWordBytes);
    putRecord(late, 2, 1, 1920, 1080, 1);
    profileCase(&late, "fullscreen 1920x1080 vsync 1", "a record starting in the last word of the scan is taken");
    std::vector<u8> beyond;
    putFiller(beyond, kScanBytes);
    putRecord(beyond, 2, 1, 1920, 1080, 1);
    profileCase(&beyond, "windowed -1x-1 vsync 0", "a record starting after the 0x800 bytes is not");
    std::vector<u8> cut;
    putFiller(cut, 9);
    for (u32 word : {kSignature, 2u, 1u}) putWord(cut, word);
    profileCase(&cut, "windowed -1x-1 vsync 0", "a record cut short by the end of the file");

    // The window: the plain launch follows the profile, every other window is windowed at its own size
    const DisplayStart profileFullscreen{true, 1920, 1080, 1};
    const DisplayStart profileWindowed{false, 1280, 720, 0};
    const DisplayStart profileNoSize{false, -1, -1, 0};
    const DisplayStart noProfile = Host::App::displayStartFromProfile(nullptr);
    windowCase(noProfile, true, "fullscreen 1600x900",
               "plain launch, no profile file: full screen from the first frame");
    windowCase(profileFullscreen, true, "fullscreen 1600x900", "plain launch, the profile says full screen");
    windowCase(profileWindowed, true, "windowed 1280x720", "plain launch, the profile says windowed: its size");
    windowCase(profileNoSize, true, "windowed 1600x900", "plain launch, windowed with no saved size: the window's own");
    windowCase(profileFullscreen, false, "windowed 1600x900", "another window (--size, --play, a world): windowed");
    windowCase(noProfile, false, "windowed 1600x900", "another window with no profile: windowed");

    // The parser's options over the profile's values (0x5FEA10 after 0x6D81B0): each overrides its own field only
    optionsCase(profileWindowed, "", "windowed 1280x720 vsync 0", "no option leaves the profile's values");
    optionsCase(profileWindowed, "/fullscreen", "fullscreen 1280x720 vsync 0", "/fullscreen over a windowed profile");
    optionsCase(profileFullscreen, "/res800x600", "fullscreen 800x600 vsync 1", "/res over the saved size");
    optionsCase(profileFullscreen, "/res640", "fullscreen 640x1080 vsync 1",
                "/res with a width alone leaves the height");
    optionsCase(profileFullscreen, "/vsync:0", "fullscreen 1920x1080 vsync 0", "/vsync:0 over a saved vsync");
    optionsCase(profileWindowed, "/vsync", "windowed 1280x720 vsync 1", "/vsync alone is 1");
    optionsCase(noProfile, "/res1024x768", "fullscreen 1024x768 vsync 0", "/res over the no-profile size");
    windowVsyncCase({false, 1280, 720, 1}, "windowed 1280x720 vsync on", "the saved vsync opens the window with it on");
    windowVsyncCase({false, 1280, 720, 0}, "windowed 1280x720 vsync off", "no saved vsync opens it with it off");

    std::printf("%s\n", failureCount ? "display start check: FAILED" : "display start check: ok");
    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
