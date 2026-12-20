#include "Overlay/CoopHud.h"

#include <algorithm>
#include <cmath>

#include "Abi/Coop.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/Movie.h"
#include "FIRe/TextLayout.h"
#include "K3D/WorldVisuals.h"
#include "Overlay/NameTagPlace.h"
#include "Tools/Play/CoopLobby.h"

namespace Host::Overlay {
namespace {
using namespace LyN::FIRe;

// TextField retains its definition. Keep each style alive for the lifetime of the HUD.
const EditTextDef& fieldStyle(bool chat, bool shadow) {
    static const EditTextDef style = [] {
        EditTextDef def;
        def.flags = EditTextDef::kHasFont | EditTextDef::kHasTextColor | EditTextDef::kNoSelect;
        def.fontId = 299;  // HUD.feu FetteMitD
        def.height = 16 * 20;
        def.bounds = {0, 640 * 20, 0, 40 * 20};
        def.color = {255, 255, 255, 255};
        return def;
    }();
    static const EditTextDef chatStyle = [] {
        auto def = style;
        def.flags |= EditTextDef::kMultiline | EditTextDef::kWordWrap;
        def.bounds = {0, 604 * 20, 0, 120 * 20};
        return def;
    }();
    static const auto dark = [](EditTextDef def) {
        def.color = {0, 0, 0, 255};
        return def;
    };
    static const auto nameShadow = dark(style);
    static const auto chatShadow = dark(chatStyle);
    if (chat) return shadow ? chatShadow : chatStyle;
    return shadow ? nameShadow : style;
}

// Each label reserves three depths for an optional backing, a shadow and plain text.
struct Label {
    MovieClip& list;
    int depth;
    TextField& shadow;
    TextField& text;
    ColorTransform fade;

    static TextField& field(MovieClip& list, int depth, const EditTextDef& style) {
        auto* child = list.childAt(depth);
        if (!child) child = list.addChild(std::make_unique<TextField>(list.movie(), 0, style), depth);
        return static_cast<TextField&>(*child);
    }

    Label(MovieClip& clip, int slot, const std::string& value, float alpha, bool chat, bool system = false)
        : list(clip), depth(slot), shadow(field(clip, slot + 1, fieldStyle(chat, true))),
          text(field(clip, slot + 2, fieldStyle(chat, false))) {
        if (text.text() != value) {
            text.setText(value);
            shadow.setText(value);
        }
        fade.mult[3] = std::lround(256 * std::clamp(alpha, 0.0f, 1.0f));
        shadow.setColorTransform(fade);
        auto color = fade;
        if (system) {
            color.mult[0] = 236;
            color.mult[1] = 151;
            color.mult[2] = 141;
        }
        text.setColorTransform(color);
    }

    void place(i32 x, i32 y) {
        text.setTranslation(x, y);
        // HUD_VIDEO.feu TXT_SUBTITLE places black at (80,80) and white at (40,40) in twips.
        constexpr i32 shadowOffset = 40;
        shadow.setTranslation(x + shadowOffset, y + shadowOffset);
        text.setVisible(true);
        shadow.setVisible(true);
    }

    void background(i32 x, i32 y, i32 w, i32 h, float opacity) {
        constexpr u16 popup = 386;  // HUD_POPUPBCKGND_SHARED_DA
        const Shape* shape = list.movie().shape(popup);
        if (!shape || shape->bounds.xMax <= 0 || shape->bounds.yMax <= 0) return;
        auto* plate = list.childAt(depth);
        if (!plate) plate = list.addChild(list.instantiate(popup), depth);
        Matrix matrix;
        matrix.a = i32(i64(Matrix::kOne) * w / shape->bounds.xMax);
        matrix.d = i32(i64(Matrix::kOne) * h / shape->bounds.yMax);
        matrix.tx = x;
        matrix.ty = y;
        plate->setMatrixWords(matrix);
        auto tint = fade;
        tint.mult[3] = std::lround(tint.mult[3] * opacity);
        plate->setColorTransform(tint);
        plate->setVisible(true);
    }
};

void names(Player& hud, MovieClip& list, const coop::Session* session, int count, const Gear::Mat4& view) {
    const auto& movie = hud.movie();
    const TagView camera = windowTagView(view);
    const auto& stage = movie.stage();
    const u32 width = (stage.xMax - stage.xMin) / 20;
    const u32 height = (stage.yMax - stage.yMin) / 20;
    for (int i = 0; i < count; ++i) {
        coop::NameTag tag;
        if (!session->nameTag(i, tag) || !(tag.alpha > 0)) continue;
        TagPlace place;
        const Gear::Vec3 point{tag.position[0], tag.position[1], tag.position[2]};
        if (!nameTagPlace(camera, LyN::K3D::renderGlobals().ratio, width, height, point, &place) || place.depth > 40 ||
            place.x < -0.05f * width || place.x > 1.05f * width || place.y < -0.05f * height ||
            place.y > 1.05f * height)
            continue;

        Label label(list, 3 * i + 1, tag.text, tag.alpha, false);
        const auto& layout = hud.layout(label.text);
        if (layout.quads.empty()) continue;

        // Centre the visible glyphs, including descenders, above the head point.
        auto bounds = layout.quads.front();
        for (const auto& q : layout.quads) {
            bounds.x0 = std::min(bounds.x0, q.x0);
            bounds.x1 = std::max(bounds.x1, q.x1);
            bounds.y0 = std::min(bounds.y0, q.y0);
            bounds.y1 = std::max(bounds.y1, q.y1);
        }
        const i32 x = std::lround(place.x * 20);
        const i32 h = 29 * 20;
        const i32 y = std::lround(place.y * 20) - h / 2;
        const i32 w = std::max(64 * 20, int(bounds.x1 - bounds.x0) + 28 * 20);
        label.background(x - w / 2, y - h / 2, w, h, 0.35f);
        label.place(x - i32((bounds.x0 + bounds.x1) / 2), y - i32((bounds.y0 + bounds.y1) / 2));
    }
}

}  // namespace

void updateCoopHud(LyN::FIRe::Player& hud, const coop::Session* session, const Gear::Mat4& view,
                   const Tools::CoopLobby& lobby) {
    using namespace LyN::FIRe;
    constexpr auto layerName = "_coopHud";
    static const SpriteDef empty;
    const auto& movie = hud.movie();
    auto& root = hud.root();
    auto* layer = root.childByName(layerName);
    if (!session || !session->active()) {
        if (layer) root.removeChild(layer->depth());
        return;
    }

    const auto lines = lobby.chatLines();
    std::string input;
    const bool typing = lobby.chatTyping(input);
    const int count = session->nameTagCount();
    if (!count && lines.empty() && !typing) {
        if (layer) root.removeChild(layer->depth());
        return;
    }
    if (!layer) {
        auto clip = std::make_unique<MovieClip>(movie, 0, empty, nullptr);
        clip->setName(layerName);
        layer = root.addChild(std::move(clip), std::max(kScriptDepthOffset, root.highestDepth() + 1));
    }
    if (!layer || layer->kind() != DisplayObject::Kind::MovieClip) return;
    auto& list = static_cast<MovieClip&>(*layer);
    for (const auto& [depth, child] : list.children()) child->setVisible(false);

    if (count) names(hud, list, session, count, view);

    // Stack from the bottom edge of the HUD, measuring wrapped lines in twips.
    constexpr i32 left = 16 * 20;
    i32 bottom = movie.stage().yMax - 12 * 20;
    int depth = 3 * coop::kMaxPlayers + 1;
    auto row = [&](const std::string& value, float alpha, bool system, bool prompt) {
        Label label(list, depth, value, alpha, true, system);
        const auto& layout = hud.layout(label.text);
        const i32 height = std::max(20 * 20, i32(std::ceil(layout.textHeight * 20)) + 4 * 20);
        bottom -= height;
        if (prompt) label.background(left - 12 * 20, bottom - 3 * 20, 628 * 20, height + 6 * 20, 0.6f);
        label.place(left, bottom);
        bottom -= (prompt ? 6 : 1) * 20;
        depth += 3;
    };
    if (typing) row("> " + input + "_", 1.0f, false, true);
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) row(it->text, it->alpha, it->system, false);
}

}  // namespace Host::Overlay
