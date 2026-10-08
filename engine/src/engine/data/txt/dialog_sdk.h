#pragma once

#include <memory>
#include <string>
#include <unordered_map>

#include "abi/texts.h"
#include "big/archive.h"
#include "txt/text_file.h"

// The engine's TeXTs::DialogSDK (abi/texts.h): a TXT modifier's text files, their entries by rank
// and their lines, loaded once, in the current language. [I] The language index (DAT_00DA7658)
// isn't traced: English, the lines' first string. docs/deviations.md T36.
namespace txt {

class DialogSdk final : public TeXTs::DialogSDK {
public:
    explicit DialogSdk(const big::Library& library) : library_(library) {}
    const char* zd_LineGet(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub) override;
    u32 zd_EntryUser0Get(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub) override;

private:
    const TextFile* file(u32 key);
    // 0x6E2680 then 0x6E2950: the entry of a TXT modifier's file of that rank with that rank field,
    // or its variant `sub` when it has that many (vt+0x2C; vt+0x30 passes −1, past any count)
    const TextFile::Entry* entry(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub);
    const std::string* line(u32 key);

    const big::Library& library_;
    std::unordered_map<u32, std::unique_ptr<TextFile>> files_;  // null: failed
    std::unordered_map<u32, std::unique_ptr<std::string>> lines_;
};

}  // namespace txt
