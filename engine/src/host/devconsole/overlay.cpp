#include "devconsole/overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "big/archive.h"
#include "core/perf.h"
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

Overlay::Overlay(Console& console, const ViewerLink& link) : console_(console), link_(link) {
    console.registry().add(bindInt("dev_overlay", &mode_,
        "0 off; 1 build; 2 player/world; 3 frame times, diagnostics and warnings; 4 zombie labels", 0, 0, 4));
    console.registry().add(bindFloat("dev_entity_distance", &entityDistance_,
        "Overlay 4: maximum zombie label distance, in metres (labels show through walls)", 40, 1, 500));
    console.registry().add(bindInt("dev_entity_limit", &entityLimit_,
        "Overlay 4: maximum labels; nearest first, overlapping labels omitted", 12, 1, 64));
}

void Overlay::frame(f32 dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    zombiesAge_ += dt;
    const f32 ms = dt * 1000.0f;
    frameMs_ = measured_ ? frameMs_ + (ms - frameMs_) * 0.05f : ms;  // about 20 frames' memory
    measured_ = true;
    if (mode_ == 3) {
        frameHistory_[historyNext_] = ms;
        historyNext_ = (historyNext_ + 1) % frameHistory_.size();
        historyCount_ = std::min(historyCount_ + 1, frameHistory_.size());
    } else {
        historyNext_ = historyCount_ = 0;
    }
}

std::vector<std::string> Overlay::lines() {
    std::vector<std::string> out;
    if (!on()) return out;
    out.push_back("ZOMBI " + buildInfo());
    if (mode_ == 1) return out;
    out.push_back(measured_ ? format("fps: %.0f  frame: %.2f ms", frameMs_ > 0 ? 1000.0f / frameMs_ : 0.0f, frameMs_)
                            : std::string("fps: --  frame: -- ms"));
    out.push_back("level: " + link_.level);
    tools::PlayerSession* player = link_.player;
    const bool playing = link_.playing && link_.playing() && player && player->spawned();
    if (playing) {
        const core::Mat4& m = player->puppetMatrix();
        const zd_PlayerState s = player->state();
        out.push_back(format("feet: %.3f %.3f %.3f", m.at(0, 3), m.at(1, 3), m.at(2, 3)));
        out.push_back(format("yaw: %.1f  pitch: %.1f", std::atan2(m.at(1, 1), m.at(0, 1)) * kRadToDeg, s.pitch * kRadToDeg));
        std::string behaviour = format("behaviour: 0x%X", s.behaviour);
        if (s.behaviours[0]) behaviour += std::string(" [") + s.behaviours + "]";
        out.push_back(behaviour);
        out.push_back(format("health: %.0f/%.0f%s  stamina: %.0f%%", s.health, s.maxHealth, s.dead ? " dead" : "", s.stamina * 100.0f));
        std::string weapon = "weapon: " + (link_.library ? objectName(*link_.library, s.weaponObject) : std::string("?"));
        if (s.weaponObject && s.weaponFireArm)
            weapon += format("  clip: %d/%d  reserve: %d", s.weaponClip, s.weaponClipCapacity, s.weaponReserve);
        out.push_back(weapon);
    } else if (link_.camera) {
        const render::Camera& c = link_.camera();
        out.push_back(format("camera: %.3f %.3f %.3f (flying)", c.position.x, c.position.y, c.position.z));
        out.push_back(format("yaw: %.1f  pitch: %.1f", c.yaw * kRadToDeg, c.pitch * kRadToDeg));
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
                if (!first && !part.empty()) {
                    // The window status predates key/value labels. Keep its data, normalize labels here.
                    unsigned draws = 0;
                    if (std::sscanf(part.c_str(), "%u draws", &draws) == 1 && part.find(" draws") != std::string::npos)
                        part = format("draws: %u", draws);
                    else {
                        for (const char* key : {"camera", "speed", "sector", "sees", "mix"}) {
                            const std::string prefix = std::string(key) + " ";
                            if (part.rfind(prefix, 0) == 0) { part.insert(prefix.size() - 1, ":"); break; }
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
    std::string time = format("time: %.2f s", time_::TIME_Get());
    if (timescale_ && *timescale_ != 1.0f) time += format("  timescale: %g", *timescale_);
    out.push_back(time);
    return out;
}

void Overlay::refreshZombies() {
    if (zombieLevel_ != link_.level || zombieWorlds_ != link_.worlds) zombiesAge_ = 1e9f;
    // Labels must follow the current pose. Other modes only need the aggregate at 4 Hz.
    if (mode_ != 4 && zombiesAge_ < 0.25f) return;
    zombiesAge_ = 0;
    zombieLevel_ = link_.level;
    zombieWorlds_ = link_.worlds;
    entities_.clear();
    u32 alive = 0, dead = 0, awake = 0, cap = 0;
    const auto zombies = link_.player->zombies();
    for (const zd_ZombieState& z : zombies) {
        if (z.status == 0 && z.actor) alive++;
        if (z.status == 1) dead++;
        if (z.actor) awake = z.ragdollsAwake, cap = z.ragdollMax;
        if (mode_ != 4 || !z.actor || !z.puppet || (z.status != 0 && z.status != 1)) continue;
        Entity e;
        e.position = z.position;
        e.dead = z.status == 1;
        e.lines[0] = link_.library ? objectName(*link_.library, z.spawner) : "zombie";
        e.lines[1] = format("HP: %.0f/%.0f  brain: %d  behaviour: %d", z.health, z.maxHealth, z.brainState, z.behaviour);
        e.lines[2] = format("action: %d/%d  path: %d/%d  apply: %d/%d", z.action, z.nodeAction,
                            z.pathOutcome, z.pathCrossing, z.actorApplies, z.puppetApplies);
        e.lines[3] = "target: " + (link_.library ? objectName(*link_.library, z.target) : std::string("?")) +
                     format("  speed: %.2f m/s", z.speed);
        entities_.push_back(std::move(e));
    }
    zombieLine_ = format("zombies: %u alive, %u dead  spawners: %zu  ragdolls: %u/%u", alive, dead, zombies.size(), awake, cap);
}

namespace {
constexpr Color kText{235, 235, 235, 255}, kMuted{175, 175, 175, 255};
constexpr Color kPanel{0, 0, 0, 150}, kWarn{255, 195, 100, 255};

// A single panel, bounded by the output texture and the open console. No text spills out.
f32 panel(TextRenderer& text, f32 x, f32 y, f32 width, f32 bottom, f32 pad,
          const std::string& title, const std::vector<std::string>& lines, Color color = kText) {
    const f32 lh = text.lineHeight();
    if (width < 4 * text.charWidth() || bottom - y < 2 * pad + lh) return y;
    const size_t rows = std::min(lines.size(), size_t((bottom - y - 2 * pad) / lh) - 1);
    const f32 h = 2 * pad + (rows + 1) * lh;
    const size_t columns = size_t(std::max(1.0f, (width - 2 * pad) / text.charWidth()));
    text.rect(x, y, width, h, kPanel);
    text.text(x + pad, y + pad, title, kText, columns);
    for (size_t i = 0; i < rows; ++i)
        text.text(x + pad, y + pad + (i + 1) * lh, lines[i], color, columns);
    return y + h;
}
}  // namespace

f32 Overlay::drawDiagnostics(TextRenderer& text, f32 x, f32 y, f32 width, f32 bottom, f32 pad) {
    const f32 lh = text.lineHeight();
    std::vector<std::string> timing;
    if (historyCount_) {
        auto sorted = frameHistory_;
        std::sort(sorted.begin(), sorted.begin() + historyCount_);
        double sum = 0;
        for (size_t i = 0; i < historyCount_; ++i) sum += sorted[i];
        timing.push_back(format("avg: %.2f  p95: %.2f  max: %.2f", sum / historyCount_,
                               sorted[size_t(std::ceil(historyCount_ * .95)) - 1], sorted[historyCount_ - 1]));
        timing.push_back(format("samples: %zu", historyCount_));
    } else timing.push_back("samples: 0 (offscreen)");
    y = panel(text, x, y, width, bottom, pad, "frame interval (ms)", timing);
    const f32 graphHeight = 4 * lh;
    if (historyCount_ && y + graphHeight + lh + pad <= bottom) {
        f32 peak = 33.34f;
        for (size_t i = 0; i < historyCount_; ++i) peak = std::max(peak, frameHistory_[i]);
        const f32 ceiling = std::min(100.0f, std::ceil(peak / 10.0f) * 10.0f);
        text.rect(x, y, width, graphHeight + lh + pad, kPanel);
        text.text(x + pad, y, format("scale: %.0f ms  guide: 16.67 ms", ceiling), kMuted,
                  size_t(std::max(1.0f, (width - 2 * pad) / text.charWidth())));
        const f32 base = y + lh + graphHeight;
        const f32 step = (width - 2 * pad) / frameHistory_.size();
        const size_t first = (historyNext_ + frameHistory_.size() - historyCount_) % frameHistory_.size();
        for (size_t i = 0; i < historyCount_; ++i) {
            const f32 ms = frameHistory_[(first + i) % frameHistory_.size()];
            const f32 h = std::min(ms / ceiling, 1.0f) * graphHeight;
            const Color c = ms <= 16.9f ? kMuted : ms <= 33.4f ? kWarn : Color{255, 108, 108, 255};
            text.rect(x + pad + (frameHistory_.size() - historyCount_ + i) * step, base - h, step, h, c);
        }
        text.rect(x + pad, base - graphHeight * 16.6667f / ceiling, width - 2 * pad, 1, kText);
        y = base + pad;
    }
    y += pad;
    std::vector<std::string> cpu;
    if (core::perf::enabled()) {
        const auto& sample = core::perf::samples[(core::perf::sampled + core::perf::samples.size() - 1) % core::perf::samples.size()];
        if (sample[core::perf::Frame] > 0) {
            for (auto slot : {core::perf::Update, core::perf::ObjectPass, core::perf::Motion, core::perf::Fire,
                              core::perf::Sound, core::perf::RenderEncode, core::perf::DrawableWait, core::perf::Events})
                cpu.push_back(format("%-15s: %7.2f", core::perf::names[slot], sample[slot]));
        } else cpu.push_back("samples: 0");
    } else cpu.push_back("profiling: off");
    y = panel(text, x, y, width, bottom, pad, "CPU (ms, previous frame)", cpu) + pad;
    std::vector<std::string> warnings;
    for (auto it = console_.lines().rbegin(); it != console_.lines().rend() && warnings.size() < 4; ++it)
        if (it->level == Level::Warn || it->level == Level::Error)
            warnings.push_back(it->text);
    std::reverse(warnings.begin(), warnings.end());
    if (warnings.empty()) warnings.push_back("none");
    return panel(text, x, y, width, bottom, pad, "warnings/errors", warnings, kWarn);
}

void Overlay::drawEntities(TextRenderer& text, u32 width, u32 height, f32 top, f32 leftWidth, f32 leftBottom, f32 pad) {
    if (!link_.camera || !link_.player || !link_.player->sessionStarted()) return;
    const auto& cam = link_.camera();
    if (!(cam.fovY > 0 && cam.fovY < 3.14f)) return;
    const core::Mat4 view = cam.view();
    const f32 focal = height / (2 * std::tan(cam.fovY * .5f));
    struct Candidate { const Entity* entity; f32 distance; };
    std::vector<Candidate> candidates;
    for (const auto& e : entities_) {
        const f32 distance = core::length(e.position - cam.position);
        if (distance <= entityDistance_) candidates.push_back({&e, distance});
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.distance < b.distance; });
    struct Box { f32 x, y, w, h; };
    std::vector<Box> occupied{{pad, top + pad, leftWidth, leftBottom - top - pad}};
    i32 drawn = 0;
    for (const auto& c : candidates) {
        // Debug anchor two metres above the puppet's feet, not an inferred game bone position.
        const auto point = view.transformPoint(c.entity->position + core::Vec3{0, 0, 2});
        if (point.z >= -.05f) continue;
        const f32 sx = width * .5f + focal * point.x / -point.z;
        const f32 sy = height * .5f - focal * point.y / -point.z;
        if (!std::isfinite(sx) || !std::isfinite(sy) || sx < pad || sx > width - pad || sy < top + pad || sy > height - pad) continue;
        std::vector<std::string> details(c.entity->lines.begin() + 1, c.entity->lines.end());
        const std::string title = c.entity->lines[0] + format(" - %.1f m%s", c.distance, c.entity->dead ? " DEAD" : "");
        size_t columns = TextRenderer::columns(title);
        for (const auto& line : details) columns = std::max(columns, TextRenderer::columns(line));
        const f32 w = std::min(f32(columns) * text.charWidth() + 2 * pad, f32(width) - 2 * pad);
        const f32 h = c.entity->lines.size() * text.lineHeight() + 2 * pad;
        if (h > height - top - 2 * pad) return;
        const Box box{std::clamp(sx - w * .5f, pad, width - pad - w), std::clamp(sy - h, top + pad, height - pad - h), w, h};
        bool overlaps = false;
        for (const auto& b : occupied)
            if (box.x < b.x + b.w + pad && box.x + w + pad > b.x && box.y < b.y + b.h + pad && box.y + h + pad > b.y) overlaps = true;
        if (overlaps) continue;
        panel(text, box.x, box.y, w, f32(height) - pad, pad, title, details, c.entity->dead ? kMuted : kText);
        occupied.push_back(box);
        if (++drawn >= entityLimit_) break;
    }
}

void Overlay::draw(TextRenderer& text, u32 width, u32 height, f32 top, f32 scale) {
    const f32 cw = text.charWidth(), lh = text.lineHeight(), pad = std::round(8 * scale);
    if (width < 4 * pad || height <= top + 2 * pad + lh) return;
    auto status = lines();
    const std::string title = status.front();
    status.erase(status.begin());
    if (mode_ == 3) {
        status.push_back(format("output: %ux%u px  worlds: %zu", width, height, link_.worlds.size()));
        if (link_.camera) {
            const auto& c = link_.camera();
            status.push_back(format("view: %.2f,%.2f,%.2f  FOV: %.1f", c.position.x, c.position.y, c.position.z, c.fovY * kRadToDeg));
        }
        if (link_.scene) {
            const auto& s = *link_.scene;
            status.push_back(format("scene parts: %zu  hidden: %zu  lights: %zu", s.instances.size(), s.hiddenInstances.size(), s.lights.size()));
            status.push_back(format("scene sound sources: %zu  collision: %zu", s.soundObjects.size(), s.collisionObjects.size()));
        }
        if (link_.player && link_.player->sessionStarted())
            status.push_back(format("runtime objects: %zu", link_.player->objects().all().size()));
        if (link_.renderer) {
            const auto& sectors = link_.renderer->sectorStatus();
            if (!sectors.empty() && link_.playing && link_.playing()) status.push_back("visibility: " + sectors);
            const auto& d = link_.renderer->debugSettings();
            status.push_back(format("culling: sectors: %d  frustum: %d  lights: %d", d.sectors, d.frustumCulling, d.lightCulling));
            status.push_back(format("nav: %d  layer: %u  collision: %u  view: %u", d.navMesh, d.navLayer, d.collision, d.debugView));
        }
    }
    size_t columns = TextRenderer::columns(title);
    for (const auto& line : status) columns = std::max(columns, TextRenderer::columns(line));
    f32 panelWidth = std::min(f32(width) - 2 * pad, f32(std::min(columns, size_t(80))) * cw + 2 * pad);
    if (mode_ == 3 && width >= 98 * cw + 6 * pad)
        panelWidth = std::min(panelWidth, width - 50 * cw - 5 * pad);
    const f32 bottom = height - pad;
    const f32 leftBottom = panel(text, pad, top + pad, panelWidth, bottom, pad, title, status);
    if (mode_ == 3) {
        const bool beside = width - panelWidth - 3 * pad >= 48 * cw;
        const f32 x = beside ? width - std::min(54 * cw + 2 * pad, width - panelWidth - 3 * pad) - pad : pad;
        const f32 w = beside ? width - x - pad : std::min(f32(width) - 2 * pad, 54 * cw + 2 * pad);
        drawDiagnostics(text, x, beside ? top + pad : leftBottom + pad, w, bottom, pad);
    }
    if (mode_ == 4) drawEntities(text, width, height, top, panelWidth, leftBottom, pad);
}

}  // namespace devconsole
