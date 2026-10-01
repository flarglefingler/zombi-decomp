#pragma once

#include <map>
#include <memory>
#include <string>

#include "fire/display_object.h"

// A sprite on a display list (Flash's MovieClip): its own display list by depth and its timeline,
// whose frames' control tags place, move and remove the children (PlaceObject2/3 0xAEABB0,
// RemoveObject 0xAEBF60, run as 0xAE5710 reads them). The semantics are the SWF specification's
// and Flash 8's; where FIRe's own handling isn't traced the code says [I].
namespace fire {

struct SpriteDef;
struct PlaceObject;

class MovieClip : public DisplayObject {
public:
    // A clip of `def`, at frame 0 with its first frame's tags run, as a placed sprite starts.
    MovieClip(const Movie& movie, u16 id, const SpriteDef& def);

    const SpriteDef& def() const { return def_; }
    u32 currentFrame() const { return frame_; }  // 0-based
    u32 frameCount() const;
    bool playing() const { return playing_; }
    void play() { playing_ = true; }
    void stop() { playing_ = false; }

    // To a frame (0-based, clamped), as gotoAndStop / the interface's movieElementGotoFrame do,
    // without changing whether it plays: a later frame runs the frames' control tags in between;
    // an earlier one rebuilds the list from the first frame [I: Flash's rewind; FIRe's not traced].
    void gotoFrame(u32 frame);
    bool gotoLabel(const std::string& label);
    // One tick of the timeline (the movie's frame rate): the children first, then the next frame
    // when the clip plays, back to the first after the last [I: the order isn't traced]
    void advance() override;

    const std::map<u16, std::unique_ptr<DisplayObject>>& children() const { return children_; }
    DisplayObject* childByName(const std::string& name) const;
    // An instance path from this clip: names joined by '.' or '/' ("mc_cross_hud.cross_hud")
    DisplayObject* find(const std::string& path);

private:
    void runFrame(u32 frame);
    void place(const PlaceObject& p);
    std::unique_ptr<DisplayObject> instantiate(u16 characterId) const;

    const SpriteDef& def_;
    u32 frame_ = 0;
    bool playing_ = true;
    std::map<u16, std::unique_ptr<DisplayObject>> children_;
};

}  // namespace fire
