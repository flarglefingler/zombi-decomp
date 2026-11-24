#pragma once

#include <filesystem>
#include <functional>
#include <future>

#include "Abi/SaveGame.h"

// SaveImplementation: the engine's save interface (savegame::SaveInterface). It reads and writes the save files
// (the 16-byte STMF envelope around the gamecode's payload) and runs each save, load, listing or delete as one
// background job at a time (0xB97DD0), whose result the frame's update publishes (0xB97E70).
// Was: files (the envelope, the folder, the file operations), jobs (the one-job-at-a-time worker).
// Specified by docs/player.md (the save files).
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

    // 0x6D81B0 reads `ZombiU_global` at the engine's start, before the window: its payload, false when the file is missing
    // or invalid (the display's saved state, Host/App/DisplayStart.h)
    bool globalProfileRead(std::vector<u8>& payload);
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

    // A job's `workOpen` when it does not change the work flag.
    static constexpr int kWorkOpenUnchanged = -1;

    struct Result {
        u32 code = 0;
        std::vector<u8> buffer;
        std::vector<std::string> files;
        enum class Output { None, Read, List } output = Output::None;
        int workOpen = kWorkOpenUnchanged;
    };

    bool start(std::function<Result()> operation);  // 0xB97DD0 guards one job at a time

    // Declared last: its destructor waits before the fields a worker uses are destroyed.
    std::future<Result> task_;
};

}  // namespace LyN::SaveGame
