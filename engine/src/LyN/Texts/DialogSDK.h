#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <array>
#include <optional>

#include "Abi/Texts.h"
#include "BigFile/Archive.h"
#include "Sound/SLib/Resources/Wave.h"
#include "Objects/ObjectModifier.h"
#include "Resource/ResourceContainer.h"

// The engine's text side: the dialog text files and what reads them.
// In the order of the header: TextFile (a .txd, its entries by rank and by id) and its reader, Line (an .oli: one line
// of text in every language, with its voices) and its reader, DialogSdk (the engine's TeXTs::DialogSDK, which the
// gamecode asks for strings through) and Modifier (the TXT modifier, component class 8, that lists an object's text
// files).
// Was: DialogSDK.h, DialogSDK.cpp (DialogSdk), TextModifier.h, TextModifier.cpp (Modifier), DialogTexts.h,
// DialogTexts.cpp (TextFile, Line and their readers).
// Specified in docs/formats/fire.md 7.4 and docs/deviations.md T36.

namespace LyN::Texts {

// Text files (.txd, tag TXD_, version 10) and their lines (.oli, tag OLI_, version 2): a text file
// is a list of entries (the exe's TXDLine, 0x40 bytes), each with its id, its rank (the field
// TeXTs::DialogSDK finds an entry by, 0x709750: the entry's +0x20), its text entries (the first the
// .oli, which holds the line in every language) and two user fields, the first of which marks the
// prompts that are messages (mu16_User0, +0x3C: "Locked Door", "Need Lockpick"...; read by
// 0x10010C50, docs/formats/fire.md 7.4). The .txd's loader is traced (0x709F50 -> 0x70A190); the
// .oli's isn't: its layout is read off the data [I] (an .oli's languages follow its label,
// English first). docs/deviations.md T36.
struct TextFile {
    struct Entry {
        // The number of text entries an entry holds (mat_TextEntries[0..3])
        static constexpr u32 kLineCount = 4;

        u32 id = 0;         // +0x24 mu_Id (the OASIS id; TeXTs::DialogSDK finds an entry by it, 0x709E40)
        u32 rank = 0;       // +0x20 mu_Rank (equal to the entry's place in the shipped files)
        u32 attribute = 0;  // +0x28 mu_Attribute
        u32 lineKey = 0;    // +0 mat_TextEntries[0].h_Key: the .oli

        // +0..+0xC mat_TextEntries[0..3].h_Key: the entry's lines (0x709550 takes them up to the first
        // empty one), [0] its lineKey
        std::array<u32, kLineCount> lines{};
        u16 user0 = 0;  // +0x3C mu16_User0 (1: a message, shown without a button)
        u16 user1 = 0;  // +0x3E mu16_User1

        // +0x1C (mu_VariantsCount +0x30): mat_VariantsItems' u_RefId, the ids of the entries its
        // sub-entries are (0x6E2950 reads them as entries: [I] the ids' resolution isn't traced)
        std::vector<u32> variants;
    };

    std::vector<Entry> entries;
    size_t trailingBytes = 0;  // after the last entry (0 in every shipped file)

    const Entry* byRank(u32 rank) const;  // among the entries without attribute 0x2000 (0x70B150)
    const Entry* byId(u32 id) const;
};

// 0x709F50: (version 7 and up) u32 itemCount, then each entry as 0x70A190 serialises it (version
// 10: u32 id, u32 rank, u32 attribute, u8 category, u8 enabled, disabled, linked and variants
// counts, f32 period, 4 x u32 text entries, the counts' u32 ids, 0x40 bytes (the OASIS label),
// u32 OASIS line and dialog ids (skipped), u16 user0, u16 user1, then the rabbids::TXDLine
// reflection chunk the TXDLine's +0x38 holds: u64 id, u32 size (bit 31: a u32 child count
// follows), its bytes). An empty data section has no entries. Throws core::LoadError for a
// version below 10 (none ships) or a short file.
TextFile parseTextFile(const LyN::Resource::Resource& resource);

// A line (.oli): its attributes and, per language, its string and its voice. [I] The layout is read
// off the data (the loader isn't traced): 13 bytes, the label (u32 byte length + UTF-16), a byte (0
// in every file), the attribute count (the line's +0x1B, 0x6A19B0), each attribute's name and value
// (u32 byte length + UTF-16 each), then per language the string (u32 byte length + UTF-16), the
// voice's key (a reference the loader resolves: the line's +0x28 + language x 0x14, 0x6E2380; 0 or -1
// none) and 8 bytes. The languages' order is LyN's (English first).
struct Line {
    struct Attribute {
        std::string name;   // "LYN_Output"
        std::string value;  // and the speaker ("CB-DRC", "HP-SAFEHOUSE"...)
    };

    struct Language {
        std::string text;  // UTF-8 (the exe's wchar_t at +0x10)
        u32 voice = 0;     // +0: the voice's .set
    };

    std::vector<Attribute> attributes;
    std::vector<Language> languages;
};

// Throws core::LoadError.
Line parseLine(const LyN::Resource::Resource& resource);

// The engine's TeXTs::DialogSDK (Abi/Texts.h): a TXT modifier's text files, their entries by rank
// and their lines, loaded once, in the current language. The languages (DAT_00DA7650, DAT_00DA7658)
// are set through 0x6A1A60's table; [I] the start's own language (0x6A1AE0: the system's, 0x462D90)
// is English, the lines' first block, for the texts and the voices. docs/deviations.md T36.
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
    i32 audioLanguage_ = 0;
    i32 textLanguage_ = 0;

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

// The text modifier (component class 8, .txt, tag TXT): the text files (.txd) an object owns, in
// order (the rank TeXTs::DialogSDK's vt+0x20 takes, 0x6E2680: the modifier's +0x2C list, count +0x30).
// InteractiveText.obj (in the kit world _kit_fixe) owns Interaction Prompt.txd, whose entries the
// interactive templates' prompts name (rabbids::StringStruct).
constexpr u32 kComponent = 8;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(std::vector<u32> files, u32 fileKey, u32 objectKey)
        : LyN::Objects::Modifier(kComponent, fileKey, objectKey), files_(std::move(files)) {}

    // Reads the .txt: after the modifier header, its text files are its references with flag
    // 0x10000001, in the order of their place in the data [I: the loader isn't traced]. Throws
    // core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 txtKey, u32 objectKey);

    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }
    const std::vector<u32>& files() const { return files_; }

private:
    std::vector<u32> files_;
};

}  // namespace LyN::Texts
