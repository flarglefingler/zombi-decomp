#pragma once

#include <string>

// StartupError: the exe's start-up failure boxes (docs/after-finishing/wave8-logging-parity.md, 2.1).
//
// ZOMBI.exe's boot (0x45B830) ends in a message box at six places, all MessageBoxA / MessageBoxW with the user's one
// button [V]:
//   - the five boot failures through 0x45BED0 (called from 0x45B988, 0x45B9B9, 0x45B9FB, 0x45BA8D, 0x45BBD5), titled
//     "Startup error": the texts below;
//   - the audio start's failure (0x45BCB6): when SLib has no output device, the line SLib wrote for it (0x5C1940, the
//     four XAudio2 lines) titled "Error", except [Sound]ERR6017 (no device) where it is a sentence in the game's
//     language (nine of them, the table at 0xD30020), then exit(1).
// After a "Startup error" box the exe does not stop: 0x45BED0 returns 1, the boot returns it and 0x45BF70 takes any
// non-zero as success and enters its main loop (docs/known-bugs.md). Ours ends the run with status 1 instead
// (docs/deviations.md, Fatal errors). Only a windowed run shows a box (Gear::fatalBoxInstalled); in an offline run these
// functions do nothing and the caller's own error return stands.
namespace Host::App {

// The text language the audio box is shown in: DAT_00DA7658's static value (0, English). The boot's SLib start comes
// before the language is set from the platform's (0x6A1AE0), and the port's own start language is English too.
constexpr int kBootTextLanguage = 0;

// The five texts, as 0x45BED0 is given them
constexpr const char* kNoBigFileText = "There is no BigFile to load.";                // 0x45B988
constexpr const char* kNoEngineText = "Could not create Engine!";                      // 0x45B9B9
constexpr const char* kBigFileOpenFailedText = "Could not open BigFile %s";            // 0x45B9FB (the Data folder)
constexpr const char* kNoDisplaySurfaceText = "Can't create display surface !";        // 0x45BA8D
constexpr const char* kUniverseInvalidText = "Universe script model is invalid.";      // 0x45BBD5

// 0x45BED0: a "Startup error" box with the formatted text, then the run ends with exit status 1
void startupError(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// The audio start's failure (0x45BCB6) for SLib's error code (6000 init, 6001 mastering voice, 6002 device details, 6017
// no device: the numbers of its lines): an "Error" box with the line, or for 6017 the sentence for text language
// `language`, then exit status 1
void audioStartupError(int code, int language);

// What the audio box shows: the line SLib wrote (0x5C1940, with its trailing newline), or the 6017 sentence. UTF-8.
std::string audioErrorText(int code, int language);

// The no-device sentence for a language index of the exe's table (0xD30020, 27 slots; a slot with no translation holds
// the English one, as does an index past the table: 0x45BCB6 takes 0 for it)
const char* audioDeviceSentence(int language);

}  // namespace Host::App
