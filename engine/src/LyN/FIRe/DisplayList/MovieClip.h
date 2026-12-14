#pragma once

#include <vector>
#include "Abi/FIRe.h"
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "FIRe/DisplayList/DisplayObject.h"

// MovieClip: a sprite on a display list (Flash's MovieClip), the fourth kind of DisplayObject.h's objects.
// It has its own display list by depth and its timeline,
// whose frames' control tags place, move and remove the children (PlaceObject2/3 0xAEABB0,
// RemoveObject 0xAEBF60, run as 0xAE5710 reads them) and queue its scripts (DoAction 0xAEB520,
// DoInitAction 0xAE4670) through the player's ScriptHost. The semantics are the SWF
// specification's and Flash 8's (Ruffle, MIT, read for the gotos); where FIRe's own handling
// isn't traced the code says [I].
// Was: MovieClip.h (unchanged name; rewritten for readability).
// Specs: docs/formats/fire.md 8.5, 3.
namespace LyN::FIRe {

struct SpriteDef;
struct PlaceObject;
class ScriptHost;

class MovieClip : public DisplayObject {
public:
    // A clip of `def`, before its first frame (firstFrame runs it); `host` runs its scripts
    // (none: a static view)
    MovieClip(const Movie& movie, u16 id, const SpriteDef& def, ScriptHost* host);
    ~MovieClip() override;

    // Additional draws share the current frame without starting another timeline.
    std::vector<::FIRe::FIRe_Interface::Placement> copies;

    const SpriteDef& def() const { return def_; }
    ScriptHost* host() const { return host_; }
    u32 currentFrame() const { return frame_; }  // 0-based
    u32 frameCount() const;
    bool playing() const { return playing_; }
    void play() { playing_ = true; }
    void stop() { playing_ = false; }

    // Enters the first frame: the load event, then frame 0's tags (Flash's first run_frame)
    void firstFrame();
    bool loaded() const { return loaded_; }

    // FIRe's enterFrame flag (the timeline's +0x88 bit 15): set when the clip is made (0xAE0DF6)
    // and when a script sets its onEnterFrame (0xAEDF9D), cleared by a frame that finds no handler
    // (0xAE51E0); only a clip with it gets the enterFrame event
    bool enterFrameFlag() const { return enterFrameFlag_; }
    void setEnterFrameFlag(bool flag) { enterFrameFlag_ = flag; }

    // To a frame (0-based, clamped), as gotoAndStop does, without changing whether it plays
    // (Flash's goto, after Ruffle's run_goto): the frames between are stepped through and their
    // placements merged by depth; going back starts again from the first frame, keeping the
    // children that would be there (same depth and placement) and those scripts made; only the
    // target frame's scripts are queued
    void gotoFrame(u32 frame);
    std::optional<u32> labelFrame(const std::string& label) const;
    bool gotoLabel(const std::string& label);

    // One tick of the timeline: the next frame when the clip plays, back to the first after the
    // last (an implicit goto)
    void step();

    // A static view's tick (no scripts): the children first, then this clip [I: the order isn't
    // traced; with scripts the player runs the clips in Flash's order, as::TimelineScripts]
    void advance() override;

    const std::map<i32, std::unique_ptr<DisplayObject>>& children() const { return children_; }
    DisplayObject* childAt(i32 depth) const;
    DisplayObject* childByName(const std::string& name) const;

    // An instance path from this clip: names joined by '.' or '/' ("mc_cross_hud.cross_hud")
    DisplayObject* find(const std::string& path);

    // The scripts' changes to the display list (attachMovie, createEmptyMovieClip,
    // duplicateMovieClip, removeMovieClip, swapDepths): a child added at a depth (what's there
    // goes), removed, moved
    DisplayObject* addChild(std::unique_ptr<DisplayObject> child, i32 depth);
    void removeChild(i32 depth);
    void moveChild(i32 from, i32 to);  // swaps with what's at `to`
    i32 highestDepth() const;  // the deepest child's depth, or -1 for none

    // A new display object of a character of this clip's movie (nullptr if it can't be placed)
    std::unique_ptr<DisplayObject> instantiate(u16 characterId) const;

private:
    void runFrame(u32 frame, bool scripts);
    void place(const PlaceObject& placement);
    void applyPlace(DisplayObject& target, const PlaceObject& placement);
    DisplayObject* placeNew(u16 characterId, const PlaceObject& placement);
    void erase(i32 depth);

    const SpriteDef& def_;
    ScriptHost* host_;
    u32 frame_ = 0;
    bool playing_ = true;
    bool loaded_ = false;
    bool enterFrameFlag_ = true;
    std::map<i32, std::unique_ptr<DisplayObject>> children_;
};

}  // namespace LyN::FIRe
