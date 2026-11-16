#include "SaveGame/SaveImplementation.h"

#include <algorithm>
#include <chrono>
#include <fstream>

#include "Gear/Core/ThreadQos.h"

namespace LyN::SaveGame {
namespace {

u32 versionOf(const std::string& name) {
    // 0xBC3570: the resource type versions, selected by the filename substring.
    if (name.find("global") != name.npos) return 8;
    if (name.find("info") != name.npos || name.find("data") != name.npos) return 2;
    return 0;
}

}  // namespace

bool SaveImplementation::start(std::function<Result()> operation) {
    // 0xB97DD0 / 0xB98740. Windows' job scheduler is replaced by a native worker;
    // completion stays pending until 0xB97E70's per-frame poll consumes its result.
    if (busy()) {
        result_ = 1;
        return false;
    }

    result_ = 1;
    task_ = std::async(std::launch::async, [operation = std::move(operation)] {
        // A save or a load runs in the background (the menu polls its result): the efficiency cores, as the
        // worker the exe's job scheduler gives it is not the main thread's (docs/performance_report.md, F16)
        Gear::setThreadQos(Gear::ThreadQos::Utility);
        try {
            return operation();
        } catch (const std::filesystem::filesystem_error&) {
            Result failed;
            failed.code = 11;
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
            result.code = 11;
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
            result.code = 3;
        else if (!std::ifstream(file, std::ios::binary))
            result.code = 11;
        else if (!read(name.c_str(), result.buffer, versionOf(name)))
            result.code = 2;

        return result;
    });
}

bool SaveImplementation::enumerate() {
    // 0xB98550 clears the old list before starting 0xBC3650 / 0xBD3140.
    if (busy()) {
        result_ = 1;
        return false;
    }

    fileList_.clear();
    return start([this] {
        Result result;
        result.output = Result::Output::List;
        std::error_code error;
        const bool exists = std::filesystem::exists(directory_, error);
        if (error)
            result.code = 11;
        else if (exists) {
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
            result_ = 1;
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
    if (result.workOpen != -1) workOpen_ = result.workOpen != 0;
    if (result.output == Result::Output::Read) readBuffer_ = std::move(result.buffer);
    if (result.output == Result::Output::List) fileList_ = std::move(result.files);
}

}  // namespace LyN::SaveGame
