#pragma once

#include <filesystem>
#include <future>
#include <functional>

#include "Abi/SaveGame.h"

namespace LyN::SaveGame {

// ZOMBI.exe 0xBC3470 / 0xBC3420: the 16-byte STMF envelope around the reflection stream.
// The default macOS folder is outside the repository; ZD_SAVE_DIR gives headless checks an
// isolated folder. Payload encoding is supplied by the gamecode's reflected save classes.
class SaveImplementation final : public ::savegame::SaveInterface {
public:
    SaveImplementation();
    explicit SaveImplementation(std::filesystem::path directory) : directory_(std::move(directory)) {}

    bool write(const char* name, const u8* payload, u32 size, u32 version) override;
    bool read(const char* name, std::vector<u8>& payload, u32 version) override;
    bool exists(const char* name) const override;
    bool erase(const char* name) override;
    bool beginWork() override;
    bool commitWork() override;
    bool saveStart(const char* name, const std::vector<u8>& payload) override;
    bool loadStart(const char* name) override;
    bool enumerate() override;
    bool deleteFiles(const std::vector<std::string>& names) override;
    bool reset() override { return true; }  // 0x6278E0, no state changed
    const std::vector<u8>& readBuffer() const override { return readBuffer_; }
    void readBufferRelease() override { readBuffer_.clear(); }
    const std::vector<std::string>& fileList() const override { return fileList_; }
    bool busy() const override { return task_.valid(); }
    u32 result() const override { return result_; }
    void update() override;

    // Headless probes can wait between simulated frames without advancing game time.
    void waitForWorker() {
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

}  // namespace LyN::SaveGame
