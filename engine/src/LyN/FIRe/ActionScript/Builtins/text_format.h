#pragma once

#include "FIRe/DisplayList/TextField.h"

// TextFormat objects and a text field's formats: a TextFormat of the field's format (getTextFormat,
// getNewTextFormat) and the fields a TextFormat sets (setTextFormat, setNewTextFormat).
namespace LyN::FIRe::ActionScript {

class Object;
class Runtime;

Object* makeTextFormat(Runtime& rt, const TextField& field, bool current);
TextField::Format formatOf(Runtime& rt, Object* textFormat);

}  // namespace LyN::FIRe::ActionScript
