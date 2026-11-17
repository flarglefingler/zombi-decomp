#pragma once

#include <string>

#include "Gear/Types.h"
#include "FIRe/DisplayList/DisplayObject.h"

// What the script classes MovieClip, TextField and TextFormat share with the rest of FIRe
// (the classes themselves are installed by Builtins.h, in MovieClipBuiltins.cpp):
//   MovieClip   the gotos, duplicateMovieClip and removeMovieClip that the timeline actions and the
//               class's methods both run
//   TextField   the field's own script properties (text, htmlText, autoSize, textColor, ...)
//   TextFormat  the TextFormat object of a field's format, and the format a TextFormat object sets
// Was: movie_clip_methods.h, text_field_properties.h, text_format.h
// Each part keeps its own comments, addresses and markers.

namespace LyN::FIRe::ActionScript {

class Object;
class Runtime;
class Value;

}  // namespace LyN::FIRe::ActionScript

namespace LyN::FIRe {

class DisplayObject;
class MovieClip;
class TextField;

}  // namespace LyN::FIRe

namespace LyN::FIRe::ActionScript {

// The MovieClip operations the timeline actions share with the class's methods (MovieClipBuiltins.cpp):
// gotos (GotoFrame, GoToLabel, GotoFrame2; gotoAndStop, gotoAndPlay; nextFrame, prevFrame),
// duplicateMovieClip (CloneSprite) and removeMovieClip (RemoveSprite).

// GotoFrame2's frame (0xB1F510 -> 0xAFCAB0), gotoAndStop's and gotoAndPlay's [I: the methods
// as the action]: made a string, a whole decimal integer is the frame (1-based, wrapping), else a
// label (any case); nothing happens without one or for a number < 1 (the clip doesn't even stop);
// else stop, the goto (0xAEC650) with `sceneBias` added, and play if `play`. A path ("clip:3")
// isn't supported.
void gotoFrameValue(Runtime& runtime, MovieClip& clip, const Value& frame, bool play, u16 sceneBias);
void gotoFrameNumber(Runtime& runtime, MovieClip& clip, i32 frame1);
void gotoLabel(Runtime& runtime, MovieClip& clip, const std::string& label);
void nextFrame(Runtime& runtime, MovieClip& clip);
void prevFrame(Runtime& runtime, MovieClip& clip);

// A copy of a clip in its parent at a script depth (AS depth), named; nullptr if it can't be made
MovieClip* duplicateClip(Runtime& runtime, DisplayObject& source, const std::string& name, i32 depth);

// removeMovieClip: only what's at a script depth goes (Flash's rule)
void removeClip(Runtime& runtime, DisplayObject& display);

// A text field's own script properties (text, htmlText, html, autoSize, wordWrap, multiline,
// textWidth, textHeight, textColor, length, scroll...), answered by its script object beside the
// display properties: Flash Player keeps them in the object, not on TextField.prototype (FIRe's
// bootstrap gives the prototype only methods, 0xCFE390).
bool getTextFieldProperty(Runtime& runtime, TextField& field, const std::string& name, Value& out);
bool setTextFieldProperty(Runtime& runtime, TextField& field, const std::string& name, const Value& value);
bool isTextFieldProperty(const std::string& name);

// TextFormat objects and a text field's formats: a TextFormat of the field's format (getTextFormat,
// getNewTextFormat) and the fields a TextFormat sets (setTextFormat, setNewTextFormat).
Object* makeTextFormat(Runtime& runtime, const TextField& field, bool current);
TextField::Format formatOf(Runtime& runtime, Object* textFormat);

}  // namespace LyN::FIRe::ActionScript
