#pragma once

#include <optional>
#include <string>
#include <vector>

#include "res/resource.h"

// Text files (.txd, tag TXD_, version 10) and their lines (.oli, tag OLI_, version 2): a text file
// is a list of entries (the exe's TXDLine, 0x40 bytes), each with its id, its rank (the field
// TeXTs::DialogSDK finds an entry by, 0x709750: the entry's +0x20), its text entries (the first the
// .oli, which holds the line in every language) and two user fields, the first of which marks the
// prompts that are messages (mu16_User0, +0x3C: "Locked Door", "Need Lockpick"...; read by
// 0x10010C50, docs/formats/fire.md 7.4). The .txd's loader is traced (0x709F50 -> 0x70A190); the
// .oli's isn't: its layout is read off the data [I] (an .oli's languages follow its label,
// English first). docs/deviations.md T36.
namespace txt {

struct TextFile {
    struct Entry {
        u32 id = 0;          // +0x24 mu_Id (the OASIS id; TeXTs::DialogSDK finds an entry by it, 0x709E40)
        u32 rank = 0;        // +0x20 mu_Rank (equal to the entry's place in the shipped files)
        u32 attribute = 0;   // +0x28 mu_Attribute
        u32 lineKey = 0;     // +0 mat_TextEntries[0].h_Key: the .oli
        u16 user0 = 0;       // +0x3C mu16_User0 (1: a message, shown without a button)
        u16 user1 = 0;       // +0x3E mu16_User1
        // +0x1C (mu_VariantsCount +0x30): mat_VariantsItems' u_RefId, the ids of the entries its
        // sub-entries are (0x6E2950 reads them as entries: [I] the ids' resolution isn't traced)
        std::vector<u32> variants;
    };
    std::vector<Entry> entries;
    size_t trailingBytes = 0;  // after the last entry (0 in every shipped file)

    const Entry* byRank(u32 rank) const;
    const Entry* byId(u32 id) const;
};

// 0x709F50: (version 7 and up) u32 itemCount, then each entry as 0x70A190 serialises it (version
// 10: u32 id, u32 rank, u32 attribute, u8 category, u8 enabled, disabled, linked and variants
// counts, f32 period, 4 x u32 text entries, the counts' u32 ids, 0x40 bytes (the OASIS label),
// u32 OASIS line and dialog ids (skipped), u16 user0, u16 user1, then the rabbids::TXDLine
// reflection chunk the TXDLine's +0x38 holds: u64 id, u32 size (bit 31: a u32 child count
// follows), its bytes). An empty data section has no entries. Throws core::LoadError for a
// version below 10 (none ships) or a short file.
TextFile parseTextFile(const res::Resource& resource);

// An .oli's strings, one per language (the first English), as UTF-8. Throws core::LoadError.
std::vector<std::string> parseLine(const res::Resource& resource);

}  // namespace txt
