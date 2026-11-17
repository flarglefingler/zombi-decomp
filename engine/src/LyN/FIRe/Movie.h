#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "FIRe/Swf/EditText.h"
#include "FIRe/Swf/PlaceObject.h"
#include "FIRe/Swf/MorphShape.h"
#include "FIRe/Swf/Records.h"
#include "FIRe/Swf/SwfShape.h"

// FIRe's loaded movie and the interface's operations on its elements (docs/formats/fire.md 2.1 and 3).
// Movie: a loaded .feu, the SWF file whose tags it reads into characters by id, the sprites' frames, the exports and
// the init actions. BitmapDef, FontDef, GradientDef and SpriteDef are the characters FIRe adds to or keeps from the
// SWF's own; the control tags (FrameLabel, RemoveObject, DoAction, DoInitAction) are what a frame holds.
// setElementProperty / applyElementSettings: the movie element's operations on a display object found by its path.
// Was: Movie.h / MovieElement.h.

namespace LyN::FIRe {

class MovieClip;

}  // namespace LyN::FIRe

namespace LyN::Resource {
class Resource;
}

// FIRe's movies (.feu, tag FEU_, version 0): the resource's data is an uncompressed SWF 8 file
// whose signature is "UEF" (docs/formats/fire.md 2.1). The reader keeps what the tags define: the
// characters by id (shapes, sprites, text fields, and FIRe's bitmaps, fonts and gradients), the
// sprites' frames as their control tags, the exports and the init actions. The exe reads the tags
// as the timeline plays them (0xAE5710); the definitions it makes are the same.
namespace LyN::FIRe {

// FIRe's bitmap (tag 246, 0xAE4250): a texture by key, in place of the SWF's DefineBits tags.
struct BitmapDef {
    u16 id = 0;
    u16 width = 0;   // the tag's, in pixels (the texture's can differ)
    u16 height = 0;  // the tag's, in pixels (the texture's can differ)
    u32 textureKey = 0;  // the .tex
};

// FIRe's font (tag 251, 0xAE3D30): the .ffd to use, by language.
struct FontDef {
    u16 id = 0;
    u32 defaultKey = 0;  // the .ffd without a language of its own
    std::string name;
    bool bold = false;
    bool italic = false;
    std::vector<std::pair<std::string, u32>> languages;  // name, .ffd

    u32 keyFor(const std::string& language) const;
};

// FIRe's gradient character (tag 250, 0xAE3FD0, type 0xD): up to 16 stops the resource provider
// turns into a texture (0xB07730). Only HUD_DRC_APPLICATION has them.
struct GradientDef {
    u16 id = 0;
    u8 flags = 0;  // bit 4: the stops have alpha; the low nibble is kept [I]
    std::vector<GradientRecord> stops;
};

// What a frame's control tags do, in order.
struct FrameLabel {
    std::string name;
};

struct RemoveObject {
    u16 depth = 0;
};

struct DoAction {
    std::span<const u8> code;  // AVM1 bytecode (as/activation.h)
};

struct DoInitAction {  // in the root's frames: a sprite's class code, run once
    u16 spriteId = 0;
    std::span<const u8> code;
};

using ControlTag = std::variant<PlaceObject, RemoveObject, DoAction, FrameLabel, DoInitAction>;

struct SpriteDef {
    u16 id = 0;  // 0 for the movie's root
    u16 frameCount = 0;
    std::vector<std::vector<ControlTag>> frames;
    std::vector<std::pair<std::string, u32>> labels;  // name, frame index (0-based)

    std::optional<u32> labelFrame(const std::string& name) const;
};

enum class CharacterType : u8 { Shape, MorphShape, Sprite, EditText, Bitmap, Font, Gradient };

class Movie {
public:
    static constexpr f32 kFrameRateOne = 256.0f;  // the header's frame rate is 8.8 fixed point: 1.0 is 0x100
    static constexpr u8 kChannelMax = 255;        // a colour channel at full

    // Throws core::LoadError. An uncompressed SWF ("FWS") is read as a FIRe movie too (zd_fire's
    // tests of the ActionScript runtime)
    explicit Movie(std::vector<u8> swf);
    static std::unique_ptr<Movie> fromResource(const LyN::Resource::Resource& resource);

    u8 version() const { return version_; }
    size_t byteSize() const { return swf_.size(); }
    const Rect& stage() const { return stage_; }  // twips
    f32 frameRate() const { return frameRate88_ / kFrameRateOne; }  // frames per second
    u16 frameRate88() const { return frameRate88_; }                // the header's, 8.8 fixed point
    Rgba backgroundColor() const { return background_; }
    u32 tag249() const { return tag249_; }  // 0xAE71B0, the root's +0x404 [I: an exporter version]

    const SpriteDef& root() const { return root_; }

    std::optional<CharacterType> typeOf(u16 id) const;
    const Shape* shape(u16 id) const;
    const MorphShape* morphShape(u16 id) const;
    const SpriteDef* sprite(u16 id) const;
    const EditTextDef* editText(u16 id) const;
    const BitmapDef* bitmap(u16 id) const;
    const FontDef* font(u16 id) const;
    const GradientDef* gradient(u16 id) const;
    const std::vector<FontDef>& fonts() const { return fonts_; }

    const std::unordered_map<std::string, u16>& exports() const { return exports_; }
    std::optional<u16> exported(const std::string& name) const;
    std::string exportName(u16 id) const;  // "" if none
    const std::vector<std::pair<u16, std::span<const u8>>>& initActions() const { return initActions_; }

    // Counts for checking against tools/zombi/feu.py
    size_t tagCount() const { return tagCount_; }
    size_t characterCount() const { return characters_.size(); }

private:
    void readTimeline(std::span<const u8> tags, SpriteDef& sprite);

    std::vector<u8> swf_;
    u8 version_ = 0;
    Rect stage_;
    u16 frameRate88_ = 0;
    Rgba background_{kChannelMax, kChannelMax, kChannelMax, kChannelMax};  // opaque white until the SWF sets it
    u32 tag249_ = 0;
    SpriteDef root_;
    struct Entry {
        CharacterType type;
        u32 index;
    };

    std::unordered_map<u16, Entry> characters_;
    std::vector<Shape> shapes_;
    std::vector<MorphShape> morphShapes_;
    std::vector<SpriteDef> sprites_;
    std::vector<EditTextDef> editTexts_;
    std::vector<BitmapDef> bitmaps_;
    std::vector<FontDef> fonts_;
    std::vector<GradientDef> gradients_;
    std::unordered_map<std::string, u16> exports_;
    std::vector<std::pair<u16, std::span<const u8>>> initActions_;
    size_t tagCount_ = 0;
};

}  // namespace LyN::FIRe

namespace LyN::FIRe {

// The interface's movie element operations (FIRe::FIRe_Interface vt+0x60-0x88, 0x6E5280...;
// docs/formats/fire.md 3) on a display object found by its instance path: position, scale,
// rotation, visibility, alpha, text, frame. The gamecode reaches them with stage 4; the debug
// path (ZD_FIRE_SET) uses them now. [I] Their units are Flash's script properties' (_x and _y in
// stage pixels, _xscale and _yscale in percent, _rotation in degrees, _alpha 0-100, htmlText);
// the exe's conversions aren't traced (docs/deviations.md T30).
// One property: x, y, xscale, yscale, rotation, visible, alpha, text (htmlText), frame (1-based,
// gotoAndStop), label (gotoAndStop), play, stop; and a text field's script properties autosize
// (none, left, center, right), wordwrap, multiline. False if the path or the property doesn't
// apply.
bool setElementProperty(MovieClip& root, const std::string& path, const std::string& property,
                        const std::string& value);

// "path:prop=value,prop=value;path:prop=value" (ZD_FIRE_SET); logs what it can't apply.
void applyElementSettings(MovieClip& root, const std::string& settings);

}  // namespace LyN::FIRe
