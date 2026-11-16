#include "SaveGame/SaveImplementation.h"

#include <array>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>

#include "Gear/Core/Bytes.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::SaveGame {

namespace {
void put32(u8* p, u32 v) {
    for (u32 i = 0; i < 4; i++) p[i] = u8(v >> (8 * i));
}

u32 checksum(const u8* p, u32 size) {
    // 0xBC3420 ignores any trailing one to three bytes.
    u32 sum = 0;
    for (u32 i = 0; i + 4 <= size; i += 4) sum += Gear::readU32(p + i);
    return sum;
}

bool validName(std::string_view name) {
    return !name.empty() && name.find('/') == name.npos && name.find('\\') == name.npos && name != "." && name != "..";
}
}  // namespace

SaveImplementation::SaveImplementation() {
    if (const char* override = Gear::switchGet("ZD_SAVE_DIR")) {
        directory_ = override;
    } else if (const char* home = std::getenv("HOME")) {
        directory_ = std::filesystem::path(home) / "Library/Application Support/zdecomp/saves";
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
    std::error_code ec;
    std::filesystem::create_directories(directory_, ec);
    if (ec) return false;
    const auto temporary = file.string() + ".tmp";
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    std::array<u8, 16> header{};
    put32(header.data(), 0x464D5453);  // STMF
    put32(header.data() + 4, checksum(payload, size));
    put32(header.data() + 8, version);
    put32(header.data() + 12, size);
    out.write(reinterpret_cast<const char*>(header.data()), header.size());
    if (size) out.write(reinterpret_cast<const char*>(payload), size);
    out.close();
    if (!out) return false;
    std::filesystem::rename(temporary, file, ec);
    if (ec) {
        std::filesystem::remove(temporary);
        Gear::logCoded("SAV", Gear::Severity::Warning, 9001, "can't commit %s: %s", file.string().c_str(),
                       ec.message().c_str());
    }

    return !ec;
}

bool SaveImplementation::read(const char* name, std::vector<u8>& payload, u32 version) {
    const auto file = path(name);
    if (file.empty()) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::vector<u8> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < 16 || Gear::readU32(bytes.data()) != 0x464D5453 || Gear::readU32(bytes.data() + 8) != version ||
        Gear::readU32(bytes.data() + 12) != bytes.size() - 16 ||
        Gear::readU32(bytes.data() + 4) != checksum(bytes.data() + 16, u32(bytes.size() - 16)))
        return false;
    payload.assign(bytes.begin() + 16, bytes.end());

    return true;
}

bool SaveImplementation::exists(const char* name) const {
    const auto file = path(name);
    return !file.empty() && std::filesystem::exists(file);
}

bool SaveImplementation::erase(const char* name) {
    const auto file = path(name);
    if (file.empty()) return false;
    std::error_code ec;
    std::filesystem::remove(file, ec);

    return !ec && !std::filesystem::exists(file);
}

}  // namespace LyN::SaveGame
