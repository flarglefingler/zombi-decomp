#include "fire/movie_clip.h"

#include <algorithm>
#include <vector>

#include "core/log.h"
#include "fire/movie.h"
#include "fire/text_field.h"

namespace fire {

MovieClip::MovieClip(const Movie& movie, u16 id, const SpriteDef& def) : DisplayObject(Kind::MovieClip, movie, id), def_(def) {
    runFrame(0);
}

u32 MovieClip::frameCount() const { return std::max<u32>(1, u32(def_.frames.size())); }

std::unique_ptr<DisplayObject> MovieClip::instantiate(u16 id) const {
    const Movie& m = movie();
    if (const Shape* s = m.shape(id)) return std::make_unique<ShapeObject>(m, id, *s);
    if (const SpriteDef* s = m.sprite(id)) return std::make_unique<MovieClip>(m, id, *s);
    if (const EditTextDef* e = m.editText(id)) return std::make_unique<TextField>(m, id, *e);
    if (m.typeOf(id) == CharacterType::MorphShape) return std::make_unique<DisplayObject>(Kind::MorphShape, m, id);
    LOG_WARN("fire: character %u can't be placed", id);
    return nullptr;
}

// PlaceObject2/3 (the SWF specification; 0xAEABB0): a new character at a free depth, a new
// character replacing what's at the depth (it keeps the properties the tag doesn't give), or the
// properties of what's there. A scripted object keeps its matrix and colour transform.
void MovieClip::place(const PlaceObject& p) {
    auto it = children_.find(p.depth);
    DisplayObject* target = it != children_.end() ? it->second.get() : nullptr;
    if (p.character && (!p.move || !target || target->characterId() != *p.character)) {
        std::unique_ptr<DisplayObject> obj = instantiate(*p.character);
        if (!obj) return;
        if (p.move && target) {  // a replacement keeps the old one's properties
            obj->setMatrix(target->matrix());
            obj->setColorTransform(target->colorTransform());
            obj->setRatio(target->ratio());
            obj->setName(target->name());
            obj->setClipDepth(target->clipDepth());
            obj->setBlendMode(target->blendMode());
        }
        obj->place(this, p.depth);
        target = obj.get();
        children_[p.depth] = std::move(obj);
    } else if (!target) {
        return;  // a move with nothing there
    }
    if (p.matrix && !target->scripted()) target->setMatrix(*p.matrix);
    if (p.colorTransform && !target->scripted()) target->setColorTransform(*p.colorTransform);
    if (p.ratio) target->setRatio(*p.ratio);
    if (p.name) target->setName(*p.name);
    if (p.clipDepth) target->setClipDepth(*p.clipDepth);
    if (p.blendMode) target->setBlendMode(*p.blendMode);
}

void MovieClip::runFrame(u32 frame) {
    if (frame >= def_.frames.size()) return;
    for (const ControlTag& t : def_.frames[frame]) {
        if (const PlaceObject* p = std::get_if<PlaceObject>(&t)) {
            place(*p);
        } else if (const RemoveObject* r = std::get_if<RemoveObject>(&t)) {
            children_.erase(r->depth);
        }
        // DoAction: ActionScript (stage 3); FrameLabel: nothing to do
    }
}

void MovieClip::gotoFrame(u32 frame) {
    frame = std::min(frame, frameCount() - 1);
    if (frame == frame_) return;
    if (frame < frame_) {
        // [I] Flash's rewind: the timeline's children go and the frames run again from the first
        children_.clear();
        frame_ = 0;
        runFrame(0);
    }
    while (frame_ < frame) runFrame(++frame_);
}

bool MovieClip::gotoLabel(const std::string& label) {
    auto f = def_.labelFrame(label);
    if (!f) return false;
    gotoFrame(*f);
    return true;
}

void MovieClip::advance() {
    // the children there before this tick (a child the frame places starts at its first frame)
    std::vector<DisplayObject*> before;
    for (auto& [depth, child] : children_) before.push_back(child.get());
    for (DisplayObject* c : before) c->advance();
    if (playing_ && frameCount() > 1) {
        if (frame_ + 1 < frameCount())
            runFrame(++frame_);
        else
            gotoFrame(0);
    }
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

}  // namespace fire
