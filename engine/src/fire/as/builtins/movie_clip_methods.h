#pragma once

#include <string>

#include "core/types.h"

namespace fire {
class DisplayObject;
class MovieClip;
}  // namespace fire

// The MovieClip operations the timeline actions share with the class's methods (movie_clip.cpp):
// gotos (GotoFrame, GoToLabel, GotoFrame2; gotoAndStop, gotoAndPlay; nextFrame, prevFrame),
// duplicateMovieClip (CloneSprite) and removeMovieClip (RemoveSprite).
namespace fire::as {

class Runtime;
class Value;

// gotoAndStop / gotoAndPlay's argument (Ruffle's goto_frame, MIT): a whole number is a frame
// (1-based; <= 0 does nothing, past the end the last), anything else as a string a frame number
// or a label; `play` sets whether the clip plays; `sceneBias` (GotoFrame2) is added to a number
void gotoFrameValue(Runtime& rt, MovieClip& clip, const Value& frame, bool play, u16 sceneBias);
void gotoFrameNumber(Runtime& rt, MovieClip& clip, i32 frame1);
void gotoLabel(Runtime& rt, MovieClip& clip, const std::string& label);
void nextFrame(Runtime& rt, MovieClip& clip);
void prevFrame(Runtime& rt, MovieClip& clip);
// A copy of a clip in its parent at a script depth (AS depth), named; nullptr if it can't be made
MovieClip* duplicateClip(Runtime& rt, DisplayObject& source, const std::string& name, i32 depth);
// removeMovieClip: only what's at a script depth goes (Flash's rule)
void removeClip(Runtime& rt, DisplayObject& d);

}  // namespace fire::as
