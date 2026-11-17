#include "FIRe/Movie.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>

#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/DisplayList/TextField.h"

// Movie (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Movie.cpp                         (no class of its own)
//   MovieElement.cpp                  (no class of its own)

namespace LyN::FIRe {

namespace {

// A hex string key ("44D3" is 000044D3), as tags 246 and 251 store them
u32 hexKey(const std::string& s) { return u32(std::strtoul(s.c_str(), nullptr, 16)); }

struct RawTag {
    u16 code;
    std::span<const u8> data;
};

// RECORDHEADER: u16 code << 6 | length, a u32 length after it when the short one is 0x3F
std::vector<RawTag> readTags(std::span<const u8> data) {
    std::vector<RawTag> out;
    size_t pos = 0;
    while (pos + 2 <= data.size()) {
        const u16 h = Gear::readU16(data.data() + pos);
        pos += 2;
        const u16 code = h >> 6;
        size_t length = h & 0x3F;
        if (length == 0x3F) {
            if (pos + 4 > data.size()) throw Gear::LoadError("fire: tag header past the end");
            length = Gear::readU32(data.data() + pos);
            pos += 4;
        }

        if (pos + length > data.size()) throw Gear::LoadError(Gear::format("fire: tag %u past the end", code));
        out.push_back({code, data.subspan(pos, length)});
        pos += length;
        if (code == 0) break;
    }

    return out;
}

}  // namespace

u32 FontDef::keyFor(const std::string& language) const {
    for (const auto& [name, key] : languages)
        if (name == language) return key;
    return defaultKey;
}

// The first frame with the label, ASCII letters in either case (FIRe's 0xAE64E0 walks the frame
// tags; 0xB31F00 compares through the table at 0xD08FA8, which lowers A-Z only)
std::optional<u32> SpriteDef::labelFrame(const std::string& name) const {
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    for (const auto& [label, frame] : labels)
        if (label.size() == name.size() &&
            std::equal(label.begin(), label.end(), name.begin(), [&](char a, char b) { return lower(a) == lower(b); }))
            return frame;

    return std::nullopt;
}

Movie::Movie(std::vector<u8> swf) : swf_(std::move(swf)) {
    const std::span<const u8> d(swf_);
    const bool uef = d.size() >= 8 && d[0] == 'U' && d[1] == 'E' && d[2] == 'F';
    const bool fws = d.size() >= 8 && d[0] == 'F' && d[1] == 'W' && d[2] == 'S';

    if (!uef && !fws) throw Gear::LoadError("fire: not a FIRe movie (no UEF)");
    version_ = d[3];
    TagReader r(d, 8);
    {
        BitReader bits(d, 8);
        stage_ = readRect(bits);
        r.seek(bits.bytePos());
    }

    frameRate88_ = r.u16_();
    root_.frameCount = r.u16_();
    readTimeline(d.subspan(r.pos()), root_);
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
void Movie::readTimeline(std::span<const u8> tags, SpriteDef& sprite) {
    sprite.frames.assign(1, {});

    for (const RawTag& t : readTags(tags)) {
        tagCount_++;
        auto define = [&](u16 id, CharacterType type, u32 index) { characters_[id] = {type, index}; };
        switch (t.code) {
            case 0:  // End
                break;
            case 1:  // ShowFrame
                sprite.frames.emplace_back();
                break;
            case 2:
            case 22:
            case 32:
            case 83: {
                Shape s = parseShape(t.code, t.data);
                define(s.id, CharacterType::Shape, u32(shapes_.size()));
                shapes_.push_back(std::move(s));
                break;
            }
            case 46:
            case 84: {
                MorphShape m = t.code == 46 ? parseMorphShape(t.code, t.data) : MorphShape{TagReader(t.data).u16_()};
                define(m.id, CharacterType::MorphShape, u32(morphShapes_.size()));
                morphShapes_.push_back(std::move(m));
                break;
            }
            case 37: {
                EditTextDef e = parseEditText(t.data);
                define(e.id, CharacterType::EditText, u32(editTexts_.size()));
                editTexts_.push_back(std::move(e));
                break;
            }
            case 39: {  // DefineSprite: u16 id, u16 frame count, its own tags
                TagReader tr(t.data);
                SpriteDef s;
                s.id = tr.u16_();
                s.frameCount = tr.u16_();
                readTimeline(t.data.subspan(4), s);
                define(s.id, CharacterType::Sprite, u32(sprites_.size()));
                sprites_.push_back(std::move(s));

                break;
            }
            case 246: {  // FIRe's bitmap: u16 id, u16 width, u16 height, the .tex key in hex, u16 0
                TagReader tr(t.data);
                BitmapDef b;
                b.id = tr.u16_();
                b.width = tr.u16_();
                b.height = tr.u16_();
                b.textureKey = hexKey(tr.cstr());
                define(b.id, CharacterType::Bitmap, u32(bitmaps_.size()));
                bitmaps_.push_back(b);

                break;
            }
            case 249:  // 0xAE71B0: a u32 kept at the root's +0x404
                tag249_ = TagReader(t.data).u32_();
                break;
            case 250: {  // FIRe's gradient: u16 id, flags, count, 3 bytes, the stops (ratio, RGB[A])
                TagReader tr(t.data);
                GradientDef g;
                g.id = tr.u16_();
                g.flags = tr.u8_();
                const u8 count = tr.u8_();
                tr.skip(3);
                for (u32 i = 0; i < count && i < 16; i++) {
                    GradientRecord rec;
                    rec.ratio = tr.u8_();
                    rec.color = (g.flags & 0x10) ? tr.rgba() : tr.rgb();
                    g.stops.push_back(rec);
                }

                define(g.id, CharacterType::Gradient, u32(gradients_.size()));
                gradients_.push_back(std::move(g));
                break;
            }
            case 251: {  // FIRe's font: u16 id, the default .ffd key, the name, 2 bits, the languages
                TagReader tr(t.data);
                FontDef f;
                f.id = tr.u16_();
                f.defaultKey = hexKey(tr.cstr());
                f.name = tr.cstr();
                const u8 bits = tr.u8_();  // 0xAE6DB0 reads bit 7 then bit 6 [I: bold, italic]
                f.bold = bits & 0x80;
                f.italic = bits & 0x40;
                const u16 n = tr.u16_();
                for (u32 i = 0; i < n; i++) {
                    std::string lang = tr.cstr();
                    f.languages.push_back({std::move(lang), hexKey(tr.cstr())});
                }

                define(f.id, CharacterType::Font, u32(fonts_.size()));
                fonts_.push_back(std::move(f));
                break;
            }
            case 56: {  // ExportAssets
                TagReader tr(t.data);
                const u16 n = tr.u16_();
                for (u32 i = 0; i < n; i++) {
                    const u16 id = tr.u16_();
                    exports_[tr.cstr()] = id;
                }

                break;
            }
            case 59: {  // DoInitAction: u16 sprite id, the code (0xAE4670)
                const u16 spriteId = TagReader(t.data).u16_();
                initActions_.push_back({spriteId, t.data.subspan(2)});
                sprite.frames.back().push_back(DoInitAction{spriteId, t.data.subspan(2)});
                break;
            }
            case 9:  // SetBackgroundColor (0xADF860)
                background_ = TagReader(t.data).rgb();
                break;
            case 26:
            case 70:
                sprite.frames.back().push_back(parsePlaceObject(t.code, t.data));
                break;
            case 28:  // RemoveObject2: u16 depth
                sprite.frames.back().push_back(RemoveObject{TagReader(t.data).u16_()});

                break;
            case 12:
                sprite.frames.back().push_back(DoAction{t.data});
                break;
            case 43: {
                const std::string label = TagReader(t.data).cstr();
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
    auto it = characters_.find(id);
    if (it == characters_.end()) return std::nullopt;
    return it->second.type;
}

#define FIRE_CHARACTER(Fn, Type, Vec, Ret)                                                                             \
    const Ret* Movie::Fn(u16 id) const {                                                                               \
        auto it = characters_.find(id);                                                                                \
        if (it == characters_.end() || it->second.type != CharacterType::Type) return nullptr;                         \
        return &Vec[it->second.index];                                                                                 \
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
    auto it = exports_.find(name);
    if (it == exports_.end()) return std::nullopt;
    return it->second;
}

std::string Movie::exportName(u16 id) const {
    for (const auto& [name, i] : exports_)
        if (i == id) return name;
    return "";
}

bool setElementProperty(MovieClip& root, const std::string& path, const std::string& property,
                        const std::string& value) {
    DisplayObject* obj = root.find(path);
    if (!obj) return false;
    const f64 v = std::strtod(value.c_str(), nullptr);
    Matrix m = obj->matrix();
    if (property == "x" || property == "y") {
        (property == "x" ? m.tx : m.ty) = toTwips(v);
        obj->setMatrix(m);
        obj->markScripted();
        return true;
    }

    if (property == "xscale") {
        ActionScript::setScaleX(*obj, v);  // the scripts' own property setters (0xAFDAE0 -> 0xAED0A0)
        return true;
    }

    if (property == "yscale") {
        ActionScript::setScaleY(*obj, v);
        return true;
    }

    if (property == "rotation") {
        ActionScript::setRotation(*obj, v);
        return true;
    }

    if (property == "visible") {
        obj->setVisible(v != 0);
        return true;
    }

    if (property == "alpha") {
        ColorTransform c = obj->colorTransform();
        c.mult[3] = i32(std::lround(v * 256.0 / 100.0));
        obj->setColorTransform(c);
        obj->markAlphaScripted();

        return true;
    }

    if (obj->kind() == DisplayObject::Kind::TextField) {
        TextField* field = static_cast<TextField*>(obj);
        if (property == "text") {
            field->setHtmlText(value);
            return true;
        }

        // the script properties hud.common.TextW's alignment sets (stage 3 runs them)
        if (property == "autosize") {
            const TextField::AutoSize a = value == "left" || value == "true" ? TextField::kLeft
                                          : value == "center"                ? TextField::kCenter
                                          : value == "right"                 ? TextField::kRight
                                                                             : TextField::kNone;

            field->setAutoSize(a);
            return true;
        }

        if (property == "wordwrap") {
            field->setWordWrap(v != 0);
            return true;
        }

        if (property == "multiline") {
            field->setMultiline(v != 0);
            return true;
        }
    }

    if (obj->kind() != DisplayObject::Kind::MovieClip) return false;
    MovieClip* clip = static_cast<MovieClip*>(obj);
    if (property == "frame") {
        clip->gotoFrame(u32(std::max(1.0, v)) - 1);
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
        size_t end = settings.find(';', start);
        if (end == std::string::npos) end = settings.size();
        const std::string item = settings.substr(start, end - start);
        start = end + 1;
        const size_t colon = item.find(':');
        if (colon == std::string::npos) continue;
        std::string path = item.substr(0, colon);
        while (!path.empty() && path.front() == ' ') path.erase(path.begin());
        size_t p = colon + 1;
        while (p < item.size()) {
            size_t comma = item.find(',', p);
            if (comma == std::string::npos) comma = item.size();
            const std::string kv = item.substr(p, comma - p);
            p = comma + 1;
            const size_t eq = kv.find('=');
            const std::string prop = kv.substr(0, eq), value = eq == std::string::npos ? "" : kv.substr(eq + 1);
            if (!setElementProperty(root, path, prop, value))
                Gear::logCoded("FIRe", Gear::Severity::Warning, 9004, "can't set %s of '%s' to '%s'", prop.c_str(),
                               path.c_str(), value.c_str());
        }
    }
}

}  // namespace LyN::FIRe
