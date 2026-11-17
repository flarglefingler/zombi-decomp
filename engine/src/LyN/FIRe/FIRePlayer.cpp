#include "FIRe/FIRePlayer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "FIRe/Interface.h"
#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/ExtendedEvents.h"
#include "FIRe/ActionScript/Tweens.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/X87.h"
#include "FIRe/Draw.h"
#include "FIRe/DisplayList/TextField.h"
#include "Resource/ResourceContainer.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "FIRe/Movie.h"

// FIRePlayer (source): Player.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   FIRePlayer.cpp                    Player
//   DebugRun.cpp                      (no class of its own)

namespace LyN::FIRe {

namespace {
u64 wallClockUs() {
    return u64(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}
}  // namespace

// What the movie's ActionScript asks of the player
struct Player::Host : ActionScript::Host {
    explicit Host(Player& p) : player(p) {}
    u32 timer() override { return player.timerMs(); }
    MovieClip& root() override { return *player.root_; }
    const Movie& movie() override { return *player.movie_; }

    // fscommand2 (0xB1EC10 -> 0xB00FC0): the command is looked up in Flash Lite's table of names
    // (FIRe/Interface.h). `Send` (id 0x30) with arguments goes to the host (0xB07E50 -> 0xC3A270
    // -> the host callback 0x70F460 -> the interface's listeners 0x6E5350, T35) and answers 1; the
    // host's callback always reports success. It needs the movie instance's flags & 0x10, which
    // 0xAD2010 gets as 0x511 from 0xAC2040 for every movie [V]; without arguments it answers -1. A
    // name the table has not answers -1 through 0xB01950's default; the commands that read the
    // device (the clock, the battery, the network) aren't reproduced.
    ActionScript::Value fscommand2(ActionScript::Runtime& rt, const std::string& command,
                                   ActionScript::Args args) override {
        const i32 id = fsCommand2Id(command);
        if (id == kFsCommand2Send) {
            if (args.empty()) return ActionScript::Value(-1);
            std::vector<std::string> strings;
            for (const ActionScript::Value& a : args) strings.push_back(rt.toString(a));
            if (player.fscommand2_) player.fscommand2_(command, strings);

            return ActionScript::Value(1);
        }

        i32 answer = -1;
        if (!fsCommand2Fixed(id, answer)) rt.error("fscommand2 %s isn't implemented", command.c_str());
        return ActionScript::Value(answer);
    }

    const TextLayout& layout(const TextField& field) override { return player.layout(field); }
    ActionScript::Value localize(ActionScript::Runtime& rt, ActionScript::Args args) override {
        if (Gear::traceOn(Gear::Channel::FireLocalize)) {
            Gear::trace(Gear::Channel::FireLocalize, "FIRe Localizer.getText");
            for (const ActionScript::Value& a : args)
                Gear::trace(Gear::Channel::FireLocalize, " |%s", rt.toString(a).c_str());
            Gear::trace(Gear::Channel::FireLocalize, "\n");
        }

        if (!player.localize_) return ActionScript::Value();
        std::vector<std::string> strings;
        for (const ActionScript::Value& a : args) strings.push_back(rt.toString(a));
        const std::optional<std::string> text = player.localize_(strings);

        return text ? ActionScript::Value(*text) : ActionScript::Value();
    }

    bool pointerInto(const DisplayObject& d, i32& x, i32& y) override { return player.pointerInto(d, x, y); }
    void dpsRegister(const std::string& name, DisplayObject& d) override { player.dps_.registerObject(name, d); }
    void dpsUnregister(DisplayObject& d) override {
        player.dps_.forget(d);  // 0xAC34D0: clear the entry's object and its back link
        d.dpsUnlink();
    }

    Player& player;
};

Player::Player(std::shared_ptr<const Movie> movie, const LyN::BigFile::Library& library, std::string language,
               bool scripts, const std::function<void(ActionScript::Runtime&)>& setup, bool engineClock)
    : movie_(std::move(movie)), library_(library), language_(std::move(language)), engineClock_(engineClock),
      loadedAtUs_(wallClockUs()) {
    // the movie starts inside 0xACD3C0, which sets the x87 to 64-bit precision (docs/formats/fire.md 8.11)
    const ActionScript::x87::PrecisionScope extended(ActionScript::x87::Precision::Extended);
    if (scripts) {
        host_ = std::make_unique<Host>(*this);
        runtime_ = std::make_unique<ActionScript::Runtime>(*host_, movie_->version());
        scripts_ = std::make_unique<ActionScript::TimelineScripts>(*runtime_);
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
            const ActionScript::x87::PrecisionScope extended(ActionScript::x87::Precision::Extended);  // 0xABFC30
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

void Player::pointerArea(i32& width, i32& height) const {
    const Rect& r = movie_->stage();
    width = (r.xMax - r.xMin) / 20;
    height = (r.yMax - r.yMin) / 20;
}

// 0xAD2640: refused while an event call runs; the pointer's place goes to the movie, which keeps
// it (for _xmouse) and sends the mouse events to the clips and listeners that ask for them: none of
// the nine movies does (no onPress, onMouseMove, Mouse.addListener), so only the position is kept.
// The place is the pointer area's pixels plus the display rectangle's top-left corner (0xAD1D90,
// whose rectangle is the one 0xADF8F0 fits the stage to), in pixels as the stage's matrix takes
// them (0xAF90B0 inverts it); the call ends with the queue's flush at 64-bit precision
// (0xAC05A0 -> 0xABFC30).
bool Player::pointerEvent(PointerEvent kind, i32 x, i32 y) {
    if (!runtime_ || eventDepth_ > 0) return false;
    (void)kind;
    pointer_.valid = true;
    pointer_.x = x;  // the display rectangle's corner is (0, 0) here
    pointer_.y = y;
    const ActionScript::x87::PrecisionScope extended(ActionScript::x87::Precision::Extended);
    runtime_->queue().run(*runtime_);

    return true;
}

// 0xAF90B0 with its flag set (0xAF79F0 case 0x14 / 0x15): the matrices from the object up to the root
// (each one's own, the child's first), then the stage's matrix in pixels (0xADCE50: the quarter pixels
// of 0xADF8F0 scaled by 0x4000), inverted (0xB03510), and the pointer through it (0xB03BC0)
bool Player::pointerInto(const DisplayObject& d, i32& x, i32& y) const {
    if (!pointer_.valid) return false;
    Matrix chain = Matrix::identity();
    for (const DisplayObject* node = &d; node; node = node->parent()) chain = Matrix::concat(chain, node->matrix());
    const Matrix stage =
        stageMatrix(movie_->stage(), displayWidth_, displayHeight_).scaled(0x10000 >> (1 << kSubPixelShift >> 1));
    chain = Matrix::concat(chain, stage);
    chain.inverse().apply(pointer_.x, pointer_.y, x, y);

    return true;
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

bool Player::callMethod(const std::string& path, const std::vector<std::string>& args, std::string& answer) {
    if (!runtime_) return false;
    const size_t dot = path.find_last_of('.');
    DisplayObject* d = dot == std::string::npos ? root_.get() : root_->find(path.substr(0, dot));
    if (!d) return false;
    const std::string name = dot == std::string::npos ? path : path.substr(dot + 1);
    std::vector<ActionScript::Value> values;
    for (const std::string& a : args) {
        char* end = nullptr;
        const double n = std::strtod(a.c_str(), &end);
        values.push_back(!a.empty() && end && *end == '\0' ? ActionScript::Value(n) : ActionScript::Value(a));
    }

    const ActionScript::Value self = ActionScript::objectOf(*runtime_, d);
    const ActionScript::Value result = runtime_->call(self.object()->get(*runtime_, name), self, values);
    answer = runtime_->toString(result);
    collectGarbage();

    return true;
}

// The heap is collected between frames when it has doubled since the last time (every time with
// ZD_FIRE_GC=1, a check that nothing reachable is freed); the roots beyond the runtime's own are
// the display list's script objects
void Player::collectGarbage() {
    if (!runtime_) return;
    static const bool always = Gear::switchGet("ZD_FIRE_GC") != nullptr;
    if (!always && runtime_->heap().size() < std::max<size_t>(heapAfterCollect_ * 2, 8192)) return;
    std::function<void(ActionScript::Tracer&, DisplayObject&)> mark = [&](ActionScript::Tracer& t, DisplayObject& d) {
        t.mark(d.scriptObject());
        if (d.kind() == DisplayObject::Kind::MovieClip)
            for (const auto& [depth, child] : static_cast<MovieClip&>(d).children()) mark(t, *child);
    };

    runtime_->collect([&](ActionScript::Tracer& t) { mark(t, *root_); });
    heapAfterCollect_ = runtime_->heap().size();
}

void Player::draw(RenderDevice& device) {
    displays_++;
    drawPlayer(*this, device);

    // the layouts of the fields that are gone
    std::erase_if(layouts_, [this](const auto& e) { return e.second.drawn != displays_; });
}

const ShapeMesh* Player::mesh(const Shape& shape, const i32 matrix[4]) {
    auto it = meshes_.find(&shape);
    if (it == meshes_.end()) it = meshes_.emplace(&shape, ShapeMeshes(shape)).first;
    return it->second.at(matrix);
}

const GradientRamp& Player::ramp(const GradientKey& key) {
    const u64 id = gradientKeyHash(key);
    std::unique_ptr<GradientRamp>& slot = ramps_[id];
    if (!slot) slot = std::make_unique<GradientRamp>(makeGradientRamp(key));
    return *slot;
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
            if (!bytes) throw Gear::LoadError("not in the archives");
            f = Font::fromResource(LyN::Resource::Resource(std::move(*bytes)));
        } catch (const std::exception& e) {
            Gear::logCoded("FIRe", Gear::Severity::Warning, 9003, "font $k%08X (%s): %s", key, def->name.c_str(),
                           e.what());
        }

        it = fonts_.emplace(key, std::move(f)).first;
    }

    return it->second.get();
}

namespace {
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t end = s.find(sep, start);
        out.push_back(s.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) return out;
        start = end + 1;
    }
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
}  // namespace

bool runDebugSteps(Player& player, const std::string& steps) {
    const f32 dt = 1.0f / 60.0f;
    for (const std::string& raw : split(steps, ';')) {
        const std::string step = trim(raw);
        if (step.empty()) continue;
        const size_t space = step.find(' ');
        const std::string verb = step.substr(0, space),
                          rest = space == std::string::npos ? "" : trim(step.substr(space + 1));

        if (verb == "frames") {
            const u32 target = player.framesRun() + u32(std::max(0, std::atoi(rest.c_str())));
            while (player.framesRun() < target) player.advance(dt);
        } else if (verb == "seconds") {
            const f32 s = f32(std::atof(rest.c_str()));
            for (f32 t = 0; t + 1e-6f < s; t += dt) player.advance(dt);
        } else if (verb == "event") {
            const size_t gap = rest.find(' ');
            const std::string name = rest.substr(0, gap);
            std::vector<std::string> parts;

            if (gap != std::string::npos) parts = split(rest.substr(gap + 1), ',');
            for (std::string& part : parts)
                if (part == "''") part.clear();  // '' stands for an empty argument, as in zd_fire --event
            const bool sent = player.event(name, parts);
            LOG_INFO("fire: frame %u, event %s (%zu arguments) %s", player.framesRun(), name.c_str(), parts.size(),
                     sent ? "sent" : "with no listener");
        } else if (verb == "call") {
            // `call PATH.method arg,arg`
            const size_t gap = rest.find(' ');
            const std::string path = rest.substr(0, gap);
            std::vector<std::string> parts;

            if (gap != std::string::npos) parts = split(trim(rest.substr(gap + 1)), ',');
            for (std::string& part : parts)
                if (part == "''") part.clear();
            std::string answer;
            const bool ok = player.callMethod(path, parts, answer);
            LOG_INFO("fire: frame %u, call %s = %s", player.framesRun(), path.c_str(),
                     ok ? answer.c_str() : "(no such instance)");
        } else if (verb == "set") {
            applyElementSettings(player.root(), rest);
        } else {
            Gear::logCoded("FIRe", Gear::Severity::Error, 9001, "unknown step '%s'", step.c_str());
            return false;
        }
    }

    return true;
}

}  // namespace LyN::FIRe
