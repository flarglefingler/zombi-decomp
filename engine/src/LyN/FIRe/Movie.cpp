#include "FIRe/Movie.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>

#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/DisplayList/DisplayObject.h"

// A loaded FIRe movie (.feu): the SWF reader that turns the file's tags into characters by id, the sprites' frames,
// the exports and the init actions (Movie, with the character types FontDef and SpriteDef), and the interface's movie
// element operations on a display object found by its path (setElementProperty, applyElementSettings).
// Was: Movie.cpp / MovieElement.cpp (their headers Movie.h / MovieElement.h are folded into Movie.h).
// Specified by docs/formats/fire.md 2.1 (the movies) and 3 (the interface's element operations).

namespace LyN::FIRe {

namespace {

// RECORDHEADER (the SWF's tag header): u16 code << 6 | length, a u32 length after it when the short one is 0x3F
constexpr size_t kTagHeaderSize = 2;
constexpr size_t kLongLengthSize = 4;
constexpr u16 kTagCodeShift = 6;
constexpr u16 kShortLengthMask = 0x3F;
constexpr size_t kLongLengthMarker = 0x3F;  // the short length that says the real one follows as a u32

// The file: "UEF" (or "FWS"), the version byte, the u32 file length, then the stage rectangle
// (docs/formats/fire.md 2.1)
constexpr size_t kFileHeaderSize = 8;

// A DefineSprite tag (39) starts with the u16 id and the u16 frame count; a DoInitAction tag (59) with the u16
// sprite id
constexpr size_t kSpriteTagHeaderSize = 4;
constexpr size_t kInitActionTagHeaderSize = 2;

// FIRe's gradient tag (250, 0xAE3FD0): up to 16 stops, the flags' bit 4 says they carry alpha, 3 bytes between the
// count and the stops
constexpr u32 kMaxGradientStops = 16;
constexpr u8 kGradientStopsHaveAlpha = 0x10;
constexpr size_t kGradientHeaderPadding = 3;

// FIRe's font tag (251): the style byte's bit 7 and bit 6 (0xAE6DB0 reads them in this order [I: bold, italic])
constexpr u8 kFontBoldBit = 0x80;
constexpr u8 kFontItalicBit = 0x40;

// ASCII letters in either case: 'a' is 'A' plus this
constexpr int kAsciiCaseDistance = 32;

// The alpha property is 0-100 and the colour transform's multiplier is 8.8 fixed point (256 is one; Records.h)
constexpr f64 kColorMultiplierOne = 256.0;
constexpr f64 kAlphaPercentOne = 100.0;
constexpr size_t kAlphaChannel = 3;  // the colour transform's r, g, b, a

// The settings string: "path:prop=value,prop=value;path:prop=value"
constexpr char kItemSeparator = ';';
constexpr char kPathSeparator = ':';
constexpr char kPropertySeparator = ',';
constexpr char kValueSeparator = '=';

constexpr int kCannotSetElementPropertyCode = 9004;  // the warning's code in the log

// A hex string key ("44D3" is 000044D3), as tags 246 and 251 store them
u32 hexKey(const std::string& text) { return u32(std::strtoul(text.c_str(), nullptr, 16)); }

struct RawTag {
    u16 code;
    std::span<const u8> data;
};

// RECORDHEADER: u16 code << 6 | length, a u32 length after it when the short one is 0x3F
std::vector<RawTag> readTags(std::span<const u8> data) {
    std::vector<RawTag> tags;
    size_t position = 0;

    while (position + kTagHeaderSize <= data.size()) {
        const u16 header = Gear::readU16(data.data() + position);
        position += kTagHeaderSize;

        const u16 code = header >> kTagCodeShift;
        size_t length = header & kShortLengthMask;
        if (length == kLongLengthMarker) {
            if (position + kLongLengthSize > data.size()) throw Gear::LoadError("fire: tag header past the end");

            length = Gear::readU32(data.data() + position);
            position += kLongLengthSize;
        }

        if (position + length > data.size()) throw Gear::LoadError(Gear::format("fire: tag %u past the end", code));

        tags.push_back({code, data.subspan(position, length)});
        position += length;
        if (code == 0) break;
    }

    return tags;
}

}  // namespace

u32 FontDef::keyFor(const std::string& language) const {
    for (const auto& [name, key] : languages) {
        if (name == language) return key;
    }

    return defaultKey;
}

// The first frame with the label, ASCII letters in either case (FIRe's 0xAE64E0 walks the frame
// tags; 0xB31F00 compares through the table at 0xD08FA8, which lowers A-Z only)
std::optional<u32> SpriteDef::labelFrame(const std::string& name) const {
    auto lower = [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? char(letter + kAsciiCaseDistance) : letter;
    };

    for (const auto& [label, frame] : labels) {
        if (label.size() == name.size() &&
            std::equal(label.begin(), label.end(), name.begin(),
                       [&](char left, char right) { return lower(left) == lower(right); })) {
            return frame;
        }
    }

    return std::nullopt;
}

Movie::Movie(std::vector<u8> swf) : swf_(std::move(swf)) {
    const std::span<const u8> data(swf_);
    const bool uef = data.size() >= kFileHeaderSize && data[0] == 'U' && data[1] == 'E' && data[2] == 'F';
    const bool fws = data.size() >= kFileHeaderSize && data[0] == 'F' && data[1] == 'W' && data[2] == 'S';

    if (!uef && !fws) throw Gear::LoadError("fire: not a FIRe movie (no UEF)");

    version_ = data[3];
    TagReader reader(data, kFileHeaderSize);
    {
        BitReader bits(data, kFileHeaderSize);
        stage_ = readRect(bits);
        reader.seek(bits.bytePos());
    }

    frameRate88_ = reader.u16_();
    root_.frameCount = reader.u16_();
    readTimeline(data.subspan(reader.pos()), root_);
}

std::unique_ptr<Movie> Movie::fromResource(const LyN::Resource::Resource& resource) {
    resource.expectTag("FEU_");
    const auto data = resource.data();

    return std::make_unique<Movie>(std::vector<u8>(data.begin(), data.end()));
}

// The tags as 0xAE5710 dispatches them: definitions (shapes 0xAE47C0, morph shapes 0xAE4710,
// text fields 0xAE3CA0, sprites 0xAE4CF0, FIRe's bitmaps 0xAE4250, gradients 0xAE3FD0, fonts
// 0xAE3D30), exports (0xAE61C0), init actions (0xAE4670), and the frame's control tags
// (PlaceObject2/3 0xAEABB0, RemoveObject 0xAEBF60, DoAction 0xAEB520, frame labels, ShowFrame).
//
// Left whole although it is long: the arms of the switch read the tag into the movie's own vectors, and moving the
// bitmap, gradient and font arms into file-local readers made the compiler lay the function out differently
// (checked with the assembly compare), so the cut was undone.
void Movie::readTimeline(std::span<const u8> tags, SpriteDef& sprite) {
    sprite.frames.assign(1, {});

    for (const RawTag& tag : readTags(tags)) {
        tagCount_++;
        auto define = [&](u16 id, CharacterType type, u32 index) { characters_[id] = {type, index}; };

        switch (tag.code) {
            case 0:  // End
                break;
            case 1:  // ShowFrame
                sprite.frames.emplace_back();
                break;
            case 2:  // DefineShape
            case 22:  // DefineShape2
            case 32:  // DefineShape3
            case 83:  // DefineShape4
            {
                Shape shape = parseShape(tag.code, tag.data);
                define(shape.id, CharacterType::Shape, u32(shapes_.size()));
                shapes_.push_back(std::move(shape));
                break;
            }
            case 46:  // DefineMorphShape; DefineMorphShape2 (84) keeps only its id
            case 84: {
                MorphShape morphShape =
                    tag.code == 46 ? parseMorphShape(tag.code, tag.data) : MorphShape{TagReader(tag.data).u16_()};
                define(morphShape.id, CharacterType::MorphShape, u32(morphShapes_.size()));
                morphShapes_.push_back(std::move(morphShape));

                break;
            }
            case 37: {  // DefineEditText
                EditTextDef editText = parseEditText(tag.data);
                define(editText.id, CharacterType::EditText, u32(editTexts_.size()));
                editTexts_.push_back(std::move(editText));
                break;
            }
            case 39: {  // DefineSprite: u16 id, u16 frame count, its own tags
                TagReader reader(tag.data);
                SpriteDef definedSprite;
                definedSprite.id = reader.u16_();
                definedSprite.frameCount = reader.u16_();
                readTimeline(tag.data.subspan(kSpriteTagHeaderSize), definedSprite);
                define(definedSprite.id, CharacterType::Sprite, u32(sprites_.size()));
                sprites_.push_back(std::move(definedSprite));

                break;
            }
            case 246: {  // FIRe's bitmap: u16 id, u16 width, u16 height, the .tex key in hex, u16 0
                TagReader reader(tag.data);
                BitmapDef bitmap;
                bitmap.id = reader.u16_();
                bitmap.width = reader.u16_();
                bitmap.height = reader.u16_();
                bitmap.textureKey = hexKey(reader.cstr());
                define(bitmap.id, CharacterType::Bitmap, u32(bitmaps_.size()));
                bitmaps_.push_back(bitmap);

                break;
            }
            case 249:  // 0xAE71B0: a u32 kept at the root's +0x404
                tag249_ = TagReader(tag.data).u32_();
                break;
            case 250: {  // FIRe's gradient: u16 id, flags, count, 3 bytes, the stops (ratio, RGB[A])
                TagReader reader(tag.data);
                GradientDef gradient;
                gradient.id = reader.u16_();
                gradient.flags = reader.u8_();

                const u8 count = reader.u8_();
                reader.skip(kGradientHeaderPadding);
                for (u32 i = 0; i < count && i < kMaxGradientStops; i++) {
                    GradientRecord stop;
                    stop.ratio = reader.u8_();
                    stop.color = (gradient.flags & kGradientStopsHaveAlpha) ? reader.rgba() : reader.rgb();
                    gradient.stops.push_back(stop);
                }

                define(gradient.id, CharacterType::Gradient, u32(gradients_.size()));
                gradients_.push_back(std::move(gradient));
                break;
            }
            case 251: {  // FIRe's font: u16 id, the default .ffd key, the name, 2 bits, the languages
                TagReader reader(tag.data);
                FontDef font;
                font.id = reader.u16_();
                font.defaultKey = hexKey(reader.cstr());
                font.name = reader.cstr();

                const u8 styleBits = reader.u8_();  // 0xAE6DB0 reads bit 7 then bit 6 [I: bold, italic]
                font.bold = styleBits & kFontBoldBit;
                font.italic = styleBits & kFontItalicBit;

                const u16 languageCount = reader.u16_();
                for (u32 i = 0; i < languageCount; i++) {
                    std::string language = reader.cstr();
                    font.languages.push_back({std::move(language), hexKey(reader.cstr())});
                }

                define(font.id, CharacterType::Font, u32(fonts_.size()));
                fonts_.push_back(std::move(font));
                break;
            }
            case 56: {  // ExportAssets
                TagReader reader(tag.data);
                const u16 count = reader.u16_();
                for (u32 i = 0; i < count; i++) {
                    const u16 id = reader.u16_();
                    exports_[reader.cstr()] = id;
                }

                break;
            }
            case 59: {  // DoInitAction: u16 sprite id, the code (0xAE4670)
                const u16 spriteId = TagReader(tag.data).u16_();
                initActions_.push_back({spriteId, tag.data.subspan(kInitActionTagHeaderSize)});
                sprite.frames.back().push_back(DoInitAction{spriteId, tag.data.subspan(kInitActionTagHeaderSize)});
                break;
            }
            case 9:  // SetBackgroundColor (0xADF860)
                background_ = TagReader(tag.data).rgb();
                break;
            case 26:  // PlaceObject2
            case 70:  // PlaceObject3
                sprite.frames.back().push_back(parsePlaceObject(tag.code, tag.data));
                break;
            case 28:  // RemoveObject2: u16 depth
                sprite.frames.back().push_back(RemoveObject{TagReader(tag.data).u16_()});

                break;
            case 12:  // DoAction
                sprite.frames.back().push_back(DoAction{tag.data});
                break;
            case 43: {  // FrameLabel
                const std::string label = TagReader(tag.data).cstr();
                sprite.labels.push_back({label, u32(sprite.frames.size() - 1)});
                sprite.frames.back().push_back(FrameLabel{label});
                break;
            }
            case 69:  // FileAttributes
                break;
            default:  // a tag the loader doesn't read: no shipped movie has one (OT-1242)
                break;
        }
    }

    // the frames after the last ShowFrame hold nothing
    if (sprite.frames.size() > 1 && sprite.frames.back().empty()) sprite.frames.pop_back();
    if (sprite.frames.size() < sprite.frameCount) sprite.frames.resize(sprite.frameCount);
}

std::optional<CharacterType> Movie::typeOf(u16 id) const {
    auto found = characters_.find(id);
    if (found == characters_.end()) return std::nullopt;

    return found->second.type;
}

#define FIRE_CHARACTER(Fn, Type, Vec, Ret)                                                                             \
    const Ret* Movie::Fn(u16 id) const {                                                                               \
        auto found = characters_.find(id);                                                                             \
        if (found == characters_.end() || found->second.type != CharacterType::Type) return nullptr;                   \
        return &Vec[found->second.index];                                                                              \
    }
FIRE_CHARACTER(shape, Shape, shapes_, Shape)
FIRE_CHARACTER(morphShape, MorphShape, morphShapes_, MorphShape)
FIRE_CHARACTER(sprite, Sprite, sprites_, SpriteDef)
FIRE_CHARACTER(editText, EditText, editTexts_, EditTextDef)
FIRE_CHARACTER(bitmap, Bitmap, bitmaps_, BitmapDef)
FIRE_CHARACTER(font, Font, fonts_, FontDef)
FIRE_CHARACTER(gradient, Gradient, gradients_, GradientDef)
#undef FIRE_CHARACTER

std::optional<u16> Movie::exported(const std::string& name) const {
    auto found = exports_.find(name);
    if (found == exports_.end()) return std::nullopt;

    return found->second;
}

std::string Movie::exportName(u16 id) const {
    for (const auto& [name, exportedId] : exports_) {
        if (exportedId == id) return name;
    }

    return "";
}

bool setElementProperty(MovieClip& root, const std::string& path, const std::string& property,
                        const std::string& value) {
    DisplayObject* displayObject = root.find(path);
    if (!displayObject) return false;

    const f64 number = std::strtod(value.c_str(), nullptr);
    Matrix matrix = displayObject->matrix();
    if (property == "x" || property == "y") {
        // one assignment through a conditional lvalue: an if / else compiles to other instructions (checked)
        (property == "x" ? matrix.tx : matrix.ty) = toTwips(number);
        displayObject->setMatrix(matrix);
        displayObject->markScripted();

        return true;
    }

    if (property == "xscale") {
        ActionScript::setScaleX(*displayObject, number);  // the scripts' own property setters (0xAFDAE0 -> 0xAED0A0)

        return true;
    }

    if (property == "yscale") {
        ActionScript::setScaleY(*displayObject, number);

        return true;
    }

    if (property == "rotation") {
        ActionScript::setRotation(*displayObject, number);

        return true;
    }

    if (property == "visible") {
        displayObject->setVisible(number != 0);

        return true;
    }

    if (property == "alpha") {
        ColorTransform colorTransform = displayObject->colorTransform();
        colorTransform.mult[kAlphaChannel] = i32(std::lround(number * kColorMultiplierOne / kAlphaPercentOne));
        displayObject->setColorTransform(colorTransform);
        displayObject->markAlphaScripted();

        return true;
    }

    if (displayObject->kind() == DisplayObject::Kind::TextField) {
        TextField* field = static_cast<TextField*>(displayObject);
        if (property == "text") {
            field->setHtmlText(value);

            return true;
        }

        // the script properties hud.common.TextW's alignment sets (stage 3 runs them)
        if (property == "autosize") {
            TextField::AutoSize autoSize = TextField::kNone;
            if (value == "left" || value == "true") {
                autoSize = TextField::kLeft;
            } else if (value == "center") {
                autoSize = TextField::kCenter;
            } else if (value == "right") {
                autoSize = TextField::kRight;
            }

            field->setAutoSize(autoSize);

            return true;
        }

        if (property == "wordwrap") {
            field->setWordWrap(number != 0);

            return true;
        }

        if (property == "multiline") {
            field->setMultiline(number != 0);

            return true;
        }
    }

    if (displayObject->kind() != DisplayObject::Kind::MovieClip) return false;

    MovieClip* clip = static_cast<MovieClip*>(displayObject);
    if (property == "frame") {
        clip->gotoFrame(u32(std::max(1.0, number)) - 1);
        clip->stop();

        return true;
    }

    if (property == "label") {
        clip->stop();

        return clip->gotoLabel(value);
    }

    if (property == "play") {
        clip->play();

        return true;
    }

    if (property == "stop") {
        clip->stop();

        return true;
    }

    return false;
}

void applyElementSettings(MovieClip& root, const std::string& settings) {
    size_t start = 0;

    while (start < settings.size()) {
        size_t end = settings.find(kItemSeparator, start);
        if (end == std::string::npos) end = settings.size();

        const std::string item = settings.substr(start, end - start);
        start = end + 1;

        const size_t colon = item.find(kPathSeparator);
        if (colon == std::string::npos) continue;

        std::string path = item.substr(0, colon);
        while (!path.empty() && path.front() == ' ') path.erase(path.begin());

        size_t position = colon + 1;
        while (position < item.size()) {
            size_t comma = item.find(kPropertySeparator, position);
            if (comma == std::string::npos) comma = item.size();

            const std::string assignment = item.substr(position, comma - position);
            position = comma + 1;

            const size_t equals = assignment.find(kValueSeparator);
            const std::string property = assignment.substr(0, equals);
            const std::string value = equals == std::string::npos ? "" : assignment.substr(equals + 1);

            if (!setElementProperty(root, path, property, value)) {
                Gear::logCoded("FIRe", Gear::Severity::Warning, kCannotSetElementPropertyCode,
                               "can't set %s of '%s' to '%s'", property.c_str(), path.c_str(), value.c_str());
            }
        }
    }
}

}  // namespace LyN::FIRe
