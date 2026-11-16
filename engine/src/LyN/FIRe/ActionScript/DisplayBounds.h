#pragma once

#include "FIRe/Swf/Records.h"

namespace LyN::FIRe {
class DisplayObject;
}

// A display object's bounds for _width and _height (twips): a shape's DefineShape rectangle, a
// text field's (fitted to its text when it sizes itself), a clip's children's united, each in its
// parent's space through its matrix. [I] Flash 8's rules as Ruffle has them (bounds of the
// "script" kind, MIT); FIRe's bounds code isn't traced.
namespace LyN::FIRe::ActionScript {

class Runtime;

// In the object's own space; false when it has nothing (an empty clip)
bool ownBounds(Runtime& rt, DisplayObject& d, Rect& out);

// Through its matrix, in its parent's space
bool boundsInParent(Runtime& rt, DisplayObject& d, Rect& out);

}  // namespace LyN::FIRe::ActionScript
