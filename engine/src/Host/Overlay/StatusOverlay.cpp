#include "Overlay/StatusOverlay.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <algorithm>

#include "BigFile/Archive.h"
#include "Objects/GameObject.h"
#include "Overlay/BuildInfo.h"
#include "Render/Renderer.h"
#include "Time/Time.h"
#include "Tools/Play/PlayerSession.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Platform/Platform.h"

// StatusOverlay (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   status_overlay.cpp                 StatusOverlay (the lines)
//   status_overlay_draw.mm             StatusOverlay (attach, draw; its one AppKit call, the window scale, is Platform::windowBackingScale)

namespace Host::Overlay {

namespace {

constexpr f32 kRadToDeg = 57.2957795f;

std::string format(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
std::string format(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    return buf;
}

// An object's name: its .obj's (a copy's model's), without the extension
std::string objectName(const LyN::BigFile::Library& library, OBJ* object) {
    if (!object) return "none";
    std::string name = library.nameOf(LyN::Objects::GameObject::from(object)->key());
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".obj") == 0) name.resize(name.size() - 4);
    return name.empty() ? "?" : name;
}

}  // namespace

StatusOverlay::StatusOverlay() {
    const char* value = Gear::switchGet("ZD_OVERLAY");
    on_ = value && *value && std::string(value) != "0";
}

void StatusOverlay::setLevel(std::string level) {
    level_ = std::move(level);
    zombiesAge_ = 1e9f;
}

void StatusOverlay::frame(f32 dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    zombiesAge_ += dt;
    const f32 ms = dt * 1000.0f;
    frameMs_ = measured_ ? frameMs_ + (ms - frameMs_) * 0.05f : ms;  // about 20 frames' memory
    measured_ = true;
}

std::vector<std::string> StatusOverlay::lines() {
    std::vector<std::string> out;
    out.push_back("ZOMBI " + buildInfo());
    out.push_back(measured_ ? format("fps: %.0f  frame: %.2f ms", frameMs_ > 0 ? 1000.0f / frameMs_ : 0.0f, frameMs_)
                            : std::string("fps: --  frame: -- ms"));
    out.push_back("level: " + level_);
    Host::Tools::PlayerSession* player = source_.player;
    const bool playing = source_.playing && source_.playing() && player && player->spawned();

    if (playing) {
        const Gear::Mat4& m = player->puppetMatrix();
        const PlayerState s = player->state();
        out.push_back(format("feet: %.3f %.3f %.3f", m.at(0, 3), m.at(1, 3), m.at(2, 3)));
        out.push_back(
            format("yaw: %.1f  pitch: %.1f", std::atan2(m.at(1, 1), m.at(0, 1)) * kRadToDeg, s.pitch * kRadToDeg));
        std::string behaviour = format("behaviour: 0x%X", s.behaviour);
        if (s.behaviours[0]) behaviour += std::string(" [") + s.behaviours + "]";
        out.push_back(behaviour);
        out.push_back(format("health: %.0f/%.0f%s  stamina: %.0f%%", s.health, s.maxHealth, s.dead ? " dead" : "",
                             s.stamina * 100.0f));
        std::string weapon =
            "weapon: " + (source_.library ? objectName(*source_.library, s.weaponObject) : std::string("?"));
        if (s.weaponObject && s.weaponFireArm)
            weapon += format("  clip: %d/%d  reserve: %d", s.weaponClip, s.weaponClipCapacity, s.weaponReserve);
        out.push_back(weapon);
    } else if (source_.camera) {
        const Host::Render::Camera& c = source_.camera();
        out.push_back(format("camera: %.3f %.3f %.3f (flying)", c.position.x, c.position.y, c.position.z));
        out.push_back(format("yaw: %.1f  pitch: %.1f", c.yaw * kRadToDeg, c.pitch * kRadToDeg));

        // The viewer's status, as the window title showed it: the camera as --camera takes it, the
        // draws, the camera's sector and the sound areas, one per line (its first part, the frame
        // rate, is above). Its separators and the game's Latin-1 names drawn as ASCII.
        if (const char* s = source_.status ? source_.status() : nullptr) {
            std::string text;
            for (const unsigned char* b = reinterpret_cast<const unsigned char*>(s); *b; b++) {
                if (b[0] == 0xC2 && b[1] == 0xB7)
                    text += '\n', b++;  // " · "
                else
                    text += *b < 0x80 ? char(*b) : '?';
            }

            bool first = true;
            for (size_t at = 0; at <= text.size();) {
                size_t end = text.find('\n', at);
                if (end == std::string::npos) end = text.size();
                std::string part = text.substr(at, end - at);
                while (!part.empty() && part.front() == ' ') part.erase(0, 1);
                while (!part.empty() && part.back() == ' ') part.pop_back();
                if (!first && !part.empty()) {
                    // The window status predates key/value labels. Keep its data, normalize labels here.
                    unsigned draws = 0;
                    if (std::sscanf(part.c_str(), "%u draws", &draws) == 1 && part.find(" draws") != std::string::npos)
                        part = format("draws: %u", draws);
                    else {
                        for (const char* key : {"camera", "speed", "sector", "sees", "mix"}) {
                            const std::string prefix = std::string(key) + " ";
                            if (part.rfind(prefix, 0) == 0) {
                                part.insert(prefix.size() - 1, ":");
                                break;
                            }
                        }
                    }

                    out.push_back(part);
                }

                first = false;
                at = end + 1;
            }
        }
    }

    if (player && player->sessionStarted()) {
        refreshZombies();
        out.push_back(zombieLine_);
    }

    out.push_back(format("time: %.2f s", LyN::Time::TIME_Get()));
    return out;
}

void StatusOverlay::refreshZombies() {
    if (zombiesAge_ < 0.25f) return;
    zombiesAge_ = 0;
    u32 alive = 0, dead = 0, awake = 0, cap = 0;
    const auto zombies = source_.player->zombies();
    for (const ZombieState& z : zombies) {
        if (z.status == 0 && z.actor) alive++;
        if (z.status == 1) dead++;
        if (z.actor) awake = z.ragdollsAwake, cap = z.ragdollMax;
    }

    zombieLine_ =
        format("zombies: %u alive, %u dead  spawners: %zu  ragdolls: %u/%u", alive, dead, zombies.size(), awake, cap);
}

namespace {

constexpr Color kText{235, 235, 235, 255}, kBox{0, 0, 0, 150};

// The window's pixels to a point of text: the backing scale of the live window, 1 without one
// (an offscreen render)
f32 pixelScale() { return Host::Platform::windowBackingScale(); }

}  // namespace

void StatusOverlay::attach(Host::Render::Renderer& renderer, Source source, std::string level) {
    source_ = std::move(source);
    setLevel(std::move(level));
    if (!on_) return;
    renderer.setOverlay([this](void* cb, void* texture, u32 w, u32 h) { draw(cb, texture, w, h); });
}

// One flat translucent box and the lines in it, from the top left corner: 13-point text at the
// window's scale, clipped to the frame
void StatusOverlay::draw(void* commandBuffer, void* texture, u32 width, u32 height) {
    const f32 scale = pixelScale();
    text_.begin(width, height, 13 * scale);
    const f32 cw = text_.charWidth(), lh = text_.lineHeight(), pad = std::round(8 * scale);
    if (width < 4 * pad || height < 4 * pad + lh) return;
    const std::vector<std::string> lines = this->lines();
    size_t columns = 0;
    for (const std::string& line : lines) columns = std::max(columns, TextRenderer::columns(line));
    const f32 boxWidth = std::min(f32(width) - 2 * pad, f32(std::min(columns, size_t(80))) * cw + 2 * pad);
    const size_t rows = std::min(lines.size(), size_t((f32(height) - 4 * pad) / lh));
    const size_t maxColumns = size_t(std::max(1.0f, (boxWidth - 2 * pad) / cw));

    text_.rect(pad, pad, boxWidth, 2 * pad + f32(rows) * lh, kBox);
    for (size_t i = 0; i < rows; ++i) text_.text(2 * pad, 2 * pad + f32(i) * lh, lines[i], kText, maxColumns);
    text_.draw(commandBuffer, texture);
}

}  // namespace Host::Overlay
