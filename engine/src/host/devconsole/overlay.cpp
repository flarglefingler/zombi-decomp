#include "devconsole/overlay.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "big/archive.h"
#include "devconsole/build_info.h"
#include "obj/game_object.h"
#include "render/renderer.h"
#include "time/time.h"
#include "tools/player_session.h"

namespace devconsole {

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
std::string objectName(const big::Library& library, zd_OBJ* object) {
    if (!object) return "none";
    std::string name = library.nameOf(obj::GameObject::from(object)->key());
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".obj") == 0) name.resize(name.size() - 4);
    return name.empty() ? "?" : name;
}

}  // namespace

Overlay::Overlay(Console& console, const ViewerLink& link) : link_(link) {
    console.registry().add(bindBool("dev_overlay", &on_,
                                    "Text at the top left: the build, frame rate, level state, position, behaviour, health, "
                                    "stamina, weapon, zombies and game time"));
}

void Overlay::frame(f32 dt) {
    zombiesAge_ += dt;
    if (dt <= 0) return;
    const f32 ms = dt * 1000.0f;
    frameMs_ = measured_ ? frameMs_ + (ms - frameMs_) * 0.05f : ms;  // about 20 frames' memory
    measured_ = true;
}

std::vector<std::string> Overlay::lines() {
    std::vector<std::string> out;
    out.push_back("zd_viewer " + buildInfo());
    out.push_back(measured_ ? format("fps %.0f  %.2f ms", frameMs_ > 0 ? 1000.0f / frameMs_ : 0.0f, frameMs_)
                            : std::string("fps -  (offscreen render)"));
    out.push_back("level " + link_.level);
    tools::PlayerSession* player = link_.player;
    const bool playing = link_.playing && link_.playing() && player && player->spawned();
    if (playing) {
        const core::Mat4& m = player->puppetMatrix();
        const zd_PlayerState s = player->state();
        out.push_back(format("feet %.3f %.3f %.3f  yaw %.1f  pitch %.1f", m.at(0, 3), m.at(1, 3), m.at(2, 3),
                             std::atan2(m.at(1, 1), m.at(0, 1)) * kRadToDeg, s.pitch * kRadToDeg));
        std::string behaviour = format("behaviour 0x%X", s.behaviour);
        if (s.behaviours[0]) behaviour += std::string(" [") + s.behaviours + "]";
        out.push_back(behaviour);
        out.push_back(format("health %.0f/%.0f%s  stamina %.0f%%", s.health, s.maxHealth, s.dead ? " dead" : "", s.stamina * 100.0f));
        std::string weapon = "weapon " + (link_.library ? objectName(*link_.library, s.weaponObject) : std::string("?"));
        if (s.weaponObject && s.weaponFireArm)
            weapon += format("  clip %d/%d  reserve %d", s.weaponClip, s.weaponClipCapacity, s.weaponReserve);
        out.push_back(weapon);
    } else if (link_.camera) {
        const render::Camera& c = link_.camera();
        out.push_back(format("camera %.3f %.3f %.3f  yaw %.1f  pitch %.1f  (flying)", c.position.x, c.position.y, c.position.z,
                             c.yaw * kRadToDeg, c.pitch * kRadToDeg));
        // The viewer's status, as the window title showed it: the camera as --camera takes it, the
        // draws, the camera's sector and the sound areas, one per line (its first part, the frame
        // rate, is above). Its separators and the game's Latin-1 names drawn as ASCII.
        if (const char* s = link_.status ? link_.status() : nullptr) {
            std::string text;
            for (const unsigned char* b = reinterpret_cast<const unsigned char*>(s); *b; b++) {
                if (b[0] == 0xC2 && b[1] == 0xB7) text += '\n', b++;  // " · "
                else text += *b < 0x80 ? char(*b) : '?';
            }
            bool first = true;
            for (size_t at = 0; at <= text.size();) {
                size_t end = text.find('\n', at);
                if (end == std::string::npos) end = text.size();
                std::string part = text.substr(at, end - at);
                while (!part.empty() && part.front() == ' ') part.erase(0, 1);
                while (!part.empty() && part.back() == ' ') part.pop_back();
                if (!first && !part.empty()) out.push_back(part);
                first = false;
                at = end + 1;
            }
        }
    }
    if (player && player->sessionStarted()) {
        if (zombiesAge_ >= 0.25f) {  // the list is long (every spawner): four times a second
            zombiesAge_ = 0;
            u32 alive = 0, dead = 0, awake = 0, cap = 0;
            const std::vector<zd_ZombieState> zombies = player->zombies();
            for (const zd_ZombieState& z : zombies) {
                if (z.status == 0 && z.actor) alive++;
                if (z.status == 1) dead++;
                if (z.actor) awake = z.ragdollsAwake, cap = z.ragdollMax;  // the enemy manager's
            }
            zombieLine_ = zombies.empty() ? std::string("zombies: no spawners")
                                          : format("zombies %u alive, %u dead (%zu spawners)  ragdolls awake %u/%u", alive, dead,
                                                   zombies.size(), awake, cap);
        }
        out.push_back(zombieLine_);
    }
    std::string time = format("game time %.2f s", time_::TIME_Get());
    if (timescale_ && *timescale_ != 1.0f) time += format("  timescale %g", *timescale_);
    out.push_back(time);
    return out;
}

void Overlay::draw(TextRenderer& text, f32 top, f32 scale) {
    const f32 cw = text.charWidth(), lh = text.lineHeight();
    const f32 margin = std::round(8 * scale);
    f32 y = top + margin;
    for (const std::string& line : lines()) {
        const f32 w = f32(TextRenderer::columns(line)) * cw;
        text.rect(margin - std::round(cw * 0.4f), y, w + std::round(cw * 0.8f), lh, {0, 0, 0, 150});
        text.text(margin, y + std::round((lh - text.lineHeight()) * 0.5f), line, {235, 235, 235, 255});
        y += lh;
    }
}

}  // namespace devconsole
