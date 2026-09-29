// zd_viewer: flies around ZOMBI levels.
//
//   zd_viewer [--data <Data dir>] [--map <path part> --worlog <Wor Descriptors.txt>] [world key hex...]
//             [--screenshot out.png] [--size 1600x900] [--camera x,y,z,yawDeg,pitchDeg] [--frames N]
//
// Controls: drag to look, WASD to move, Q/E down/up, Shift for speed, scroll to change speed,
// F torch (hold for the high beam).

#include <mach-o/dyld.h>

#include <cstdlib>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <vector>

#include "core/log.h"
#include "k3d/scene.h"
#include "platform/app.h"
#include "render/renderer.h"

namespace {

constexpr f32 kDegToRad = 3.14159265f / 180.0f;

std::filesystem::path executableDir() {
    char buf[4096];
    u32 size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) != 0) return ".";
    return std::filesystem::canonical(buf).parent_path();
}

// "Wor Descriptors.txt" is a leftover build log shipped with the game; it maps world
// keys to their original source paths (see docs/recon.md).
std::vector<u32> worldsMatching(const std::string& logPath, const std::string& part) {
    std::ifstream in(logPath);
    std::string line;
    std::regex re(R"(Binarizing wor ([0-9A-F]+) \(([^)]*)\))");
    std::vector<u32> keys;
    while (std::getline(in, line)) {
        std::smatch m;
        if (std::regex_search(line, m, re) && m[2].str().find(part) != std::string::npos) {
            keys.push_back(u32(std::stoul(m[1].str(), nullptr, 16)));
        }
    }
    return keys;
}

class Viewer : public platform::AppHandler {
public:
    Viewer(render::Renderer& renderer, render::Camera camera) : renderer_(renderer), camera_(camera) {}

    void update(f32 dt, const platform::Input& in) override {
        if (in.mouseDown) {
            camera_.yaw -= in.mouseDX * 0.004f;
            camera_.pitch -= in.mouseDY * 0.004f;
            camera_.pitch = std::fmax(-1.55f, std::fmin(1.55f, camera_.pitch));
        }
        if (in.scroll != 0) speed_ = std::fmax(0.5f, std::fmin(200.0f, speed_ * std::pow(1.05f, in.scroll)));
        f32 step = speed_ * dt * (in.shift ? 4.0f : 1.0f);
        core::Vec3 move;
        if (in.key('w')) move += camera_.forward();
        if (in.key('s')) move += camera_.forward() * -1.0f;
        if (in.key('d')) move += camera_.right();
        if (in.key('a')) move += camera_.right() * -1.0f;
        if (in.key('e')) move += core::Vec3{0, 0, 1};
        if (in.key('q')) move += core::Vec3{0, 0, -1};
        if (core::length(move) > 0) camera_.position += core::normalize(move) * step;
        updateTorch(dt, in.key('f'));
        fps_ = dt > 0 ? fps_ * 0.9f + (1.0f / dt) * 0.1f : fps_;
    }

    void render(void* commandBuffer, void* pass, u32 width, u32 height) override {
        stats_ = renderer_.encode(commandBuffer, pass, camera_, width, height);
    }

    const char* status() override {
        // The camera as --camera takes it, so a view can be reproduced exactly.
        f32 yaw = std::fmod(camera_.yaw / kDegToRad, 360.0f);
        if (yaw < 0) yaw += 360.0f;
        std::snprintf(status_, sizeof(status_), "%.0f fps · %u draws · camera %.1f,%.1f,%.1f,%.0f,%.0f · speed %.1f",
                      fps_, stats_.drawCalls, camera_.position.x, camera_.position.y, camera_.position.z, yaw,
                      camera_.pitch / kDegToRad, speed_);
        return status_;
    }

private:
    // Temporary viewer torch, like the game's controls: tap F for the torch, hold F to switch
    // the high beam. Remove with Renderer::setTorch once there's a real player.
    void updateTorch(f32 dt, bool down) {
        if (down) {
            torchHeld_ += dt;
            if (torchOn_ && !torchSwitched_ && torchHeld_ >= 0.4f) {
                torchHigh_ = !torchHigh_;
                torchSwitched_ = true;
            }
        } else if (torchHeld_ > 0) {
            if (!torchSwitched_) torchOn_ = !torchOn_;
            torchHeld_ = 0;
            torchSwitched_ = false;
        }
        renderer_.setTorch(torchOn_ ? (torchHigh_ ? 2 : 1) : 0);
    }

    bool torchOn_ = false, torchHigh_ = false, torchSwitched_ = false;
    f32 torchHeld_ = 0;

    render::Renderer& renderer_;
    render::Camera camera_;
    render::FrameStats stats_;
    f32 speed_ = 6.0f;
    f32 fps_ = 0;
    char status_[160] = {};
};

}  // namespace

int main(int argc, char** argv) {
    std::string dataDir = "references/app_339230/depot_339231/Data";
    std::string worLog = "references/ZOMBI-Manager-main/Wor Descriptors.txt";
    std::string mapPart, screenshot, cameraArg;
    u32 frames = 1;
    u32 width = 1600, height = 900;
    std::vector<u32> worlds;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                LOG_ERROR("%s needs a value", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--data") dataDir = value();
        else if (a == "--worlog") worLog = value();
        else if (a == "--map") mapPart = value();
        else if (a == "--screenshot") screenshot = value();
        else if (a == "--camera") cameraArg = value();
        else if (a == "--frames") frames = u32(std::max(1, std::atoi(value().c_str())));
        else if (a == "--size") std::sscanf(value().c_str(), "%ux%u", &width, &height);
        else if (a.rfind("--", 0) == 0) {
            LOG_ERROR("unknown option %s", a.c_str());
            return 2;
        } else {
            char* end = nullptr;
            u32 key = u32(std::strtoul(a.c_str(), &end, 16));
            if (a.empty() || *end != 0) {
                LOG_ERROR("not a world key: %s", a.c_str());
                return 2;
            }
            worlds.push_back(key);
        }
    }
    if (!mapPart.empty()) {
        auto found = worldsMatching(worLog, mapPart);
        LOG_INFO("--map \"%s\": %zu worlds", mapPart.c_str(), found.size());
        worlds.insert(worlds.end(), found.begin(), found.end());
    }
    if (worlds.empty()) {
        LOG_ERROR("no worlds given (pass world keys, or --map <path part>)");
        return 2;
    }

    big::Library library(dataDir);
    LOG_INFO("%zu archives, %zu keys", library.archiveCount(), library.keyCount());
    k3d::Assets assets(library);
    k3d::Scene scene = k3d::buildScene(assets, worlds);
    LOG_INFO("%zu objects, %zu drawn, %zu without a mesh, %zu failed", scene.objectCount, scene.instances.size(),
             scene.objectsWithoutMesh, scene.objectsFailed);

    void* device = platform::createMetalDevice();
    render::Renderer renderer(device, (executableDir() / "shaders").string());
    renderer.setScene(scene, assets);

    render::Camera camera;
    camera.position = scene.focus + core::Vec3{-8, -8, 4};
    camera.yaw = std::atan2(scene.focus.y - camera.position.y, scene.focus.x - camera.position.x);
    camera.pitch = -0.3f;
    if (!cameraArg.empty()) {
        f32 yawDeg = 0, pitchDeg = 0;
        std::sscanf(cameraArg.c_str(), "%f,%f,%f,%f,%f", &camera.position.x, &camera.position.y, &camera.position.z,
                    &yawDeg, &pitchDeg);
        camera.yaw = yawDeg * kDegToRad;
        camera.pitch = pitchDeg * kDegToRad;
    }

    if (!screenshot.empty()) {
        if (const char* t = std::getenv("ZD_TORCH")) renderer.setTorch(u32(std::atoi(t)));  // temporary viewer torch
        bool ok = renderer.renderToPng(camera, width, height, screenshot, frames);
        LOG_INFO("%s %s", ok ? "wrote" : "failed to write", screenshot.c_str());
        return ok ? 0 : 1;
    }

    Viewer viewer(renderer, camera);
    return platform::run("ZOMBI viewer", width, height, device, viewer);
}
