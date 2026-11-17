#pragma once

#include <memory>
#include <string>
#include <unordered_map>

#include "Abi/Texts.h"
#include "BigFile/Archive.h"
#include "Sound/SLib/Resources/Wave.h"
#include "Texts/DialogTexts.h"

// The engine's TeXTs::DialogSDK (Abi/Texts.h): a TXT modifier's text files, their entries by rank
// and their lines, loaded once, in the current language. The languages (DAT_00DA7650, DAT_00DA7658)
// are set through 0x6A1A60's table; [I] the start's own language (0x6A1AE0: the system's, 0x462D90)
// is English, the lines' first block, for the texts and the voices. docs/deviations.md T36.
namespace LyN::Texts {

class DialogSdk final : public TeXTs::DialogSDK {
public:
    explicit DialogSdk(const LyN::BigFile::Library& library) : library_(library) {}
    const char* lineGet(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) override;
    u32 entryUser0Get(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) override;

    i32 audioLanguageGet() override { return audioLanguage_; }  // vt+0x10 (0x6E22B0)
    i32 textLanguageGet() override { return textLanguage_; }    // vt+0x18 (0x6E22C0)
    void languagesSet(i32 audio, i32 text) override {
        // 0x6A1C60 / 0x6A1C90 (the DialogSDK's setters, vt at 0xC9D4EC / 0xC9D4F4): each language is
        // taken through 0x6A1A60 first
        audioLanguage_ = languageMap(audio, true);
        textLanguage_ = languageMap(text, false);
    }

    // 0x6A1A60 (LyN's language table): 0, 2, 3, 4, 5 and 0x1A stay; 6, 7 and 0xB stay for the texts and
    // become 0 for the voices (`audio`); every other value, a negative one too, becomes 0
    static i32 languageMap(i32 language, bool audio);
    bool fileGet(MDF* txt, i32 rank, TeXTs::TextCursor* cursor) override;
    u32 fileCountGet(MDF* txt) override;
    bool entrySelect(TeXTs::TextCursor* cursor, i32 txdRank, i32 sub) override;
    u32 entryLinesGet(const TeXTs::TextCursor* cursor, u32* lines) override;
    const char* lineTextGet(u32 line) override;
    const char* lineOutputGet(u32 line) override;
    const SLibSound* lineVoiceGet(u32 line) override;

private:
    // LyN language IDs are the OLI language block indices (0x6E2430,
    // 0x6E2380); 0 is English in the shipped PC data.
    i32 audioLanguage_ = 0, textLanguage_ = 0;

    const TextFile* file(u32 key);

    // 0x6E2680 then 0x6E2950: the entry of a TXT modifier's file of that rank with that rank field,
    // or its variant `sub` when it has that many (vt+0x2C; vt+0x30 passes −1, past any count)
    const TextFile::Entry* entry(MDF* txt, i32 txtRank, i32 txdRank, i32 sub);

    // 0x6E2950 on a cursor: its entry, null without one
    static const TextFile::Entry* resolve(TeXTs::TextCursor& cursor);
    const Line* line(u32 key);

    const LyN::BigFile::Library& library_;
    std::unordered_map<u32, std::unique_ptr<TextFile>> files_;  // null: failed
    std::unordered_map<u32, std::unique_ptr<Line>> lines_;

    // The voices handed out (lineVoiceGet): the sound slib::ai plays stands for its resource as a
    // bank's item does (Sound/SLib/Resources/Wave.h: its key and SLib type), [I] where the exe hands the loaded .set
    std::unordered_map<u32, LyN::Sound::Bank::Item> voices_;
};

}  // namespace LyN::Texts
