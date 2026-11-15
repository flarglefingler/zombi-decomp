#pragma once

#include <filesystem>
#include <future>
#include <functional>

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
    bool zd_BeginWork() override;
    bool zd_CommitWork() override;
    bool zd_SaveStart(const char* name, const std::vector<u8>& payload) override;
    bool zd_LoadStart(const char* name) override;
    bool zd_Enumerate() override;
    bool zd_Delete(const std::vector<std::string>& names) override;
    bool zd_Reset() override { return true; }  // 0x6278E0, no state changed
    const std::vector<u8>& zd_ReadBuffer() const override { return readBuffer_; }
    void zd_ReadBufferRelease() override { readBuffer_.clear(); }
    const std::vector<std::string>& zd_FileList() const override { return fileList_; }
    bool zd_Busy() const override { return task_.valid(); }
    u32 zd_Result() const override { return result_; }
    void zd_Update() override;

    // Headless probes can wait between simulated frames without advancing game time.
    void zd_WaitForWorker() {
        if (task_.valid()) task_.wait();
    }

    const std::filesystem::path& directory() const { return directory_; }

private:
    std::filesystem::path path(const char* name) const;
    std::filesystem::path directory_;
    u32 result_ = 0;  // 0 success, 1 busy, 2 invalid file, 3 missing file, 11 I/O failure
    bool workOpen_ = false;
    std::vector<u8> readBuffer_;
    std::vector<std::string> fileList_;
    struct Result {
        u32 code = 0;
        std::vector<u8> buffer;
        std::vector<std::string> files;
        enum class Output { None, Read, List } output = Output::None;
        int workOpen = -1;
    };

    bool start(std::function<Result()> operation);  // 0xB97DD0 guards one job at a time

    // Declared last: its destructor waits before the fields a worker uses are destroyed.
    std::future<Result> task_;
};

}  // namespace savegame
