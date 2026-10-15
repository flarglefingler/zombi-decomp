#pragma once

#include <filesystem>

#include "abi/savegame.h"

namespace savegame {

// ZOMBI.exe 0xBC3470 / 0xBC3420: the 16-byte STMF envelope around the reflection stream.
// The default macOS folder is outside the repository; ZD_SAVE_DIR gives headless checks an
// isolated folder. Payload encoding is supplied by the gamecode's reflected save classes.
class Files final : public SaveInterface {
public:
    Files();
    explicit Files(std::filesystem::path directory) : directory_(std::move(directory)) {}

    bool zd_Write(const char* name, const u8* payload, u32 size, u32 version) override;
    bool zd_Read(const char* name, std::vector<u8>& payload, u32 version) override;
    bool zd_Exists(const char* name) const override;
    bool zd_Erase(const char* name) override;
    bool zd_Busy() const override { return false; }  // synchronous host jobs
    const std::filesystem::path& directory() const { return directory_; }

private:
    std::filesystem::path path(const char* name) const;
    std::filesystem::path directory_;
};

}  // namespace savegame
