#pragma once

#include <string>

// The interface's movie element operations (FIRe::FIRe_Interface vt+0x60-0x88, 0x6E5280...;
// docs/formats/fire.md 3) on a display object found by its instance path: position, scale,
// rotation, visibility, alpha, text, frame. The gamecode reaches them with stage 4; the debug
// path (ZD_FIRE_SET) uses them now. [I] Their units are Flash's script properties' (_x and _y in
// stage pixels, _xscale and _yscale in percent, _rotation in degrees, _alpha 0-100, htmlText);
// the exe's conversions aren't traced (docs/deviations.md T30).
namespace LyN::FIRe {

class MovieClip;

// One property: x, y, xscale, yscale, rotation, visible, alpha, text (htmlText), frame (1-based,
// gotoAndStop), label (gotoAndStop), play, stop; and a text field's script properties autosize
// (none, left, center, right), wordwrap, multiline. False if the path or the property doesn't
// apply.
bool setElementProperty(MovieClip& root, const std::string& path, const std::string& property,
                        const std::string& value);

// "path:prop=value,prop=value;path:prop=value" (ZD_FIRE_SET); logs what it can't apply.
void applyElementSettings(MovieClip& root, const std::string& settings);

}  // namespace LyN::FIRe
