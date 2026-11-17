#pragma once

#include <string>

#include "Gear/Types.h"
#include "FIRe/DisplayList/DisplayObject.h"

// MovieClipBuiltins (header): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   movie_clip_methods.h             (no class of its own)
//   text_field_properties.h          (no class of its own)
//   text_format.h                    (no class of its own)

namespace LyN::FIRe::ActionScript {

class Object;
class Runtime;

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe {
class DisplayObject;
class MovieClip;
}  // namespace LyN::FIRe

// The MovieClip operations the timeline actions share with the class's methods (MovieClipBuiltins.cpp):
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

namespace LyN::FIRe {
class TextField;
}

// A text field's own script properties (text, htmlText, html, autoSize, wordWrap, multiline,
// textWidth, textHeight, textColor, length, scroll...), answered by its script object beside the
// display properties: Flash Player keeps them in the object, not on TextField.prototype (FIRe's
// bootstrap gives the prototype only methods, 0xCFE390).
namespace LyN::FIRe::ActionScript {

class Runtime;
class Value;

bool getTextFieldProperty(Runtime& rt, TextField& field, const std::string& name, Value& out);
bool setTextFieldProperty(Runtime& rt, TextField& field, const std::string& name, const Value& value);
bool isTextFieldProperty(const std::string& name);

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe::ActionScript {

// TextFormat objects and a text field's formats: a TextFormat of the field's format (getTextFormat,
// getNewTextFormat) and the fields a TextFormat sets (setTextFormat, setNewTextFormat).
Object* makeTextFormat(Runtime& rt, const TextField& field, bool current);
TextField::Format formatOf(Runtime& rt, Object* textFormat);

}  // namespace LyN::FIRe::ActionScript
