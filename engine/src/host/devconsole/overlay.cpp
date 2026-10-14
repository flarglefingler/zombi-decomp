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
    auto groups = bindString("dev_overlay", &selection_,
        "0-5 presets, off/all, or comma-separated build,info,scene,profiler,logs,zombinfo");
    groups.defaultValue = "0";
    groups.validate = [](const std::string& value, std::string& error) {
        if (overlay_group::parse(value)) return true;
        error = "wants 0-5, off/all, or build,info,scene,profiler,logs,zombinfo (comma-separated)";
        return false;
    };
    groups.set = [this](const std::string& value) {
        selection_ = value;
        groups_ = *overlay_group::parse(value); // validated by the registry
        labelLayout_.clear();
        zombiesAge_ = 1e9f;
    };
    console.registry().add(std::move(groups));
    console.registry().add(bindFloat("dev_overlay_scale", &scale_,
        "Overlay size relative to 13-point text; independent of con_font", 1, .5f, 2));
    console.registry().add(bindBool("dev_entity_lines", &entityLines_,
        "Draw connector lines from zombie labels to their anchors", false));
    console.registry().add(bindFloat("dev_entity_distance", &entityDistance_,
        "Zombie labels: maximum zombie label distance in metres (1 m exit margin)", 40, 1, 500));
    console.registry().add(bindInt("dev_entity_limit", &entityLimit_,
        "Zombie labels: maximum labels; visible labels keep priority, new labels nearest first", 12, 1, 64));
}

void Overlay::frame(f32 dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    zombiesAge_ += dt;
    const f32 ms = dt * 1000.0f;
    frameMs_ = measured_ ? frameMs_ + (ms - frameMs_) * 0.05f : ms;  // about 20 frames' memory
    measured_ = true;
    if (has(overlay_group::profiler)) {
        frameHistory_[historyNext_] = ms;
        historyNext_ = (historyNext_ + 1) % frameHistory_.size();
        historyCount_ = std::min(historyCount_ + 1, frameHistory_.size());
    } else {
        historyNext_ = historyCount_ = 0;
    }
}

std::vector<std::string> Overlay::lines() {
    std::vector<std::string> out;
    if (has(overlay_group::build)) out.push_back("ZOMBI " + buildInfo());
    if (!has(overlay_group::info)) return out;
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
    if (player && player->sessionStarted()) out.push_back(zombieLine_);
    std::string time = format("time: %.2f s", time_::TIME_Get());
    if (timescale_ && *timescale_ != 1.0f) time += format("  timescale: %g", *timescale_);
    out.push_back(time);
    return out;
}

void Overlay::refreshZombies() {
    if (zombieLevel_ != link_.level || zombieWorlds_ != link_.worlds) {
        zombiesAge_ = 1e9f;
        labelLayout_.clear();
    }
    // Labels must follow the current pose. Other modes only need the aggregate at 4 Hz.
    if (!labels() && zombiesAge_ < 0.25f) return;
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
        if (!labels() || !z.actor || !z.puppet || (z.status != 0 && z.status != 1)) continue;
        Entity e;
        e.id = reinterpret_cast<uintptr_t>(z.spawner); // identity only; never dereferenced from the cache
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
    if (has(overlay_group::profiler)) y = drawProfiler(text, x, y, width, bottom, pad);
    if (has(overlay_group::logs)) {
        if (has(overlay_group::profiler)) y += pad;
        y = drawWarnings(text, x, y, width, bottom, pad);
    }
    return y;
}

f32 Overlay::drawProfiler(TextRenderer& text, f32 x, f32 y, f32 width, f32 bottom, f32 pad) {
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
    return panel(text, x, y, width, bottom, pad, "CPU (ms, previous frame)", cpu);
}

f32 Overlay::drawWarnings(TextRenderer& text, f32 x, f32 y, f32 width, f32 bottom, f32 pad) {
    std::vector<std::string> warnings;
    for (auto it = console_.lines().rbegin(); it != console_.lines().rend() && warnings.size() < 4; ++it)
        if (it->level == Level::Warn || it->level == Level::Error)
            warnings.push_back(it->text);
    std::reverse(warnings.begin(), warnings.end());
    if (warnings.empty()) warnings.push_back("none");
    return panel(text, x, y, width, bottom, pad, "warnings/errors", warnings, kWarn);
}

void Overlay::drawEntities(TextRenderer& text, u32 width, u32 height, f32 top, f32 pad,
                           std::vector<LabelBox> obstacles) {
    if (!link_.camera || !link_.player || !link_.player->sessionStarted()) {
        labelLayout_.clear();
        return;
    }
    const auto& cam = link_.camera();
    if (!(cam.fovY > 0 && cam.fovY < 3.14f)) return;
    const core::Mat4 view = cam.view();
    const f32 focal = height / (2 * std::tan(cam.fovY * .5f));
    struct Candidate { const Entity* entity; f32 distance, x, y; size_t priority; };
    std::vector<Candidate> candidates;
    for (const auto& e : entities_) {
        const bool wasVisible = labelLayout_.visible(e.id);
        const f32 distance = core::length(e.position - cam.position);
        if (distance > entityDistance_ + (wasVisible ? 1.0f : 0.0f)) continue;
        // Host debug bound, not a game bone/visibility test: a 2 m body around the feet.
        // Keep partially visible bodies labelled even when the point above their head is offscreen.
        const auto centre = view.transformPoint(e.position + core::Vec3{0, 0, 1});
        if (centre.z >= -.05f) continue;
        const f32 cx = width * .5f + focal * centre.x / -centre.z;
        const f32 cy = height * .5f - focal * centre.y / -centre.z;
        const f32 radius = focal / -centre.z + (wasVisible ? pad : 0.0f);
        if (!std::isfinite(cx) || !std::isfinite(cy) || cx + radius < 0 || cx - radius > width ||
            cy + radius < top || cy - radius > height) continue;
        const auto point = view.transformPoint(e.position + core::Vec3{0, 0, 2});
        const f32 sx = point.z < -.05f ? width * .5f + focal * point.x / -point.z : cx;
        const f32 sy = point.z < -.05f ? height * .5f - focal * point.y / -point.z : cy;
        if (!std::isfinite(sx) || !std::isfinite(sy)) continue;
        candidates.push_back({&e, distance, std::clamp(sx, pad, width - pad),
                              std::clamp(sy, top + pad, height - pad), labelLayout_.priority(e.id)});
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.priority != b.priority ? a.priority < b.priority : a.distance < b.distance;
    });
    labelLayout_.begin({pad, top + pad, width - 2 * pad, height - top - 2 * pad}, obstacles, pad);
    struct Label { LabelBox box; f32 x, y; std::string title; std::vector<std::string> details; bool dead; };
    std::vector<Label> placed;
    for (const auto& c : candidates) {
        std::vector<std::string> details(c.entity->lines.begin() + 1, c.entity->lines.end());
        const std::string title = c.entity->lines[0] + format(" - %.1f m%s", c.distance, c.entity->dead ? " DEAD" : "");
        size_t columns = TextRenderer::columns(title);
        for (const auto& line : details) columns = std::max(columns, TextRenderer::columns(line));
        const f32 w = f32(columns) * text.charWidth() + 2 * pad;
        const f32 h = c.entity->lines.size() * text.lineHeight() + 2 * pad;
        const auto box = labelLayout_.place(c.entity->id, c.x, c.y, w, h);
        if (!box) continue;
        placed.push_back({*box, c.x, c.y, title, std::move(details), c.entity->dead});
        if (placed.size() >= size_t(entityLimit_)) break;
    }
    // Draw connector lines before label text, and clip them around the diagnostics panels.
    auto line = [&](f32 start, f32 end, f32 fixed, bool horizontal) {
        if (start > end) std::swap(start, end);
        std::vector<std::pair<f32, f32>> spans{{start, end}};
        for (const auto& b : obstacles) {
            const f32 lo = horizontal ? b.y : b.x, hi = lo + (horizontal ? b.h : b.w);
            if (fixed < lo || fixed > hi) continue;
            const f32 from = horizontal ? b.x : b.y, to = from + (horizontal ? b.w : b.h);
            std::vector<std::pair<f32, f32>> clipped;
            for (const auto& span : spans) {
                if (span.second <= from || span.first >= to) clipped.push_back(span);
                else {
                    if (span.first < from) clipped.push_back({span.first, from});
                    if (span.second > to) clipped.push_back({to, span.second});
                }
            }
            spans = std::move(clipped);
        }
        for (const auto& span : spans)
            if (span.second > span.first)
                text.rect(horizontal ? span.first : fixed, horizontal ? fixed : span.first,
                          horizontal ? span.second - span.first : 1, horizontal ? 1 : span.second - span.first,
                          {190, 190, 190, 150});
    };
    for (const auto& p : placed) obstacles.push_back(p.box);
    if (entityLines_) {
        for (const auto& p : placed) {
            const f32 ex = std::clamp(p.x, p.box.x, p.box.x + p.box.w);
            const f32 ey = std::clamp(p.y, p.box.y, p.box.y + p.box.h);
            line(p.x, ex, p.y, true);
            line(p.y, ey, ex, false);
        }
    }
    for (const auto& p : placed)
        panel(text, p.box.x, p.box.y, p.box.w, f32(height) - pad, pad, p.title, p.details, p.dead ? kMuted : kText);
    labelLayout_.end();
}

void Overlay::draw(TextRenderer& text, u32 width, u32 height, f32 top, f32 scale) {
    const f32 cw = text.charWidth(), lh = text.lineHeight(), pad = std::round(8 * scale);
    if (!on() || width < 4 * pad || height <= top + 2 * pad + lh) return;
    if (cw != lastCharWidth_ || lh != lastLineHeight_) {
        // Cached widths/offsets use pixels; shrinking must not retain the old larger boxes.
        labelLayout_.clear();
        lastCharWidth_ = cw;
        lastLineHeight_ = lh;
    }
    if ((has(overlay_group::info) || labels()) && link_.player && link_.player->sessionStarted())
        refreshZombies();
    auto status = lines();
    const bool showStatus = !status.empty() || has(overlay_group::scene);
    const std::string title = status.empty() ? "scene" : status.front();
    if (!status.empty()) status.erase(status.begin());
    if (has(overlay_group::scene)) {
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
    if (diagnostics() && width >= 98 * cw + 6 * pad)
        panelWidth = std::min(panelWidth, width - 50 * cw - 5 * pad);
    const f32 bottom = height - pad;
    const f32 leftBottom = showStatus ? panel(text, pad, top + pad, panelWidth, bottom, pad, title, status) : top;
    std::vector<LabelBox> obstacles;
    if (showStatus) obstacles.push_back({pad, top + pad, panelWidth, leftBottom - top - pad});
    if (diagnostics()) {
        const bool beside = showStatus && width - panelWidth - 3 * pad >= 48 * cw;
        const f32 x = beside ? width - std::min(54 * cw + 2 * pad, width - panelWidth - 3 * pad) - pad : pad;
        const f32 w = beside ? width - x - pad : std::min(f32(width) - 2 * pad, 54 * cw + 2 * pad);
        const f32 y = beside ? top + pad : leftBottom + pad;
        const f32 end = drawDiagnostics(text, x, y, w, bottom, pad);
        obstacles.push_back({x, y, w, std::max(0.0f, end - y)});
    }
    if (labels()) drawEntities(text, width, height, top, pad, std::move(obstacles));
    else labelLayout_.clear();
}

}  // namespace devconsole
