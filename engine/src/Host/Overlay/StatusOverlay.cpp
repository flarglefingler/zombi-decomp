// The status overlay's code: the lines of text it shows, and how they are drawn over the finished frame.
//
// - StatusOverlay::lines() and its helpers build the text: the build, the frame rate, the level, and either the
//   player's state (feet, yaw, pitch, behaviour, health, stamina, weapon, zombies) or the free camera and the
//   viewer's status. The printed lines are a contract: the check scripts read them, so their wording is not changed.
// - StatusOverlay::attach() hands the renderer a drawing hook, and draw() paints one flat translucent box with the
//   lines in it, from the top left corner, through the TextRenderer. The window's backing scale (the one AppKit
//   call it needs) is Platform::windowBackingScale.
//
// Was: status_overlay.cpp (the lines), status_overlay_draw.mm (attach, draw).
// Specified by docs/engine.md, The status overlay.
#include "Overlay/StatusOverlay.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include "BigFile/Archive.h"
#include "Camera/View.h"
#include "Gear/Logging/DebugSwitches.h"
#include "K3D/WorldVisuals.h"
#include "Overlay/NameTagPlace.h"
#include "Objects/GameObject.h"
#include "Overlay/BuildInfo.h"
#include "Platform/Platform.h"
#include "Render/Renderer.h"
#include "Time/Time.h"
#include "Tools/Play/CoopLobby.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Overlay {

namespace {

constexpr f32 kRadToDeg = 57.2957795f;

// The room the printf-style helper formats a line in
constexpr size_t kLineBufferSize = 512;

// The frame time's smoothing: each frame moves the average by this share, about 20 frames' memory
constexpr f32 kFrameMsSmoothing = 0.05f;

// The zombie line is made again at most four times a second (the list holds every spawner)
constexpr f32 kZombieRefreshSeconds = 0.25f;

// The UTF-8 bytes of the viewer status' separator " · " (U+00B7), and the first byte that is not ASCII
constexpr unsigned char kUtf8LeadByte = 0xC2;
constexpr unsigned char kMiddleDotTrailByte = 0xB7;
constexpr unsigned char kFirstNonAsciiByte = 0x80;

// How the box is laid out (the overlay is ours; the game has none): 13-point text, 8 points of padding,
// at most 80 columns wide, and the frame must hold four paddings to draw at all
constexpr i32 kFontPoints = 13;
constexpr i32 kPaddingPoints = 8;
constexpr i32 kClipPaddings = 4;
constexpr size_t kMaxBoxColumns = 80;

constexpr Color kText{235, 235, 235, 255}, kBox{0, 0, 0, 150}, kTagRed{205, 40, 40, 255}, kTagShadow{0, 0, 0, 255};
// The chat's system lines (joined, left, died, reborn) [I]: the tag's red, lighter
constexpr Color kChatSystem{235, 150, 140, 255};

std::string format(const char* formatText, ...) __attribute__((format(printf, 1, 2)));
std::string format(const char* formatText, ...) {
    char buffer[kLineBufferSize];
    va_list arguments;
    va_start(arguments, formatText);
    std::vsnprintf(buffer, sizeof(buffer), formatText, arguments);
    va_end(arguments);

    return buffer;
}

// An object's name: its .obj's (a copy's model's), without the extension
std::string objectName(const LyN::BigFile::Library& library, OBJ* object) {
    if (!object) return "none";
    std::string name = library.nameOf(LyN::Objects::GameObject::from(object)->key());
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".obj") == 0) name.resize(name.size() - 4);
    return name.empty() ? "?" : name;
}

// The window's pixels to a point of text: the backing scale of the live window, 1 without one
// (an offscreen render)
f32 pixelScale() { return Host::Platform::windowBackingScale(); }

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
    frameMs_ = measured_ ? frameMs_ + (ms - frameMs_) * kFrameMsSmoothing : ms;  // about 20 frames' memory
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
        const Gear::Mat4& puppetMatrix = player->puppetMatrix();
        const PlayerState state = player->state();
        out.push_back(
            format("feet: %.3f %.3f %.3f", puppetMatrix.at(0, 3), puppetMatrix.at(1, 3), puppetMatrix.at(2, 3)));
        out.push_back(format("yaw: %.1f  pitch: %.1f",
                             std::atan2(puppetMatrix.at(1, 1), puppetMatrix.at(0, 1)) * kRadToDeg,
                             state.pitch * kRadToDeg));
        std::string behaviour = format("behaviour: 0x%X", state.behaviour);
        if (state.behaviours[0]) behaviour += std::string(" [") + state.behaviours + "]";
        out.push_back(behaviour);
        out.push_back(format("health: %.0f/%.0f%s  stamina: %.0f%%", state.health, state.maxHealth,
                             state.dead ? " dead" : "", state.stamina * 100.0f));
        std::string weapon =
            "weapon: " + (source_.library ? objectName(*source_.library, state.weaponObject) : std::string("?"));
        if (state.weaponObject && state.weaponFireArm)
            weapon +=
                format("  clip: %d/%d  reserve: %d", state.weaponClip, state.weaponClipCapacity, state.weaponReserve);
        out.push_back(weapon);
    } else if (source_.camera) {
        const Host::Render::Camera& camera = source_.camera();
        out.push_back(
            format("camera: %.3f %.3f %.3f (flying)", camera.position.x, camera.position.y, camera.position.z));
        out.push_back(format("yaw: %.1f  pitch: %.1f", camera.yaw * kRadToDeg, camera.pitch * kRadToDeg));

        // The viewer's status, as the window title showed it: the camera as --camera takes it, the
        // draws, the camera's sector and the sound areas, one per line (its first part, the frame
        // rate, is above). Its separators and the game's Latin-1 names drawn as ASCII.
        if (const char* status = source_.status ? source_.status() : nullptr) {
            std::string text;
            for (const unsigned char* byte = reinterpret_cast<const unsigned char*>(status); *byte; byte++) {
                if (byte[0] == kUtf8LeadByte && byte[1] == kMiddleDotTrailByte) {
                    text += '\n';
                    byte++;  // " · "
                } else {
                    text += *byte < kFirstNonAsciiByte ? char(*byte) : '?';
                }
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
                    if (std::sscanf(part.c_str(), "%u draws", &draws) == 1 &&
                        part.find(" draws") != std::string::npos) {
                        part = format("draws: %u", draws);
                    } else {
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
    if (zombiesAge_ < kZombieRefreshSeconds) return;
    zombiesAge_ = 0;
    u32 alive = 0;
    u32 dead = 0;
    u32 awake = 0;
    u32 capacity = 0;
    const auto zombies = source_.player->zombies();

    for (const ZombieState& zombie : zombies) {
        if (zombie.status == 0 && zombie.actor) alive++;
        if (zombie.status == 1) dead++;
        if (zombie.actor) {
            awake = zombie.ragdollsAwake;
            capacity = zombie.ragdollMax;
        }
    }

    zombieLine_ = format("zombies: %u alive, %u dead  spawners: %zu  ragdolls: %u/%u", alive, dead, zombies.size(),
                         awake, capacity);
}

void StatusOverlay::attach(Host::Render::Renderer& renderer, Source source, std::string level) {
    source_ = std::move(source);
    setLevel(std::move(level));
    // (with co-op, from the start: a session the menu's lobby makes later has its tags and chat drawn too)
    if (!on_ && !(source_.coop && source_.player)) return;
    renderer.setOverlay([this](Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture, u32 width,
                               u32 height) { draw(commandBuffer, texture, width, height); },
                        [this] { prepare(); });
}

void StatusOverlay::prepare() {
    drawLines_ = on_ ? lines() : std::vector<std::string>{};
    drawScale_ = pixelScale();  // (AppKit's window list is the main thread's)

    // The co-op chat's lines and the line being typed
    drawChat_.clear();
    drawChatTyping_ = false;
    if (source_.coop && source_.player) {
        const Host::Tools::CoopLobby& lobby = source_.player->coopLobby();
        for (const Host::Tools::CoopLobby::ChatLine& line : lobby.chatLines())
            drawChat_.push_back({line.text, line.alpha, line.system});
        drawChatTyping_ = lobby.chatTyping(drawChatLine_);
    }

    // The name tags the co-op session has this frame, with the camera that renders it
    drawTags_.clear();
    if (const coop::Session* session = source_.coop ? source_.coop() : nullptr) {
        for (int i = 0; i < session->nameTagCount(); i++) {
            coop::NameTag tag;
            if (session->nameTag(i, tag))
                drawTags_.push_back({{tag.position[0], tag.position[1], tag.position[2]}, tag.text, tag.alpha});
        }
        if (source_.playing && source_.playing() && source_.player) {
            // The window's view, as the renderer draws it (else the player's at 60 degrees)
            drawView_ = windowTagView(source_.player->viewMatrix());
        } else if (source_.camera) {
            const Host::Render::Camera& camera = source_.camera();
            const Gear::Vec3 forward = camera.forward();
            const Gear::Vec3 right = camera.right();
            drawView_ = {camera.position,
                         forward,
                         right,
                         {right.y * forward.z - right.z * forward.y, right.z * forward.x - right.x * forward.z,
                          right.x * forward.y - right.y * forward.x},
                         camera.fovY,
                         camera.aspect};
        }
    }
}

// A name over each other player's head [I: the Wii U's gamer tag, the name in white with short red lines either side, is a leftover no
// shipped HUD movie draws (docs/gameplay/zombie_actor_fields.md 6.7), so this is built to that look in the overlay's own text]: the point's
// place in the frame by the camera (the frame's, a point ahead of it inside the field of view), centred above it; not past 40 m
void StatusOverlay::nameTagsDraw(u32 width, u32 height, f32 scale) {
    const f32 charWidth = text_.charWidth();
    const f32 lineHeight = text_.lineHeight();
    const u32 ratio = LyN::K3D::renderGlobals().ratio;

    for (const DrawTag& tag : drawTags_) {
        // (in the game's viewport of the window: NameTagPlace)
        TagPlace place;
        if (!nameTagPlace(drawView_, ratio, width, height, tag.position, &place) || place.depth > 40.0f) continue;
        if (place.x < -0.05f * f32(width) || place.x > 1.05f * f32(width) || place.y < -0.05f * f32(height) ||
            place.y > 1.05f * f32(height))
            continue;

        const f32 centerX = place.x;
        const f32 top = place.y - lineHeight;
        const f32 textWidth = f32(TextRenderer::columns(tag.text)) * charWidth;
        const f32 dash = std::round(0.8f * charWidth * 2.0f);
        const f32 gap = std::round(0.6f * charWidth);
        const f32 thick = std::max(1.0f, std::round(scale * 2.0f));
        const f32 middle = top + lineHeight * 0.5f - thick * 0.5f;
        // (faded as the gamecode says; a black copy a pixel down and right under the name and the dashes, as the game's tag has)
        auto faded = [&](Color color) {
            color.a = u8(std::clamp(f32(color.a) * tag.alpha, 0.0f, 255.0f));
            return color;
        };
        const f32 shadow = std::max(1.0f, std::round(scale));
        const f32 left = centerX - textWidth * 0.5f;
        text_.text(left + shadow, top + shadow, tag.text, faded(kTagShadow));
        text_.rect(left - gap - dash + shadow, middle + shadow, dash, thick, faded(kTagShadow));
        text_.rect(left + textWidth + gap + shadow, middle + shadow, dash, thick, faded(kTagShadow));
        text_.text(left, top, tag.text, faded(kText));
        text_.rect(left - gap - dash, middle, dash, thick, faded(kTagRed));
        text_.rect(left + textWidth + gap, middle, dash, thick, faded(kTagRed));
    }
}

// The co-op chat [I] (ours: the PC game has none; coop.md 12.26): its lines up from the bottom left of the game's viewport
// in the window (as the tags are placed: LyN::K3D::displayViewport), the newest lowest, each with a black copy a pixel down
// and right as the tags have, in the overlay's own text (not the game's HUD font, which only its movies draw); the line
// being typed under them, after a "> ", on a dark box
void StatusOverlay::chatDraw(u32 width, u32 height, f32 scale) {
    if (drawChat_.empty() && !drawChatTyping_) return;

    LyN::K3D::Viewport viewport = LyN::K3D::displayViewport(LyN::K3D::renderGlobals().ratio, width, height);
    if (viewport.width == 0 || viewport.height == 0) viewport = {0, 0, width, height};
    const f32 lineHeight = text_.lineHeight();
    const f32 charWidth = text_.charWidth();
    const f32 padding = std::round(kPaddingPoints * scale);
    const f32 shadow = std::max(1.0f, std::round(scale));
    const f32 left = f32(viewport.x) + 2 * padding;
    const size_t columns = size_t(std::max(1.0f, (f32(viewport.width) * 0.5f - 2 * padding) / charWidth));
    f32 y = f32(viewport.y + viewport.height) - 2 * padding - lineHeight;

    if (drawChatTyping_) {
        const std::string line = "> " + drawChatLine_ + "_";
        text_.rect(left - padding * 0.5f, y - padding * 0.25f, f32(columns) * charWidth + padding,
                   lineHeight + padding * 0.5f, kBox);
        text_.text(left, y, line, kText, columns);
        y -= lineHeight + padding;
    }

    for (size_t i = drawChat_.size(); i-- > 0; y -= lineHeight) {
        const DrawChat& line = drawChat_[i];
        auto faded = [&](Color color) {
            color.a = u8(std::clamp(f32(color.a) * line.alpha, 0.0f, 255.0f));
            return color;
        };
        text_.text(left + shadow, y + shadow, line.text, faded(kTagShadow), columns);
        text_.text(left, y, line.text, faded(line.system ? kChatSystem : kText), columns);
    }
}

// One flat translucent box and the lines in it, from the top left corner: 13-point text at the
// window's scale, clipped to the frame
void StatusOverlay::draw(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture, u32 width,
                         u32 height) {
    const f32 scale = drawScale_;
    text_.begin(width, height, kFontPoints * scale);
    const f32 charWidth = text_.charWidth();
    const f32 lineHeight = text_.lineHeight();
    const f32 padding = std::round(kPaddingPoints * scale);

    if (width < kClipPaddings * padding || height < kClipPaddings * padding + lineHeight) return;
    nameTagsDraw(width, height, scale);
    chatDraw(width, height, scale);
    if (drawLines_.empty()) {
        text_.draw(commandBuffer, texture);
        return;
    }

    const std::vector<std::string>& lines = drawLines_;
    size_t columns = 0;
    for (const std::string& line : lines) columns = std::max(columns, TextRenderer::columns(line));
    const f32 boxWidth =
        std::min(f32(width) - 2 * padding, f32(std::min(columns, kMaxBoxColumns)) * charWidth + 2 * padding);
    const size_t rows = std::min(lines.size(), size_t((f32(height) - kClipPaddings * padding) / lineHeight));
    const size_t maxColumns = size_t(std::max(1.0f, (boxWidth - 2 * padding) / charWidth));

    text_.rect(padding, padding, boxWidth, 2 * padding + f32(rows) * lineHeight, kBox);
    for (size_t i = 0; i < rows; ++i)
        text_.text(2 * padding, 2 * padding + f32(i) * lineHeight, lines[i], kText, maxColumns);
    text_.draw(commandBuffer, texture);
}

}  // namespace Host::Overlay
