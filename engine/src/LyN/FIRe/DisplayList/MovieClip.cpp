#include "FIRe/DisplayList/MovieClip.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/Movie.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/DisplayList/DisplayObject.h"

// The sprite of a display list (MovieClip.h): its children by depth and its timeline player.
//   instantiate / placeNew / place / erase    the PlaceObject and RemoveObject tags of a frame (0xAEABB0, 0xAEBF60)
//   runFrame / step / advance                 the frame's tags in order, the playhead's tick and the static view's
//   gotoFrame                                 Flash's goto: the frames between merged by depth (0xAE5E30, 0xADDD80)
//   childAt / childByName / find              the lookups by depth, by instance name and by path
//   addChild / removeChild / moveChild        the scripts' changes to the list (attachMovie, swapDepths...)
// Was: MovieClip.h / MovieClip.cpp (unchanged; rewritten for readability).
// Specs: docs/formats/fire.md 8.5, 3.

namespace LyN::FIRe {

namespace {

// The coded warning (Gear::logCoded, "FIRe") of a character the movie can't place
constexpr int kLogCharacterNotPlaced = 9008;

// The four channels of a colour transform (r, g, b, a), compared one by one when a rewind decides what survives
constexpr int kColorChannelCount = 4;

// An instance path's separators ('.' or '/') and the part that names the root, which selects nothing
constexpr const char* kPathSeparators = "./";
constexpr const char* kRootName = "_root";

const char* kindName(DisplayObject::Kind kind) {
    switch (kind) {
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

std::unique_ptr<DisplayObject> MovieClip::instantiate(u16 characterId) const {
    const Movie& characterMovie = movie();
    if (const Shape* shapeDef = characterMovie.shape(characterId)) {
        return std::make_unique<ShapeObject>(characterMovie, characterId, *shapeDef);
    }

    if (const SpriteDef* spriteDef = characterMovie.sprite(characterId)) {
        return std::make_unique<MovieClip>(characterMovie, characterId, *spriteDef, host_);
    }

    if (const EditTextDef* editTextDef = characterMovie.editText(characterId)) {
        return std::make_unique<TextField>(characterMovie, characterId, *editTextDef);
    }

    if (const MorphShape* morphDef = characterMovie.morphShape(characterId)) {
        return std::make_unique<MorphShapeObject>(characterMovie, characterId, *morphDef);
    }

    Gear::logCoded("FIRe", Gear::Severity::Warning, kLogCharacterNotPlaced, "character %u can't be placed",
                   characterId);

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
void MovieClip::applyPlace(DisplayObject& target, const PlaceObject& placement) {
    if (target.scripted()) {
        if (ActionScript::coverageOn()) ActionScript::noteEvent("place: a tag's change dropped on a scripted object");
        return;
    }

    if (placement.matrix && target.alphaScripted() && ActionScript::coverageOn())
        ActionScript::noteEvent("place: a move applied to an object whose _alpha a script set (deviation 13)");
    if (placement.matrix) target.setMatrix(*placement.matrix);

    // [I] a script's _alpha keeps the colour transform only (DisplayObject::markAlphaScripted, deviation 13)
    if (placement.colorTransform && !target.alphaScripted()) target.setColorTransform(*placement.colorTransform);
    if (placement.ratio) target.setRatio(*placement.ratio);
    if (placement.blendMode) target.setBlendMode(*placement.blendMode);
}

// A character placed at a free depth [V 0xADE670: an occupied depth keeps what's there and the
// placement is dropped], its first frame run at once (0xAE5E30), its class's constructor queued
DisplayObject* MovieClip::placeNew(u16 characterId, const PlaceObject& placement) {
    if (children_.count(placement.depth)) {
        if (ActionScript::coverageOn())
            ActionScript::noteEvent("place: a character at an occupied depth dropped (0xADE670)");
        return nullptr;
    }

    std::unique_ptr<DisplayObject> owned = instantiate(characterId);
    if (!owned) return nullptr;

    DisplayObject* placed = owned.get();
    placed->place(this, placement.depth);
    placed->setPlaceFrame(frame_);
    applyPlace(*placed, placement);
    if (placement.name) placed->setName(*placement.name);
    if (placement.clipDepth) placed->setClipDepth(*placement.clipDepth);
    children_[placement.depth] = std::move(owned);
    if (host_) host_->created(*placed);

    if (placed->kind() == Kind::MovieClip) {
        MovieClip* clip = static_cast<MovieClip*>(placed);
        if (host_) host_->queueConstructor(*clip);
        clip->firstFrame();
    }

    return placed;
}

// PlaceObject2/3 as a frame runs (0xAEABB0): a new character at a free depth (0xADE670); a
// replacement (a move with a character, 0xADE520), which swaps the node's definition when the kinds
// match or neither is a sprite or a button and leaves a live clip or text field as it is (its
// object isn't rebuilt), so a shape is swapped for another shape here [the shipped movies reach no
// other replacement: the census of zd_fire --as-coverage]; a move of what's there (a node a script
// moved, flag +0xDC & 1, is left alone)
void MovieClip::place(const PlaceObject& placement) {
    DisplayObject* target = childAt(placement.depth);
    if (placement.character && !placement.move) {
        placeNew(*placement.character, placement);
        return;
    }

    if (!target) {
        if (ActionScript::coverageOn()) ActionScript::noteEvent("place: a move at a free depth ignored (0xADE520)");
        return;
    }

    if (placement.character && ActionScript::coverageOn()) {
        // a move with a character: replaced by the exe when the kinds match, or neither is a
        // sprite or a button (0xADE520); only shapes are swapped here
        // [the nested ternary stays: a helper with an if chain loads the character id once, other instructions]
        const Movie& characterMovie = movie();
        const char* replacementKind = characterMovie.shape(*placement.character)        ? "shape"
                                      : characterMovie.sprite(*placement.character)     ? "clip"
                                      : characterMovie.editText(*placement.character)   ? "text field"
                                      : characterMovie.morphShape(*placement.character) ? "morph shape"
                                                                                        : "?";

        ActionScript::noteEvent(*placement.character == target->characterId()
                                    ? std::string("place: replace ") + kindName(target->kind()) + " by itself"
                                    : std::string("place: replace ") + kindName(target->kind()) + " by " +
                                          replacementKind);
    }

    if (placement.character && *placement.character != target->characterId() && target->kind() == Kind::Shape) {
        std::unique_ptr<DisplayObject> replacement = instantiate(*placement.character);
        if (replacement && replacement->kind() == Kind::Shape) {
            replacement->setMatrix(target->matrix());
            replacement->setColorTransform(target->colorTransform());
            replacement->setRatio(target->ratio());
            replacement->setName(target->name());
            replacement->setClipDepth(target->clipDepth());
            replacement->setBlendMode(target->blendMode());
            replacement->place(this, placement.depth);
            replacement->setPlaceFrame(frame_);
            children_[placement.depth] = std::move(replacement);
            target = children_[placement.depth].get();
        }
    }

    applyPlace(*target, placement);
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
    if (host_ && scripts) {
        for (const ControlTag& tag : tags) {
            if (const DoInitAction* initAction = std::get_if<DoInitAction>(&tag)) {
                host_->initAction(*this, initAction->spriteId, initAction->code);
            }
        }
    }

    for (const ControlTag& tag : tags) {
        if (const PlaceObject* placement = std::get_if<PlaceObject>(&tag)) {
            place(*placement);
        } else if (const RemoveObject* removal = std::get_if<RemoveObject>(&tag)) {
            erase(removal->depth);
        } else if (const DoAction* action = std::get_if<DoAction>(&tag)) {
            if (host_ && scripts) host_->frameScript(*this, action->code);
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
    for (DisplayObject* child : before) child->advance();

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

void merge(GotoPlace& current, const GotoPlace& next) {
    if (next.place.character) {  // a place or a replacement takes over
        current.place.character = next.place.character;
        current.place.move = next.place.move;
        current.frame = next.frame;
    }

    if (next.place.matrix) current.place.matrix = next.place.matrix;
    if (next.place.colorTransform) current.place.colorTransform = next.place.colorTransform;
    if (next.place.ratio) current.place.ratio = next.place.ratio;
    if (next.place.blendMode) current.place.blendMode = next.place.blendMode;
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

    for (u32 scanFrame = from; scanFrame <= target && scanFrame < def_.frames.size(); scanFrame++) {
        for (const ControlTag& tag : def_.frames[scanFrame]) {
            if (const PlaceObject* placement = std::get_if<PlaceObject>(&tag)) {
                GotoPlace gotoPlace{*placement, scanFrame, ++index};

                // a rewind's new placement resets what it doesn't give
                if (rewind && placement->character && !placement->move) {
                    if (!gotoPlace.place.matrix) gotoPlace.place.matrix = Matrix{};
                    if (!gotoPlace.place.colorTransform) gotoPlace.place.colorTransform = ColorTransform{};
                    if (!gotoPlace.place.ratio) gotoPlace.place.ratio = u16(0);
                    if (!gotoPlace.place.blendMode) gotoPlace.place.blendMode = u8(0);
                }

                auto sameDepth = std::find_if(commands.begin(), commands.end(), [&](const GotoPlace& command) {
                    return command.place.depth == placement->depth;
                });

                if (sameDepth != commands.end())
                    merge(*sameDepth, gotoPlace);
                else
                    commands.push_back(std::move(gotoPlace));
            } else if (const RemoveObject* removal = std::get_if<RemoveObject>(&tag)) {
                std::erase_if(commands,
                              [&](const GotoPlace& command) { return command.place.depth == removal->depth; });
                if (!rewind) erase(removal->depth);  // a fast-forward removes what was there at once
            }
        }
    }

    if (rewind) {
        // what wouldn't be there at the target frame goes: a timeline object without a final
        // placement at its depth, or whose placement differs (Ruffle's survives_rewind)
        std::unordered_map<i32, const GotoPlace*> finals;
        for (const GotoPlace& command : commands) finals[command.place.depth] = &command;

        std::vector<i32> gone;
        for (auto& [depth, child] : children_) {
            if (depth >= kScriptDepthOffset) continue;

            auto finalEntry = finals.find(depth);
            if (finalEntry == finals.end() || child->placedByScript()) {
                gone.push_back(depth);
                continue;
            }

            const PlaceObject& newPlace = finalEntry->second->place;
            const bool ratioEq = !newPlace.ratio || child->ratio() == *newPlace.ratio;
            const bool idEq = newPlace.character && child->characterId() == *newPlace.character;
            const bool clipEq = !newPlace.clipDepth || child->clipDepth() == *newPlace.clipDepth;
            bool survives = ratioEq;

            if (child->kind() == Kind::TextField) survives = ratioEq && idEq && clipEq;
            if (child->kind() == Kind::Shape || child->kind() == Kind::MorphShape) {
                const bool matrixEq =
                    !newPlace.matrix ||
                    (newPlace.matrix->a == child->matrix().a && newPlace.matrix->b == child->matrix().b &&
                     newPlace.matrix->c == child->matrix().c && newPlace.matrix->d == child->matrix().d &&
                     newPlace.matrix->tx == child->matrix().tx && newPlace.matrix->ty == child->matrix().ty);
                bool colorEq = true;

                if (newPlace.colorTransform)
                    for (int channel = 0; channel < kColorChannelCount; channel++)
                        colorEq = colorEq &&
                                  newPlace.colorTransform->mult[channel] == child->colorTransform().mult[channel] &&
                                  newPlace.colorTransform->add[channel] == child->colorTransform().add[channel];
                survives = ratioEq && idEq && clipEq && matrixEq && colorEq;
            }

            if (!survives) gone.push_back(depth);
        }

        for (i32 depth : gone) {
            if (const DisplayObject* child = childAt(depth))
                if (ActionScript::coverageOn())
                    ActionScript::noteEvent(std::string("goto: a rewind removes a ") + kindName(child->kind()) +
                                            (child->placedByScript() ? " made by a script" : " of the timeline"));
            erase(depth);
        }

        for (const auto& [depth, child] : children_)
            if (depth < kScriptDepthOffset && ActionScript::coverageOn())
                ActionScript::noteEvent(std::string("goto: a rewind keeps a ") + kindName(child->kind()));
    }

    std::sort(commands.begin(), commands.end(),
              [](const GotoPlace& left, const GotoPlace& right) { return left.index < right.index; });
    auto apply = [&](const GotoPlace& command) {
        DisplayObject* previous = childAt(command.place.depth);
        if (previous && (rewind || !command.place.character)) {
            applyPlace(*previous, command.place);
        } else if (previous && command.place.move) {
            place(command.place);  // a replacement
            if (DisplayObject* now = childAt(command.place.depth)) now->setPlaceFrame(command.frame);
        } else if (command.place.character) {
            const u32 saved = frame_;
            frame_ = command.frame;
            placeNew(*command.place.character, command.place);
            frame_ = saved;
        }
    };

    // the children placed before the target frame, then the target frame's scripts, then its
    // own placements (the order a normal playhead would queue their actions in)
    frame_ = target;
    for (const GotoPlace& command : commands)
        if (command.frame < target) apply(command);

    if (host_ && hitTarget)
        for (const ControlTag& tag : def_.frames[target])
            if (const DoAction* action = std::get_if<DoAction>(&tag)) host_->frameScript(*this, action->code);

    for (const GotoPlace& command : commands)
        if (command.frame >= target) apply(command);
}

std::optional<u32> MovieClip::labelFrame(const std::string& label) const { return def_.labelFrame(label); }

bool MovieClip::gotoLabel(const std::string& label) {
    auto frame = def_.labelFrame(label);
    if (!frame) return false;

    gotoFrame(*frame);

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
    DisplayObject* current = this;
    size_t start = 0;

    while (start <= path.size()) {
        size_t end = path.find_first_of(kPathSeparators, start);
        if (end == std::string::npos) end = path.size();

        const std::string part = path.substr(start, end - start);
        if (!part.empty() && part != kRootName) {
            if (current->kind() != Kind::MovieClip) return nullptr;

            current = static_cast<MovieClip*>(current)->childByName(part);
            if (!current) return nullptr;
        }

        start = end + 1;
    }

    return current;
}

DisplayObject* MovieClip::addChild(std::unique_ptr<DisplayObject> child, i32 depth) {
    erase(depth);

    DisplayObject* added = child.get();
    added->place(this, depth);
    added->setPlaceFrame(frame_);
    children_[depth] = std::move(child);

    return added;
}

void MovieClip::removeChild(i32 depth) { erase(depth); }

void MovieClip::moveChild(i32 from, i32 to) {
    if (from == to) return;

    auto fromEntry = children_.find(from);
    if (fromEntry == children_.end()) return;

    std::unique_ptr<DisplayObject> moving = std::move(fromEntry->second);
    children_.erase(fromEntry);

    auto toEntry = children_.find(to);
    if (toEntry != children_.end()) {
        std::unique_ptr<DisplayObject> other = std::move(toEntry->second);
        children_.erase(toEntry);
        other->place(this, from);
        children_[from] = std::move(other);
    }

    moving->place(this, to);
    children_[to] = std::move(moving);
}

i32 MovieClip::highestDepth() const { return children_.empty() ? -1 : children_.rbegin()->first; }

}  // namespace LyN::FIRe
