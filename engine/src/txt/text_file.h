#pragma once

#include <optional>
#include <string>
#include <vector>

#include "res/resource.h"

// Text files (.txd, tag TXD_, version 10) and their lines (.oli, tag OLI_, version 2): a text file
// is a list of entries, each with its OASIS id, its rank (the field TeXTs::DialogSDK finds an entry
// by, 0x709750: the entry's +0x20) and its line file, which holds the line in every language.
// [I] Neither loader is traced: the layouts here are read off the data (every .txd entry's line
// key is a reference whose role is its place in the data, the id and the rank 21 and 17 bytes
// before it; an .oli's languages follow its label, English first). docs/deviations.md T36.
namespace txt {

struct TextFile {
    struct Entry {
        u32 id = 0;       // the OASIS id
        u32 rank = 0;     // the field the entries are found by (equal to the entry's place in the shipped files)
        u32 lineKey = 0;  // the .oli
    };
    std::vector<Entry> entries;

    const Entry* byRank(u32 rank) const;
};

// Throws core::LoadError.
TextFile parseTextFile(const res::Resource& resource);

// An .oli's strings, one per language (the first English), as UTF-8. Throws core::LoadError.
std::vector<std::string> parseLine(const res::Resource& resource);

}  // namespace txt
