#pragma once

#include <string>

namespace fire {
class TextField;
}

// A text field's own script properties (text, htmlText, html, autoSize, wordWrap, multiline,
// textWidth, textHeight, textColor, length, scroll...), answered by its script object beside the
// display properties: Flash Player keeps them in the object, not on TextField.prototype (FIRe's
// bootstrap gives the prototype only methods, 0xCFE390).
namespace fire::as {

class Runtime;
class Value;

bool getTextFieldProperty(Runtime& rt, TextField& field, const std::string& name, Value& out);
bool setTextFieldProperty(Runtime& rt, TextField& field, const std::string& name, const Value& value);
bool isTextFieldProperty(const std::string& name);

}  // namespace fire::as
