#include "SaveGame/SaveImplementation.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>

#include "Gear/Core/Portable.h"
#include "Gear/Types.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"

// SaveImplementation: the save files and the background jobs that run them. The first half is the file layer:
// the save folder (ZD_SAVE_DIR, else the user's Application Support folder), the 16-byte STMF envelope around
// a payload (0xBC3470 writes it, 0xBC3420 sums it), write / read / exists / erase, and the version each file
// name selects (0xBC3570). The second half is the job layer: one job at a time on a native worker (0xB97DD0 /
// 0xB98740), started by begin/commitWork, saveStart, loadStart, enumerate and deleteFiles, whose result the
// per-frame update publishes (0xB97E70).
// Was: files (the file layer), jobs (the job layer).
// Specified by docs/player.md (the save files).

namespace LyN::SaveGame {

namespace {

// The STMF envelope: the magic, the payload's checksum, its version and its size, then the payload.
constexpr u32 kEnvelopeMagic = 0x464D5453;  // "STMF" (0xBC3470)
constexpr size_t kEnvelopeSize = 16;
constexpr size_t kEnvelopeChecksumOffset = 4;
constexpr size_t kEnvelopeVersionOffset = 8;
constexpr size_t kEnvelopePayloadSizeOffset = 12;
constexpr u32 kChecksumWordSize = 4;  // 0xBC3420 sums the payload's u32 words
constexpr u32 kBitsPerByte = 8;

// The version of each kind of save file, selected by the file name (0xBC3570).
constexpr u32 kVersionGlobalFile = 8;  // a name with "global"
constexpr u32 kVersionInfoOrDataFile = 2;  // a name with "info" or "data"
constexpr u32 kVersionOtherFile = 0;

// A job's result codes (SaveImplementation::result()).
constexpr u32 kResultBusy = 1;
constexpr u32 kResultInvalidFile = 2;  // malformed data
constexpr u32 kResultMissingFile = 3;  // a zero-length or missing file
constexpr u32 kResultIoFailure = 11;

constexpr int kLogCodeCommitFailed = 9001;  // the temporary file could not be renamed to the save's name

// Spelled inline below (a named string constant changes the compiled code):
//   the default save folder under the user's home (macOS), "Library/Application Support/zdecomp/saves", or
//   "zdecomp/saves" under the temporary directory when there is no home;
//   the suffix ".tmp" of a file being written, renamed to its name once complete.

void putU32(u8* destination, u32 value) {
    for (u32 i = 0; i < 4; i++) destination[i] = u8(value >> (kBitsPerByte * i));
}

u32 checksum(const u8* bytes, u32 size) {
    // 0xBC3420 ignores any trailing one to three bytes.
    u32 sum = 0;
    for (u32 i = 0; i + kChecksumWordSize <= size; i += kChecksumWordSize) sum += Gear::readU32(bytes + i);
    return sum;
}

bool validName(std::string_view name) {
    return !name.empty() && name.find('/') == name.npos && name.find('\\') == name.npos && name != "." && name != "..";
}

u32 versionOf(const std::string& name) {
    // 0xBC3570: the resource type versions, selected by the filename substring.
    if (name.find("global") != name.npos) return kVersionGlobalFile;
    if (name.find("info") != name.npos || name.find("data") != name.npos) return kVersionInfoOrDataFile;
    return kVersionOtherFile;
}

}  // namespace

SaveImplementation::SaveImplementation() {
    if (const char* directoryOverride = Gear::switchGet("ZD_SAVE_DIR")) {
        directory_ = directoryOverride;
#ifdef __APPLE__
    } else if (const char* home = std::getenv("HOME")) {
        directory_ = std::filesystem::path(home) / "Library/Application Support/zdecomp/saves";
#else
    } else if (const std::filesystem::path userData = Gear::userDataFolder(); !userData.empty()) {
        // Windows: %APPDATA%/zdecomp/saves; Linux: $XDG_DATA_HOME/zdecomp/saves (Gear/Core/Portable.h)
        directory_ = userData / "saves";
#endif
    } else {
        directory_ = std::filesystem::temp_directory_path() / "zdecomp/saves";
    }
}

std::filesystem::path SaveImplementation::path(const char* name) const {
    if (!name || !validName(name)) return {};
    return directory_ / name;
}

bool SaveImplementation::write(const char* name, const u8* payload, u32 size, u32 version) {
    const auto file = path(name);
    if (file.empty() || (!payload && size)) return false;

    std::error_code errorCode;
    std::filesystem::create_directories(directory_, errorCode);
    if (errorCode) return false;

    const auto temporary = file.string() + ".tmp";
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    if (!stream) return false;

    std::array<u8, kEnvelopeSize> header{};
    putU32(header.data(), kEnvelopeMagic);
    putU32(header.data() + kEnvelopeChecksumOffset, checksum(payload, size));
    putU32(header.data() + kEnvelopeVersionOffset, version);
    putU32(header.data() + kEnvelopePayloadSizeOffset, size);
    stream.write(reinterpret_cast<const char*>(header.data()), header.size());
    if (size) stream.write(reinterpret_cast<const char*>(payload), size);
    stream.close();
    if (!stream) return false;

    std::filesystem::rename(temporary, file, errorCode);
    if (errorCode) {
        std::filesystem::remove(temporary);
        Gear::logCoded("SAV", Gear::Severity::Warning, kLogCodeCommitFailed, "can't commit %s: %s",
                       file.string().c_str(), errorCode.message().c_str());
    }

    return !errorCode;
}

bool SaveImplementation::read(const char* name, std::vector<u8>& payload, u32 version) {
    const auto file = path(name);
    if (file.empty()) return false;

    std::ifstream stream(file, std::ios::binary);
    if (!stream) return false;

    std::vector<u8> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (bytes.size() < kEnvelopeSize || Gear::readU32(bytes.data()) != kEnvelopeMagic ||
        Gear::readU32(bytes.data() + kEnvelopeVersionOffset) != version ||
        Gear::readU32(bytes.data() + kEnvelopePayloadSizeOffset) != bytes.size() - kEnvelopeSize ||
        Gear::readU32(bytes.data() + kEnvelopeChecksumOffset) !=
            checksum(bytes.data() + kEnvelopeSize, u32(bytes.size() - kEnvelopeSize)))
        return false;

    payload.assign(bytes.begin() + kEnvelopeSize, bytes.end());

    return true;
}

bool SaveImplementation::globalProfileRead(std::vector<u8>& payload) {
    return read("ZombiU_global", payload, versionOf("ZombiU_global"));
}

bool SaveImplementation::exists(const char* name) const {
    const auto file = path(name);
    return !file.empty() && std::filesystem::exists(file);
}

bool SaveImplementation::erase(const char* name) {
    const auto file = path(name);
    if (file.empty()) return false;

    std::error_code errorCode;
    std::filesystem::remove(file, errorCode);

    return !errorCode && !std::filesystem::exists(file);
}

bool SaveImplementation::start(std::function<Result()> operation) {
    // 0xB97DD0 / 0xB98740. Windows' job scheduler is replaced by a native worker;
    // completion stays pending until 0xB97E70's per-frame poll consumes its result.
    if (busy()) {
        result_ = kResultBusy;
        return false;
    }

    result_ = kResultBusy;
    task_ = std::async(std::launch::async, [operation = std::move(operation)] {
        // A save or a load runs in the background (the menu polls its result): the efficiency cores, as the
        // worker the exe's job scheduler gives it is not the main thread's (docs/performance_report.md, F16)
        Gear::setThreadQos(Gear::ThreadQos::Utility);
        try {
            return operation();
        } catch (const std::filesystem::filesystem_error&) {
            Result failed;
            failed.code = kResultIoFailure;
            return failed;
        }
    });

    return true;
}

bool SaveImplementation::beginWork() {
    // 0xB98360 -> 0xBC31C0 -> 0xBC32D0.
    return start([] {
        Result result;
        result.workOpen = 1;
        return result;
    });
}

bool SaveImplementation::commitWork() {
    // 0xB983F0 -> 0xBC31C0 -> 0xBC3400.
    return start([] {
        Result result;
        result.workOpen = 0;
        return result;
    });
}

bool SaveImplementation::saveStart(const char* name, const std::vector<u8>& payload) {
    // 0xBC2EC0 copies the caller's payload before the job starts.
    return start([this, name = std::string(name), payload] {
        Result result;
        if (!write(name.c_str(), payload.data(), u32(payload.size()), versionOf(name))) {
            // 0xBC3D80: a failed write clears the work flag and returns I/O error 11.
            result.code = kResultIoFailure;
            result.workOpen = 0;
        }

        return result;
    });
}

bool SaveImplementation::loadStart(const char* name) {
    return start([this, name = std::string(name)] {
        Result result;
        result.output = Result::Output::Read;
        const auto file = path(name.c_str());
        std::error_code error;
        const auto size = std::filesystem::file_size(file, error);

        // 0xBC3B50: a zero length or missing file gives 3; malformed data gives 2.
        if (error || size == 0)
            result.code = kResultMissingFile;
        else if (!std::ifstream(file, std::ios::binary))
            result.code = kResultIoFailure;
        else if (!read(name.c_str(), result.buffer, versionOf(name)))
            result.code = kResultInvalidFile;

        return result;
    });
}

bool SaveImplementation::enumerate() {
    // 0xB98550 clears the old list before starting 0xBC3650 / 0xBD3140.
    if (busy()) {
        result_ = kResultBusy;
        return false;
    }

    fileList_.clear();
    return start([this] {
        Result result;
        result.output = Result::Output::List;
        std::error_code error;
        const bool directoryExists = std::filesystem::exists(directory_, error);
        if (error) {
            result.code = kResultIoFailure;
        } else if (directoryExists) {
            for (const auto& entry : std::filesystem::directory_iterator(directory_)) {
                if (entry.is_regular_file() && entry.path().extension() != ".tmp")
                    result.files.push_back(entry.path().filename().string());
            }
        }

        return result;
    });
}

bool SaveImplementation::deleteFiles(const std::vector<std::string>& names) {
    // 0xBC3500 attempts each name and reports success even if an individual remove fails.
    if (names.empty()) {
        if (busy()) {
            result_ = kResultBusy;
            return false;
        }

        result_ = 0;
        return true;
    }

    return start([this, names] {
        for (const std::string& name : names) erase(name.c_str());
        return Result{};
    });
}

void SaveImplementation::update() {
    // 0xB97E70: publish a completed job and clear the busy pointer.
    if (!task_.valid() || task_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;

    Result result = task_.get();
    result_ = result.code;
    if (result.workOpen != kWorkOpenUnchanged) workOpen_ = result.workOpen != 0;
    if (result.output == Result::Output::Read) readBuffer_ = std::move(result.buffer);
    if (result.output == Result::Output::List) fileList_ = std::move(result.files);
}

}  // namespace LyN::SaveGame
