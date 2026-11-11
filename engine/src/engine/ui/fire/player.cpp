#include "fire/player.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>

#include "big/archive.h"
#include "core/log.h"
#include "fire/as/action_queue.h"
#include "fire/as/extended_events.h"
#include "fire/as/intervals.h"
#include "fire/as/tween/tweens.h"
#include "fire/as/runtime.h"
#include "fire/as/stage_object.h"
#include "fire/as/timeline_scripts.h"
#include "fire/draw.h"
#include "fire/display_list/text_field.h"
#include "res/resource.h"

namespace fire {

namespace {
u64 wallClockUs() {
    return u64(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
}  // namespace

// What the movie's ActionScript asks of the player
struct Player::Host : as::Host {
    explicit Host(Player& p) : player(p) {}
    u32 timer() override { return player.timerMs(); }
    MovieClip& root() override { return *player.root_; }
    const Movie& movie() override { return *player.movie_; }
    // FIRe's command table (0xB00CD0, Flash Lite's names) answers "Send" through 0xB01950's
    // default: -1 (0xB00FC0) [V]; the command reaches the host before (stage 4's handler)
    as::Value fscommand2(as::Runtime& rt, const std::string& command, as::Args args) override {
        std::vector<std::string> strings;
        for (const as::Value& a : args) strings.push_back(rt.toString(a));
        if (player.fscommand2_) player.fscommand2_(command, strings);
        return as::Value(-1);
    }
    const TextLayout& layout(const TextField& field) override { return player.layout(field); }
    as::Value localize(as::Runtime& rt, as::Args args) override {
        if (core::debugTraces().fireLocalize) {
            std::fprintf(stderr, "FIRe Localizer.getText");
            for (const as::Value& a : args) std::fprintf(stderr, " |%s", rt.toString(a).c_str());
            std::fprintf(stderr, "\n");
        }
        if (!player.localize_) return as::Value();
        std::vector<std::string> strings;
        for (const as::Value& a : args) strings.push_back(rt.toString(a));
        const std::optional<std::string> text = player.localize_(strings);
        return text ? as::Value(*text) : as::Value();
    }
    void dpsRegister(const std::string& name, DisplayObject& d) override { player.dps_.registerObject(name, d); }
    void dpsUnregister(DisplayObject& d) override {
        player.dps_.forget(d);  // 0xAC34D0: clear the entry's object and its back link
        d.dpsUnlink();
    }
    Player& player;
};

Player::Player(std::shared_ptr<const Movie> movie, const big::Library& library, std::string language, bool scripts,
               const std::function<void(as::Runtime&)>& setup)
    : movie_(std::move(movie)), library_(library), language_(std::move(language)), loadedAtUs_(wallClockUs()) {
    if (scripts) {
        host_ = std::make_unique<Host>(*this);
        runtime_ = std::make_unique<as::Runtime>(*host_, movie_->version());
        scripts_ = std::make_unique<as::TimelineScripts>(*runtime_);
        if (setup) setup(*runtime_);
    }
    root_ = std::make_unique<MovieClip>(*movie_, 0, movie_->root(), scripts_.get());
    if (scripts_) scripts_->created(*root_);
    root_->firstFrame();
    if (runtime_) {
        runtime_->queue().run(*runtime_);
        collectGarbage();
    }
}

Player::~Player() {
    root_.reset();  // the display list (and its clips' script objects) before the runtime
}

u32 Player::timerMs() const {
    const u64 us = engineClock_ ? clockUs_ : wallClockUs() - loadedAtUs_;
    return u32(us / 1000) & 0x7FFFFFFF;
}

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
    if (now - lastFrameMs_ >= nextFrameMs_ - lastFrameMs_) {
        lastFrameMs_ = now - nextFrameMs_ > period ? now : nextFrameMs_;
        nextFrameMs_ = lastFrameMs_ + period;
        framesRun_++;
        if (scripts_) {
            runtime_->intervals().run(*runtime_, timerMs());
            scripts_->runFrame();
            collectGarbage();
        } else {
            root_->advance();
        }
    }
    // 0xAC0F80: the player's step (0xABFC30 -> 0xAD51B0 -> 0xAF5620) runs first, then the native
    // tweens (0xAC5310), every update whether or not a frame was due. A tween a frame's script just
    // made (the credits' labels and logos: LaunchNextEntry's FireTween) is queued by that step and
    // takes its first value in the same update, before the draw.
    if (runtime_) runtime_->tweens().advance(*runtime_, dt);
}

bool Player::event(const std::string& name, const std::vector<std::string>& args) {
    if (!runtime_) return false;
    // 0xAD27A0 refuses an event while the player runs one (its +0xD44 count, up by one around the
    // dispatch, 0xAD27EB / 0xB00AE0): the call is dropped and its status, 0, isn't negative, so the
    // interface answers as accepted
    if (eventDepth_ > 0) return true;
    eventDepth_++;
    const bool sent = runtime_->extendedEvents().dispatch(*runtime_, name, args);
    eventDepth_--;
    collectGarbage();
    return sent;
}

// The heap is collected between frames when it has doubled since the last time (every time with
// ZD_FIRE_GC=1, a check that nothing reachable is freed); the roots beyond the runtime's own are
// the display list's script objects
void Player::collectGarbage() {
    if (!runtime_) return;
    static const bool always = std::getenv("ZD_FIRE_GC") != nullptr;
    if (!always && runtime_->heap().size() < std::max<size_t>(heapAfterCollect_ * 2, 8192)) return;
    std::function<void(as::Tracer&, DisplayObject&)> mark = [&](as::Tracer& t, DisplayObject& d) {
        t.mark(d.scriptObject());
        if (d.kind() == DisplayObject::Kind::MovieClip)
            for (const auto& [depth, child] : static_cast<MovieClip&>(d).children()) mark(t, *child);
    };
    runtime_->collect([&](as::Tracer& t) { mark(t, *root_); });
    heapAfterCollect_ = runtime_->heap().size();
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

const Shape& Player::morphShape(const MorphShape& morph, u16 ratio) {
    auto& byRatio = morphs_[&morph];
    auto it = byRatio.find(ratio);
    if (it == byRatio.end()) it = byRatio.emplace(ratio, morph.at(ratio)).first;
    return it->second;
}

const TextLayout& Player::layout(const TextField& field) {
    CachedLayout& c = layouts_[field.serial()];
    c.drawn = displays_;
    if (c.revision != field.revision()) {
        c.layout = layoutText(field, [this](const std::string& face, u16 fontId) { return font(face, fontId); });
        c.revision = field.revision();
        field.adoptBounds(c.layout.bounds);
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
