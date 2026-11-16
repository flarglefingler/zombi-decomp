#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"

// Text files (.txd, tag TXD_, version 10) and their lines (.oli, tag OLI_, version 2): a text file
// is a list of entries (the exe's TXDLine, 0x40 bytes), each with its id, its rank (the field
// TeXTs::DialogSDK finds an entry by, 0x709750: the entry's +0x20), its text entries (the first the
// .oli, which holds the line in every language) and two user fields, the first of which marks the
// prompts that are messages (mu16_User0, +0x3C: "Locked Door", "Need Lockpick"...; read by
// 0x10010C50, docs/formats/fire.md 7.4). The .txd's loader is traced (0x709F50 -> 0x70A190); the
// .oli's isn't: its layout is read off the data [I] (an .oli's languages follow its label,
// English first). docs/deviations.md T36.
namespace LyN::Texts {

struct TextFile {
    struct Entry {
        u32 id = 0;          // +0x24 mu_Id (the OASIS id; TeXTs::DialogSDK finds an entry by it, 0x709E40)
        u32 rank = 0;        // +0x20 mu_Rank (equal to the entry's place in the shipped files)
        u32 attribute = 0;   // +0x28 mu_Attribute
        u32 lineKey = 0;     // +0 mat_TextEntries[0].h_Key: the .oli

        // +0..+0xC mat_TextEntries[0..3].h_Key: the entry's lines (0x709550 takes them up to the first
        // empty one), [0] its lineKey
        std::array<u32, 4> lines{};
        u16 user0 = 0;       // +0x3C mu16_User0 (1: a message, shown without a button)
        u16 user1 = 0;       // +0x3E mu16_User1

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
        std::string name, value;  // "LYN_Output" and the speaker ("CB-DRC", "HP-SAFEHOUSE"...)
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

}  // namespace LyN::Texts
