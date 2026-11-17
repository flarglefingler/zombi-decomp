#include "FIRe/DisplayList/MovieClip.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/Movie.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/DisplayList/DisplayObject.h"

namespace LyN::FIRe {

namespace {
const char* kindName(DisplayObject::Kind k) {
    switch (k) {
        case DisplayObject::Kind::Shape:
            return "shape";
        case DisplayObject::Kind::MorphShape:
            return "morph shape";
        case DisplayObject::Kind::MovieClip:
            return "clip";
        case DisplayObject::Kind::TextField:
            return "text field";
    }

    return "?";
}
}  // namespace

MovieClip::MovieClip(const Movie& movie, u16 id, const SpriteDef& def, ScriptHost* host)
    : DisplayObject(Kind::MovieClip, movie, id), def_(def), host_(host) {}

MovieClip::~MovieClip() {
    children_.clear();
    if (host_) host_->destroyed(*this);
}

u32 MovieClip::frameCount() const { return std::max<u32>(1, u32(def_.frames.size())); }

std::unique_ptr<DisplayObject> MovieClip::instantiate(u16 id) const {
    const Movie& m = movie();
    if (const Shape* s = m.shape(id)) return std::make_unique<ShapeObject>(m, id, *s);
    if (const SpriteDef* s = m.sprite(id)) return std::make_unique<MovieClip>(m, id, *s, host_);
    if (const EditTextDef* e = m.editText(id)) return std::make_unique<TextField>(m, id, *e);
    if (const MorphShape* s = m.morphShape(id)) return std::make_unique<MorphShapeObject>(m, id, *s);
    Gear::logCoded("FIRe", Gear::Severity::Warning, 9008, "character %u can't be placed", id);

    return nullptr;
}

void MovieClip::firstFrame() {
    if (loaded_) return;
    loaded_ = true;
    if (host_) host_->loaded(*this);
    runFrame(0, true);
}

// The PlaceObject's properties, unless a script has moved the object (Ruffle's
// apply_place_object, MIT; the name and clip depth only at the first placement)
void MovieClip::applyPlace(DisplayObject& target, const PlaceObject& p) {
    if (target.scripted()) {
        if (ActionScript::coverageOn()) ActionScript::noteEvent("place: a tag's change dropped on a scripted object");
        return;
    }

    if (p.matrix && target.alphaScripted() && ActionScript::coverageOn())
        ActionScript::noteEvent("place: a move applied to an object whose _alpha a script set (deviation 13)");
    if (p.matrix) target.setMatrix(*p.matrix);

    // [I] a script's _alpha keeps the colour transform only (DisplayObject::markAlphaScripted, deviation 13)
    if (p.colorTransform && !target.alphaScripted()) target.setColorTransform(*p.colorTransform);
    if (p.ratio) target.setRatio(*p.ratio);
    if (p.blendMode) target.setBlendMode(*p.blendMode);
}

// A character placed at a free depth [V 0xADE670: an occupied depth keeps what's there and the
// placement is dropped], its first frame run at once (0xAE5E30), its class's constructor queued
DisplayObject* MovieClip::placeNew(u16 characterId, const PlaceObject& p) {
    if (children_.count(p.depth)) {
        if (ActionScript::coverageOn())
            ActionScript::noteEvent("place: a character at an occupied depth dropped (0xADE670)");
        return nullptr;
    }

    std::unique_ptr<DisplayObject> obj = instantiate(characterId);
    if (!obj) return nullptr;
    DisplayObject* d = obj.get();
    d->place(this, p.depth);
    d->setPlaceFrame(frame_);
    applyPlace(*d, p);
    if (p.name) d->setName(*p.name);
    if (p.clipDepth) d->setClipDepth(*p.clipDepth);
    children_[p.depth] = std::move(obj);
    if (host_) host_->created(*d);
    if (d->kind() == Kind::MovieClip) {
        MovieClip* clip = static_cast<MovieClip*>(d);
        if (host_) host_->queueConstructor(*clip);
        clip->firstFrame();
    }

    return d;
}

// PlaceObject2/3 as a frame runs (0xAEABB0): a new character at a free depth (0xADE670); a
// replacement (a move with a character, 0xADE520), which swaps the node's definition when the kinds
// match or neither is a sprite or a button and leaves a live clip or text field as it is (its
// object isn't rebuilt), so a shape is swapped for another shape here [the shipped movies reach no
// other replacement: the census of zd_fire --as-coverage]; a move of what's there (a node a script
// moved, flag +0xDC & 1, is left alone)
void MovieClip::place(const PlaceObject& p) {
    DisplayObject* target = childAt(p.depth);
    if (p.character && !p.move) {
        placeNew(*p.character, p);
        return;
    }

    if (!target) {
        if (ActionScript::coverageOn()) ActionScript::noteEvent("place: a move at a free depth ignored (0xADE520)");
        return;
    }

    if (p.character && ActionScript::coverageOn()) {
        // a move with a character: replaced by the exe when the kinds match, or neither is a
        // sprite or a button (0xADE520); only shapes are swapped here
        const Movie& m = movie();
        const char* to = m.shape(*p.character)        ? "shape"
                         : m.sprite(*p.character)     ? "clip"
                         : m.editText(*p.character)   ? "text field"
                         : m.morphShape(*p.character) ? "morph shape"
                                                      : "?";

        ActionScript::noteEvent(*p.character == target->characterId()
                                    ? std::string("place: replace ") + kindName(target->kind()) + " by itself"
                                    : std::string("place: replace ") + kindName(target->kind()) + " by " + to);
    }

    if (p.character && *p.character != target->characterId() && target->kind() == Kind::Shape) {
        std::unique_ptr<DisplayObject> obj = instantiate(*p.character);
        if (obj && obj->kind() == Kind::Shape) {
            obj->setMatrix(target->matrix());
            obj->setColorTransform(target->colorTransform());
            obj->setRatio(target->ratio());
            obj->setName(target->name());
            obj->setClipDepth(target->clipDepth());
            obj->setBlendMode(target->blendMode());
            obj->place(this, p.depth);
            obj->setPlaceFrame(frame_);
            children_[p.depth] = std::move(obj);
            target = children_[p.depth].get();
        }
    }

    applyPlace(*target, p);
}

void MovieClip::erase(i32 depth) {
    auto it = children_.find(depth);
    if (it == children_.end()) return;
    if (host_) host_->removing(*it->second);
    children_.erase(it);
}

void MovieClip::runFrame(u32 frame, bool scripts) {
    if (frame >= def_.frames.size()) return;
    const auto& tags = def_.frames[frame];

    // the frame's init actions before its other tags (the classes before the clips they're
    // registered for) [I: FIRe queues them on the player's init list, 0xAE4670]
    if (host_ && scripts)
        for (const ControlTag& t : tags)
            if (const DoInitAction* a = std::get_if<DoInitAction>(&t)) host_->initAction(*this, a->spriteId, a->code);
    for (const ControlTag& t : tags) {
        if (const PlaceObject* p = std::get_if<PlaceObject>(&t)) {
            place(*p);
        } else if (const RemoveObject* r = std::get_if<RemoveObject>(&t)) {
            erase(r->depth);
        } else if (const DoAction* a = std::get_if<DoAction>(&t)) {
            if (host_ && scripts) host_->frameScript(*this, a->code);
        }
    }
}

void MovieClip::step() {
    if (!playing_) return;
    if (frame_ + 1 < frameCount()) {
        runFrame(++frame_, true);
    } else if (frameCount() > 1) {
        gotoFrame(0);  // the loop: an implicit goto to the first frame
    } else {
        playing_ = false;  // Flash stops a one-frame clip that plays
    }
}

void MovieClip::advance() {
    // the children there before this tick (a child the frame places starts at its first frame)
    std::vector<DisplayObject*> before;
    for (auto& [depth, child] : children_) before.push_back(child.get());
    for (DisplayObject* c : before) c->advance();
    if (playing_ && frameCount() > 1) {
        if (frame_ + 1 < frameCount())
            runFrame(++frame_, true);
        else
            gotoFrame(0);
    }
}

namespace {

// A depth's placements merged over the frames a goto steps through (Ruffle's GotoPlaceObject)
struct GotoPlace {
    PlaceObject place;
    u32 frame = 0;
    u32 index = 0;
};

void merge(GotoPlace& cur, const GotoPlace& next) {
    if (next.place.character) {  // a place or a replacement takes over
        cur.place.character = next.place.character;
        cur.place.move = next.place.move;
        cur.frame = next.frame;
    }

    if (next.place.matrix) cur.place.matrix = next.place.matrix;
    if (next.place.colorTransform) cur.place.colorTransform = next.place.colorTransform;
    if (next.place.ratio) cur.place.ratio = next.place.ratio;
    if (next.place.blendMode) cur.place.blendMode = next.place.blendMode;
}

}  // namespace

// Flash's goto, after Ruffle's run_goto (core/src/display_object/movie_clip.rs, MIT). FIRe's own
// (0xAE5E30 with its goto flag) runs the frames before the target with its actions off and the
// target's with them, and on a goto back first moves the clip's children aside (0xADD990) and
// rebuilds the list from frame 0, then reconciles old and new by depth (0xADDD80): a timeline child
// with no new one goes; a child at a script depth (0x4000 and up) stays; the old one stays when
// the new one has the same ratio and both are sprites (any definition), or, for a text field, the
// same definition, ratio and clip depth, or, for a shape, those and the same matrix and colour
// transform (0xADDCE0); a kept sprite or text field takes the new matrix and colour transform when
// they differ and it isn't scripted. That is the rule below; [I] only that the frames between are merged by depth
// here, where the exe places them tag by tag (the same end state)
void MovieClip::gotoFrame(u32 target) {
    // past the end: the last frame without its scripts (0xAE5E30 seeks to the frame before with
    // actions off, then can't step to the target; Ruffle's run_goto: "actions don't run")
    const bool hitTarget = target < frameCount();
    target = std::min(target, frameCount() - 1);
    if (target == frame_) return;
    const bool rewind = target < frame_;
    if (ActionScript::coverageOn())
        ActionScript::noteEvent(rewind ? "goto: back to an earlier frame" : "goto: forward over frames");
    const u32 from = rewind ? 0 : frame_ + 1;
    std::vector<GotoPlace> commands;
    u32 index = 0;

    for (u32 f = from; f <= target && f < def_.frames.size(); f++) {
        for (const ControlTag& t : def_.frames[f]) {
            if (const PlaceObject* p = std::get_if<PlaceObject>(&t)) {
                GotoPlace g{*p, f, ++index};

                // a rewind's new placement resets what it doesn't give
                if (rewind && p->character && !p->move) {
                    if (!g.place.matrix) g.place.matrix = Matrix{};
                    if (!g.place.colorTransform) g.place.colorTransform = ColorTransform{};
                    if (!g.place.ratio) g.place.ratio = u16(0);
                    if (!g.place.blendMode) g.place.blendMode = u8(0);
                }

                auto it = std::find_if(commands.begin(), commands.end(),
                                       [&](const GotoPlace& c) { return c.place.depth == p->depth; });
                if (it != commands.end())
                    merge(*it, g);
                else
                    commands.push_back(std::move(g));
            } else if (const RemoveObject* r = std::get_if<RemoveObject>(&t)) {
                std::erase_if(commands, [&](const GotoPlace& c) { return c.place.depth == r->depth; });
                if (!rewind) erase(r->depth);  // a fast-forward removes what was there at once
            }
        }
    }

    if (rewind) {
        // what wouldn't be there at the target frame goes: a timeline object without a final
        // placement at its depth, or whose placement differs (Ruffle's survives_rewind)
        std::unordered_map<i32, const GotoPlace*> finals;
        for (const GotoPlace& c : commands) finals[c.place.depth] = &c;
        std::vector<i32> gone;
        for (auto& [depth, child] : children_) {
            if (depth >= kScriptDepthOffset) continue;
            auto it = finals.find(depth);
            if (it == finals.end() || child->placedByScript()) {
                gone.push_back(depth);
                continue;
            }

            const PlaceObject& np = it->second->place;
            const bool ratioEq = !np.ratio || child->ratio() == *np.ratio;
            const bool idEq = np.character && child->characterId() == *np.character;
            const bool clipEq = !np.clipDepth || child->clipDepth() == *np.clipDepth;
            bool survives = ratioEq;

            if (child->kind() == Kind::TextField) survives = ratioEq && idEq && clipEq;
            if (child->kind() == Kind::Shape || child->kind() == Kind::MorphShape) {
                const bool mEq =
                    !np.matrix || (np.matrix->a == child->matrix().a && np.matrix->b == child->matrix().b &&
                                   np.matrix->c == child->matrix().c && np.matrix->d == child->matrix().d &&
                                   np.matrix->tx == child->matrix().tx && np.matrix->ty == child->matrix().ty);
                bool cEq = true;

                if (np.colorTransform)
                    for (int i = 0; i < 4; i++)
                        cEq = cEq && np.colorTransform->mult[i] == child->colorTransform().mult[i] &&
                              np.colorTransform->add[i] == child->colorTransform().add[i];
                survives = ratioEq && idEq && clipEq && mEq && cEq;
            }

            if (!survives) gone.push_back(depth);
        }

        for (i32 d : gone) {
            if (const DisplayObject* c = childAt(d))
                if (ActionScript::coverageOn())
                    ActionScript::noteEvent(std::string("goto: a rewind removes a ") + kindName(c->kind()) +
                                            (c->placedByScript() ? " made by a script" : " of the timeline"));
            erase(d);
        }

        for (const auto& [depth, child] : children_)
            if (depth < kScriptDepthOffset && ActionScript::coverageOn())
                ActionScript::noteEvent(std::string("goto: a rewind keeps a ") + kindName(child->kind()));
    }

    std::sort(commands.begin(), commands.end(),
              [](const GotoPlace& a, const GotoPlace& b) { return a.index < b.index; });
    auto apply = [&](const GotoPlace& c) {
        DisplayObject* prev = childAt(c.place.depth);
        if (prev && (rewind || !c.place.character)) {
            applyPlace(*prev, c.place);
        } else if (prev && c.place.move) {
            place(c.place);  // a replacement
            if (DisplayObject* now = childAt(c.place.depth)) now->setPlaceFrame(c.frame);
        } else if (c.place.character) {
            const u32 saved = frame_;
            frame_ = c.frame;
            placeNew(*c.place.character, c.place);
            frame_ = saved;
        }
    };

    // the children placed before the target frame, then the target frame's scripts, then its
    // own placements (the order a normal playhead would queue their actions in)
    frame_ = target;
    for (const GotoPlace& c : commands)
        if (c.frame < target) apply(c);
    if (host_ && hitTarget)
        for (const ControlTag& t : def_.frames[target])
            if (const DoAction* a = std::get_if<DoAction>(&t)) host_->frameScript(*this, a->code);
    for (const GotoPlace& c : commands)
        if (c.frame >= target) apply(c);
}

std::optional<u32> MovieClip::labelFrame(const std::string& label) const { return def_.labelFrame(label); }

bool MovieClip::gotoLabel(const std::string& label) {
    auto f = def_.labelFrame(label);
    if (!f) return false;
    gotoFrame(*f);
    return true;
}

DisplayObject* MovieClip::childAt(i32 depth) const {
    auto it = children_.find(depth);
    return it == children_.end() ? nullptr : it->second.get();
}

DisplayObject* MovieClip::childByName(const std::string& name) const {
    for (const auto& [depth, child] : children_)
        if (child->name() == name) return child.get();
    return nullptr;
}

DisplayObject* MovieClip::find(const std::string& path) {
    DisplayObject* cur = this;
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find_first_of("./", start);
        if (end == std::string::npos) end = path.size();
        const std::string part = path.substr(start, end - start);
        if (!part.empty() && part != "_root") {
            if (cur->kind() != Kind::MovieClip) return nullptr;
            cur = static_cast<MovieClip*>(cur)->childByName(part);
            if (!cur) return nullptr;
        }

        start = end + 1;
    }

    return cur;
}

DisplayObject* MovieClip::addChild(std::unique_ptr<DisplayObject> child, i32 depth) {
    erase(depth);
    DisplayObject* d = child.get();
    d->place(this, depth);
    d->setPlaceFrame(frame_);
    children_[depth] = std::move(child);

    return d;
}

void MovieClip::removeChild(i32 depth) { erase(depth); }

void MovieClip::moveChild(i32 from, i32 to) {
    if (from == to) return;
    auto a = children_.find(from);
    if (a == children_.end()) return;
    std::unique_ptr<DisplayObject> moving = std::move(a->second);
    children_.erase(a);
    auto b = children_.find(to);
    if (b != children_.end()) {
        std::unique_ptr<DisplayObject> other = std::move(b->second);
        children_.erase(b);
        other->place(this, from);
        children_[from] = std::move(other);
    }

    moving->place(this, to);
    children_[to] = std::move(moving);
}

i32 MovieClip::highestDepth() const { return children_.empty() ? -1 : children_.rbegin()->first; }

}  // namespace LyN::FIRe
