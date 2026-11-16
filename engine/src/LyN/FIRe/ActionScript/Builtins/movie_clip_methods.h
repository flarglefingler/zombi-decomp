#pragma once

#include <string>

#include "Gear/Core/Types.h"

namespace LyN::FIRe {
class DisplayObject;
class MovieClip;
}  // namespace LyN::FIRe

// The MovieClip operations the timeline actions share with the class's methods (movie_clip.cpp):
// gotos (GotoFrame, GoToLabel, GotoFrame2; gotoAndStop, gotoAndPlay; nextFrame, prevFrame),
// duplicateMovieClip (CloneSprite) and removeMovieClip (RemoveSprite).
namespace LyN::FIRe::ActionScript {

class Runtime;
class Value;

// GotoFrame2's frame (0xB1F510 -> 0xAFCAB0), gotoAndStop's and gotoAndPlay's [I: the methods
// as the action]: made a string, a whole decimal integer is the frame (1-based, wrapping), else a
// label (any case); nothing happens without one or for a number < 1 (the clip doesn't even stop);
// else stop, the goto (0xAEC650) with `sceneBias` added, and play if `play`. A path ("clip:3")
// isn't supported.
void gotoFrameValue(Runtime& rt, MovieClip& clip, const Value& frame, bool play, u16 sceneBias);
void gotoFrameNumber(Runtime& rt, MovieClip& clip, i32 frame1);
void gotoLabel(Runtime& rt, MovieClip& clip, const std::string& label);
void nextFrame(Runtime& rt, MovieClip& clip);
void prevFrame(Runtime& rt, MovieClip& clip);

// A copy of a clip in its parent at a script depth (AS depth), named; nullptr if it can't be made
MovieClip* duplicateClip(Runtime& rt, DisplayObject& source, const std::string& name, i32 depth);

// removeMovieClip: only what's at a script depth goes (Flash's rule)
void removeClip(Runtime& rt, DisplayObject& d);

}  // namespace LyN::FIRe::ActionScript
