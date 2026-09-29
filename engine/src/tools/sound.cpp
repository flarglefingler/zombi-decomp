// zd_sound <Data dir> [--wog <level state>] [world key hex...] [options]
// Checks the sound module without an audio device: lists a level's emitters and sound fields,
// renders what a listener would hear to a WAV file, or decodes a single wave.
//
//   --list                       emitters and fields, with what each will do
//   --render out.wav             render offline (write it outside the repo: it's game audio)
//   --seconds N                  length of the render (default 10)
//   --camera x,y,z[,yawDeg]      listener position and heading (yaw 0 looks along +X)
//   --path x,y,z;x,y,z;...       walk the listener through these points over the render
//   --wave <key hex> out.wav     decode one .son to a plain WAV

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/log.h"
#include "k3d/scene.h"
#include "snd/world.h"
#include "wor/group.h"

namespace {

void writeWav(const std::string& path, const std::vector<i16>& pcm, u32 channels, u32 rate) {
    std::ofstream f(path, std::ios::binary);
    auto u32le = [&](u32 v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16le = [&](u16 v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const u32 bytes = u32(pcm.size() * 2);
    f.write("RIFF", 4);
    u32le(36 + bytes);
    f.write("WAVEfmt ", 8);
    u32le(16);
    u16le(1);
    u16le(u16(channels));
    u32le(rate);
    u32le(rate * channels * 2);
    u16le(u16(channels * 2));
    u16le(16);
    f.write("data", 4);
    u32le(bytes);
    f.write(reinterpret_cast<const char*>(pcm.data()), bytes);
}

u32 findByName(const big::Library& lib, std::string name, const std::string& ext) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };
    name = lower(name);
    for (const auto& a : lib.archives()) {
        for (const big::Entry& e : a->entries()) {
            const std::string n = lower(e.name);
            if (n == name || n == name + ext) return e.key;
        }
    }
    return 0;
}

std::vector<core::Vec3> parsePath(const std::string& s) {
    std::vector<core::Vec3> out;
    std::stringstream in(s);
    std::string item;
    while (std::getline(in, item, ';')) {
        core::Vec3 v;
        if (std::sscanf(item.c_str(), "%f,%f,%f", &v.x, &v.y, &v.z) == 3) out.push_back(v);
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: zd_sound <Data dir> [--wog <state>] [world keys] [--list] [--render out.wav] "
                             "[--seconds N] [--camera x,y,z[,yaw]] [--path x,y,z;...] [--wave key out.wav]\n");
        return 2;
    }
    const std::string dataDir = argv[1];
    std::string wog, renderPath, cameraArg, pathArg, waveKey, wavePath;
    bool list = false;
    f32 seconds = 10;
    std::vector<u32> worlds;
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        auto value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--wog") wog = value();
        else if (a == "--list") list = true;
        else if (a == "--render") renderPath = value();
        else if (a == "--seconds") seconds = std::strtof(value().c_str(), nullptr);
        else if (a == "--camera") cameraArg = value();
        else if (a == "--path") pathArg = value();
        else if (a == "--wave") {
            waveKey = value();
            wavePath = value();
        } else {
            worlds.push_back(u32(std::strtoul(a.c_str(), nullptr, 16)));
        }
    }

    big::Library lib(dataDir);
    snd::System system(lib, dataDir, /*background=*/false);
    std::printf("scene mix: %zu groups\n", system.sceneMix().groups.size());
    if (list) {
        for (const snd::SceneMix::Group& g : system.sceneMix().groups) {
            if (!g.defined) continue;
            std::printf("  bus %2u %-24s -> %-10s %5d mB (chain %5d mB)\n", g.id, g.name.c_str(),
                        g.output >= 0x80000000u ? "device" : std::to_string(g.output).c_str(), g.level,
                        system.sceneMix().chainLevel(g.id));
        }
    }

    if (!waveKey.empty()) {
        const u32 key = u32(std::strtoul(waveKey.c_str(), nullptr, 16));
        const snd::WaveFormat* f = system.waveFormat(key);
        auto bytes = lib.read(key);
        if (!f || !bytes) {
            std::fprintf(stderr, "no wave %08X\n", key);
            return 1;
        }
        std::printf("%08X %s: format %u, %u ch, %u Hz, %u frames (%.2f s), LySE %#x, %zu cues\n", key,
                    lib.nameOf(key).c_str(), f->formatTag, f->channels, f->sampleRate, f->frames(),
                    f->sampleRate ? f->frames() / f64(f->sampleRate) : 0.0, f->lyseValue, f->cues.size());
        std::vector<i16> pcm(f->dataSize / 2);
        std::memcpy(pcm.data(), bytes->data() + f->dataOffset, pcm.size() * 2);
        writeWav(wavePath, pcm, f->channels, f->sampleRate);
        return 0;
    }

    if (!wog.empty()) {
        char* end = nullptr;
        u32 key = u32(std::strtoul(wog.c_str(), &end, 16));
        if (!(end && *end == 0 && lib.find(key))) key = findByName(lib, wog, ".wog");
        if (!key) {
            std::fprintf(stderr, "no world group %s\n", wog.c_str());
            return 2;
        }
        auto found = wor::worldsToLoad(lib, key);
        worlds.insert(worlds.end(), found.begin(), found.end());
    }
    k3d::Assets assets(lib);
    k3d::Scene scene = k3d::buildScene(assets, worlds);
    std::printf("%zu objects, %zu with sound components\n", scene.objectCount, scene.soundObjects.size());
    snd::SoundWorld world(system, scene);
    if (list) world.list();
    if (renderPath.empty()) return 0;

    snd::Listener listener;
    listener.position = scene.focus;
    f32 yaw = 0;
    if (!cameraArg.empty()) {
        std::sscanf(cameraArg.c_str(), "%f,%f,%f,%f", &listener.position.x, &listener.position.y, &listener.position.z,
                    &yaw);
    }
    const std::vector<core::Vec3> path = parsePath(pathArg);
    const u32 rate = system.outputRate();
    const u32 block = rate / 60;  // one game frame
    const u32 blocks = u32(seconds * 60);
    std::vector<f32> mix(size_t(block) * 2);
    std::vector<i16> out;
    out.reserve(size_t(blocks) * block * 2);
    f64 sum2 = 0, peak = 0;
    for (u32 b = 0; b < blocks; b++) {
        if (path.size() >= 2) {
            const f32 t = f32(b) / f32(std::max(1u, blocks - 1)) * f32(path.size() - 1);
            const size_t i = std::min(size_t(t), path.size() - 2);
            const f32 u = t - f32(i);
            listener.position = path[i] + (path[i + 1] - path[i]) * u;
            const core::Vec3 d = path[i + 1] - path[i];
            if (core::length(d) > 1e-4f) yaw = std::atan2(d.y, d.x) * 180.0f / 3.14159265f;
        }
        const f32 yr = yaw * 3.14159265f / 180.0f;
        listener.forward = {std::cos(yr), std::sin(yr), 0};
        world.update(1.0f / 60.0f, listener);
        system.render(mix.data(), block);
        for (f32 s : mix) {
            sum2 += f64(s) * s;
            peak = std::max(peak, f64(std::fabs(s)));
            out.push_back(i16(std::clamp(s, -1.0f, 1.0f) * 32767.0f));
        }
        const std::string st = world.status();
        if ((b + 1) % 15 == 0) {
            f64 rms = 0;
            for (f32 s : mix) rms += f64(s) * s;
            rms = std::sqrt(rms / mix.size());
            std::printf("t %5.2f s  pos %7.2f %7.2f %6.2f  %2zu instances %2zu voices %zu streams  block rms %6.1f dB  %s\n",
                        (b + 1) / 60.0, listener.position.x, listener.position.y, listener.position.z,
                        system.instanceCount(), system.voiceCount(), system.streamCount(),
                        rms > 0 ? 20 * std::log10(rms) : -999.0, st.c_str());
        }
    }
    const f64 rms = std::sqrt(sum2 / std::max<size_t>(1, out.size()));
    std::printf("rendered %.1f s: rms %.1f dBFS, peak %.1f dBFS -> %s\n", seconds, rms > 0 ? 20 * std::log10(rms) : -999.0,
                peak > 0 ? 20 * std::log10(peak) : -999.0, renderPath.c_str());
    writeWav(renderPath, out, 2, rate);
    return 0;
}
