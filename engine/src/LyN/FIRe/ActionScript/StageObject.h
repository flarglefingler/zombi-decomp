#pragma once

#include <string>

#include "FIRe/ActionScript/ActionScriptObject.h"

namespace LyN::FIRe {
class DisplayObject;
class MovieClip;
class TextField;
}  // namespace LyN::FIRe

// The script object of a display object (a movie clip or a text field; docs/formats/fire.md 8.5):
// besides its own properties, it answers the path names (_root, _parent, _global, _levelN), its
// children by instance name and the display properties (_x, _y, _alpha... and FIRe's
// _fireDPSId), in Flash 8's order (Ruffle's stage_object.rs, MIT, read for it). It outlives its
// display object when the scripts keep it: then it has none and answers only its properties.
namespace LyN::FIRe::ActionScript {

class StageObject : public Object {
public:
    StageObject(Value proto, DisplayObject* display) : Object(std::move(proto)), display_(display) {}
    ~StageObject() override;
    Class cls() const override { return Class::Stage; }

    DisplayObject* display() const { return display_; }
    MovieClip* clip() const;            // the display object if it's a movie clip
    TextField* textField() const;       // ... a text field
    void detach() { display_ = nullptr; }  // the display object is gone

protected:
    bool getLocal(Runtime& rt, const std::string& name, Value& out) override;
    bool setLocal(Runtime& rt, const std::string& name, const Value& value) override;
    bool hasLocal(Runtime& rt, const std::string& name) override;
    void localKeys(std::vector<std::string>& keys) override;

private:
    DisplayObject* display_;
};

// The script object of a display object, or its parent's for one without (a shape)
Value objectOf(Runtime& rt, DisplayObject* display);

// _level0.a.b (TargetPath, String(clip)) and /a/b (_target)
std::string displayPath(const DisplayObject& d);
std::string slashPath(const DisplayObject& d);
DisplayObject* rootOf(DisplayObject* d);

// A child of a clip by instance name (SWF 7+: case-sensitive), the lowest depth first
DisplayObject* childNamed(DisplayObject* container, const std::string& name);

// The display properties by name ("_x"; never case-sensitive) or by GetProperty / SetProperty's
// index (the SWF specification's order, _x 0 ... _ymouse 21); false if there's no such property
bool getDisplayProperty(Runtime& rt, DisplayObject& d, const std::string& name, Value& out);
bool setDisplayProperty(Runtime& rt, DisplayObject& d, const std::string& name, const Value& value);
bool isDisplayProperty(const std::string& name);
const char* displayPropertyName(u32 index);  // nullptr past the table

// The scale and rotation properties' setters (0xAED0A0 cases 2, 3 and 10): the number is kept as it
// is, in percent or degrees, and the matrix is rebuilt from it in 16.16 with the exe's sines
void setScaleX(DisplayObject& d, f64 percent);
void setScaleY(DisplayObject& d, f64 percent);
void setRotation(DisplayObject& d, f64 degrees);

}  // namespace LyN::FIRe::ActionScript
