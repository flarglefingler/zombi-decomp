#include "fire/player.h"

#include <algorithm>
#include <cmath>

#include "big/archive.h"
#include "core/log.h"
#include "fire/draw.h"
#include "fire/text_field.h"
#include "res/resource.h"

namespace fire {

Player::Player(std::shared_ptr<const Movie> movie, const big::Library& library, std::string language)
    : movie_(std::move(movie)), library_(library), language_(std::move(language)) {
    root_ = std::make_unique<MovieClip>(*movie_, 0, movie_->root());
}

Player::~Player() = default;

// The player's clock is the engine's dt summed in microseconds (0x6B05F0: round(dt x 1e6); the
// player's +8, 0xABFC30), which the movie reads in milliseconds (0xC3A5A0). Its frame period is
// 0x3E80000 / (the 8.8 rate << 8) whole milliseconds (0xAEB158): 33 at 30 fps. A tick
// (0xAF5A7F-0xAF5C30) runs no frame before the next is due; then one frame, from the time it was
// due, or from now when it's more than a period late (the debt dropped), as ZOMBI's players don't
// catch up (their flag 0x40 clear: the catch-up limit 1, 0xAC0F80).
// [I] The clock starts at 0 with the first frame due a period later.
void Player::advance(f32 dt) {
    const u32 rate = movie_->frameRate88();
    if (!rate) return;
    const u32 period = 0x3E80000u / (rate << 8);
    if (!nextFrameMs_) nextFrameMs_ = period;
    clockUs_ += u64(std::llround(f64(dt) * 1e6));
    const u32 now = u32(clockUs_ / 1000);
    if (now - lastFrameMs_ < nextFrameMs_ - lastFrameMs_) return;
    lastFrameMs_ = now - nextFrameMs_ > period ? now : nextFrameMs_;
    nextFrameMs_ = lastFrameMs_ + period;
    root_->advance();
}

void Player::draw(RenderDevice& device) {
    displays_++;
    drawPlayer(*this, device);
    // the layouts of the fields that are gone
    std::erase_if(layouts_, [this](const auto& e) { return e.second.drawn != displays_; });
}

// [I] The power of two a mesh is cached at: the scale's, rounded up, within 2^-11 to 2^11 (the
// 16.16 bounds 0x20 and 0x8000000 of 0xB539B0; its rounding, 0xB539F0, isn't read)
const ShapeMesh& Player::mesh(const Shape& shape, f32 quarterPixelsPerTwip) {
    int e = 0;
    std::frexp(std::max(quarterPixelsPerTwip, 1e-30f), &e);  // scale <= 2^e
    e = std::clamp(e, -11, 11);
    auto& byScale = meshes_[&shape];
    auto it = byScale.find(e);
    if (it == byScale.end()) it = byScale.emplace(e, tessellate(shape, std::ldexp(1.0f, e))).first;
    return it->second;
}

const TextLayout& Player::layout(const TextField& field) {
    CachedLayout& c = layouts_[field.serial()];
    c.drawn = displays_;
    if (c.revision != field.revision()) {
        c.layout = layoutText(field, [this](const std::string& face, u16 fontId) { return font(face, fontId); });
        c.revision = field.revision();
    }
    return c.layout;
}

const Font* Player::font(const std::string& face, u16 fieldFontId) {
    // the movie's font tag (251) of that face, else the field's own
    const FontDef* def = nullptr;
    for (const FontDef& f : movie_->fonts())
        if (f.name == face) def = &f;
    if (!def) def = movie_->font(fieldFontId);
    if (!def) return nullptr;
    const u32 key = def->keyFor(language_);
    auto it = fonts_.find(key);
    if (it == fonts_.end()) {
        std::unique_ptr<Font> f;
        try {
            auto bytes = library_.read(key);
            if (!bytes) throw core::LoadError("not in the archives");
            f = Font::fromResource(res::Resource(std::move(*bytes)));
        } catch (const std::exception& e) {
            LOG_WARN("fire: font %08X (%s): %s", key, def->name.c_str(), e.what());
        }
        it = fonts_.emplace(key, std::move(f)).first;
    }
    return it->second.get();
}

}  // namespace fire
