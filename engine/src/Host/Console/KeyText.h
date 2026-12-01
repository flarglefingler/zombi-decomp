#pragma once

#include <string>

#include "Gear/Types.h"

// KeyText (header): the character a key stands for, on a US keyboard, for the developer console when the platform
// delivers no typed text (the headless mode's scripted keys, ZOMBI --headless --input; the window gets the layout's
// own characters from SDL, Platform::Input::text). Ours.
namespace Host::Console {

// The text a key press types: letters (upper case with Shift), digits (with Shift their symbols), Space, - _ . , / ;
// ' = [ ] \ and `. Empty for any other key.
std::string keyText(u8 virtualKey, bool shift);

}  // namespace Host::Console
