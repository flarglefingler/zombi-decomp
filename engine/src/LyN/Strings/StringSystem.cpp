#include "Strings/StringSystem.h"

#include <algorithm>
#include <bit>
#include <utility>
#include <cstdio>
#include <string>
#include <vector>

#include "K3D/Material.h"
#include "K3D/Visual/VisualModifier.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"
#include "Script/Registry.h"
#include "Script/Evaluator.h"
#include "World/WorldNatives.h"
#include "World/Objects.h"

// StringSystem (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   StringSystem.cpp                  (no class of its own)
//   FontData.cpp                      (no class of its own)
//   StringNatives.cpp                 (no class of its own)

namespace LyN::Strings {

namespace {

// 0x517BC0 reads the decimal prefix of a /M.../ or /m.../ marker.
u32 markerNumber(std::u16string_view text, size_t from) {
    u32 value = 0;
    for (size_t i = from; i < text.size() && text[i] != u'/'; ++i) {
        if (text[i] < u'0' || text[i] > u'9') break;
        value = value * 10 + u32(text[i] - u'0');
    }

    return value;
}

}  // namespace

System& system() {
    static System instance;  // 0xD94DA0 is one process-wide STR store.
    return instance;
}

const Entry* System::entry(i32 index) const {
    return index >= 0 && size_t(index) < entries_.size() && entries_[index].displayed ? &entries_[index] : nullptr;
}

i32 System::display(std::u16string_view text, std::array<f32, 3> position, u32 viewport, u32 option) {
    // 0x517C30 -> 0x517590 uses the first slot not in use (an expired one is free), then grows in
    // blocks of 32 through at most 1024 slots. The 0xFFFF string capacity is a 16-bit field.
    size_t index = 0;
    while (index < entries_.size() && entries_[index].displayed) ++index;
    if (index == entries_.size()) {
        if (entries_.size() >= 1024) return -1;
        for (size_t i = 0; i < 32; ++i) entries_.emplace_back();
    }

    if (text.size() >= 65536) return -1;
    Entry& item = entries_[index];
    item = {};
    item.text = text;
    item.position = position;
    item.viewport = viewport;
    item.option = option;
    item.time = std::bit_cast<f32>(option);  // +0x18
    item.displayed = true;

    return i32(index);
}

void System::tick(f32 dt) {
    // 0x4AAF70
    if (!(0.0f < dt)) return;
    for (Entry& item : entries_) {
        item.expiring = false;
        if (!item.displayed || item.time < 0.0f) continue;
        item.time -= dt;
        if (item.time < 0.0f) {
            item.displayed = false;
            item.expiring = true;
        }
    }
}

void System::erase(i32 index) {
    // 0x517540 clears the slot's flags and releases its UTF-16 span.
    if (index >= 0 && size_t(index) < entries_.size()) entries_[index] = {};
}

std::optional<size_t> System::insertionOffset(std::u16string_view text, i32 position) {
    if (position < 0) return text.size();  // 0x517690: negative means append.
    if (position >= 20000) {
        const size_t offset = size_t(position - 20000);
        return offset < text.size() + 1 ? std::optional<size_t>(offset) : std::nullopt;
    }

    if (position >= 10001) {
        // 0x517DC0: seek a /M<n>/ or /m<n>/ tag, returning just after it.
        const u32 marker = u32(position - 10000);
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] != u'/' || i + 2 >= text.size() || (text[i + 1] != u'M' && text[i + 1] != u'm')) continue;
            const size_t end = text.find(u'/', i + 2);
            if (end == std::u16string_view::npos) return std::nullopt;
            if (markerNumber(text, i + 2) == marker) return end + 1;
            i = end;
        }

        return std::nullopt;
    }

    // 0x517AC0: count visible characters, skipping /.../ markup. A /&.../
    // character escape counts as one visible character at its closing slash.
    i32 visible = 0;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == 0) return i;
        if (text[i] == u'/') {
            const bool glyph = i + 1 < text.size() && text[i + 1] == u'&';
            const size_t end = text.find(u'/', i + 1);
            if (end == std::u16string_view::npos) return text.size();
            if (glyph) {
                if (visible == position) return end + 1;
                ++visible;
            }

            i = end + 1;
        } else {
            if (visible == position) return i;
            ++visible;
            ++i;
        }
    }

    return text.size();
}

bool System::insert(i32 index, i32 position, std::u16string_view source) {
    if (!entry(index)) return false;
    Entry& item = entries_[index];
    const auto offset = insertionOffset(item.text, position);
    if (!offset || item.text.size() + source.size() >= 65536) return false;

    // STR_StringGet_W can supply a pointer into the same store; copy before mutation.
    item.text.insert(*offset, std::u16string(source));
    return true;
}

std::optional<std::u16string_view> System::string(i32 index) const {
    const Entry* item = entry(index);
    return item ? std::optional<std::u16string_view>(item->text) : std::nullopt;
}

bool System::set3D(i32 index, u32 objectSerial, u8 option) {
    if (!entry(index)) return false;
    Entry& item = entries_[index];
    item.threeD = true;
    item.objectSerial = objectSerial;
    item.threeDOption = option;

    return true;
}

bool System::setOrder(i32 index, u8 order) {
    if (!entry(index)) return false;
    entries_[index].order = order;
    return true;
}

void System::reset() {
    for (Entry& item : entries_) item = {};
    material_ = nullptr;
    sources_.clear();
}

i32 System::selectMaterial(const void* material, std::vector<std::optional<GlyphSource>> sources) {
    if (material_ == material) return 0;
    reset();
    material_ = material;
    sources_ = std::move(sources);

    return i32(std::count_if(sources_.begin(), sources_.end(), [](const auto& source) { return source.has_value(); }));
}

GlyphSource parseFontData(const LyN::Resource::Resource& resource) {
    resource.expectTag("FOD_");
    LyN::Resource::Reader r(resource.data());
    if (r.readU16() != 0xC0DE || r.readU16() != 1) throw Gear::LoadError("FOD: unsupported marker or version");
    GlyphSource result;
    result.scaleX = r.readF32();
    result.scaleY = r.readF32();
    if (r.remaining() % 18) throw Gear::LoadError("FOD: incomplete glyph record");
    while (r.remaining()) {
        const u16 code = r.readU16();
        if (code > 255) throw Gear::LoadError("FOD: glyph outside the PC's 256 slots");
        for (f32& uv : result.uv[code]) uv = r.readF32();
    }

    return result;
}

std::vector<std::optional<GlyphSource>> materialSources(const LyN::BigFile::Library& library,
                                                        std::span<const u32> submaterials) {
    std::vector<std::optional<GlyphSource>> sources(submaterials.size());
    for (size_t i = 0; i < submaterials.size(); ++i) {
        auto mtaBytes = library.read(submaterials[i]);
        if (!mtaBytes) continue;
        const LyN::Resource::Resource mta(std::move(*mtaBytes));
        const LyN::K3D::Material layerList = LyN::K3D::parseMaterial(mta);
        if (layerList.layers.empty() || !layerList.layers[0].isClass("SimpleSprite")) continue;

        // 0x518C40 selects the first layer (K3D_material_SimpleSprite, read by 0x4D7FA0) and calls its
        // texture getter, then reads that texture's +0x64 font pointer and +0x44/+0x46 dimensions.
        const u32 textureKey = layerList.layers[0].textureSlots[0];
        if (!textureKey) continue;
        auto texBytes = library.read(textureKey);
        if (!texBytes) continue;
        const LyN::Resource::Resource tex(std::move(*texBytes));

        // 0x54E730 reads these u16 image dimensions from the TEX header for
        // both versions 16 and 19 shipped by FONTS.mat's four source pages.
        LyN::Resource::Reader textureReader(tex.data());
        textureReader.skip(6);
        const u16 width = textureReader.readU16();
        const u16 height = textureReader.readU16();
        for (const LyN::Resource::Ref& ref : tex.refs()) {
            if (ref.role != 16) continue;  // TEX's FOD callback (0x54E8E0 -> 0x54EFF0)
            auto fodBytes = library.read(ref.key);
            if (!fodBytes) break;
            GlyphSource source = parseFontData(LyN::Resource::Resource(std::move(*fodBytes)));
            source.width = width;
            source.height = height;
            source.textureKey = textureKey;
            layerList.layers[0].diffuseMultiplier(source.colorMul);
            sources[i] = std::move(source);

            break;
        }
    }

    return sources;
}

i64 STR_DisplayViewport_W(const char16_t* text, const Gear::Vec3* position, i64 option, i64 viewport) {
    // 0x6758F0 -> 0x517C30(-1, text, position, -1, option, 0, -1, viewport): a numbered entry, its time
    // the option's float; −1 without a text
    if (!text || !position) return -1;
    return system().display(text, {position->x, position->y, position->z}, u32(viewport), u32(option));
}

void STR_InsText_W(i64 index, i64 position, const char16_t* text) {
    // 0x6764D0 -> 0x517690
    if (!text) return;
    system().insert(i32(index), i32(position), text);
}

void STR_MaterialSet(MAT* material) {
    LyN::World::Objects* world = LyN::World::nativesWorld();
    if (!world || !material) return;

    // VIS_MaterialGet returns the PC .mat's loaded submaterial list, as it
    // does for the scripts' STR_MaterialSet (0x7DB960 -> 0x517890).
    const auto& submaterials = *reinterpret_cast<const std::vector<u32>*>(material);
    system().selectMaterial(material, materialSources(world->library(), submaterials));
}

void scrRegister(LyN::Script::Registry& r) {
    // STR_Display_W / STR_DisplayViewport_W (0x6759B0 / 0x675880 -> 0x517C30): text, vector and
    // option, the latter with a fourth viewport byte; both pass the option as 0x517C30's param_5
    // and only the latter supplies param_8
    for (const u32 word : {0x17CC0000u, 0x17CE0000u}) {
        r.add(word, [word](LyN::Script::Evaluator& e) {
            if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
            const u32 viewport = word == 0x17CE0000u ? e.popWord() : 0;
            const u32 option = e.popWord();
            const auto position = e.popVector();
            const std::u16string value = e.popWideString();

            e.pushWord(u32(system().display(value, position, viewport, option)));
            return LyN::Script::NativeResult{};
        });
    }

    r.add(0x17C30000, [](LyN::Script::Evaluator& e) {  // 0x675110 -> 0x517540: STR_Del
        if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        system().erase(i32(e.popWord()));
        return LyN::Script::NativeResult{};
    });

    // STR_InsText_W (0x6764D0 -> 0x517690), STR_InsInt (0x6761F0), STR_InsHexa (0x6760F0),
    // STR_InsFloat (0x675D70): the text or number, its position and the slot
    for (const u32 word : {0x17CF0000u, 0x17BA0000u, 0x17BB0000u, 0x17BC0000u}) {
        r.add(word, [word](LyN::Script::Evaluator& e) {
            if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
            std::u16string value;
            if (word == 0x17CF0000u)
                value = e.popWideString();
            else {
                const i32 number = i32(e.popWord());
                char buffer[256] = {};
                if (word == 0x17BA0000u)
                    std::snprintf(buffer, sizeof(buffer), "%d", number);
                else if (word == 0x17BB0000u)
                    std::snprintf(buffer, sizeof(buffer), "%X", u32(number));
                else {
                    // 0x675D70: "%f" for precision -1 (0x675C60 sign-extends it to 64 bits), else
                    // "%.<precision>f" (0x45DC80's L"%%.%df"), formatted into 64 wide characters
                    // by vswprintf_s. [I] A text that doesn't fit, or a precision below -1, fails
                    // vswprintf_s; its handler's result isn't traced and the engine inserts
                    // nothing then.
                    const i32 precision = number;
                    const f32 scalar = e.popFloat();
                    int written = -1;

                    if (precision == -1)
                        written = std::snprintf(buffer, sizeof(buffer), "%f", double(scalar));
                    else if (precision >= 0)
                        written = std::snprintf(buffer, sizeof(buffer), "%.*f", precision, double(scalar));
                    if (written < 0 || written >= 64) buffer[0] = 0;
                }

                for (const char* c = buffer; *c; ++c) value.push_back(char16_t(u8(*c)));
            }

            const i32 position = i32(e.popWord());
            const i32 index = i32(e.popWord());
            system().insert(index, position, value);
            return LyN::Script::NativeResult{};
        });
    }

    r.add(0x17D00000, [](LyN::Script::Evaluator& e) {  // 0x676C40 -> 0x517650: STR_StringGet_W
        if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        const i32 index = i32(e.popWord());
        if (!system().string(index)) return LyN::Script::NativeResult::stop("SCR STR string handle is invalid");
        e.pushWord(e.textPointer(index));  // a pointer into the slot's text

        return LyN::Script::NativeResult{};
    });

    r.add(0x17C00000, [](LyN::Script::Evaluator& e) {  // 0x6767A0: STR_Set3D(slot, object, option)
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        const u8 option = u8(e.popWord());
        const u32 object = e.popWord();
        const i32 index = i32(e.popWord());
        LyN::Objects::GameObject* target = object ? env->object(object) : nullptr;

        system().set3D(index, target ? target->debugSerialGet() : 0, option);
        return LyN::Script::NativeResult{};
    });

    r.add(0x17C50000, [](LyN::Script::Evaluator& e) {  // 0x676930: STR_SetOrder(slot, order)
        if (!e.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");
        const u8 order = u8(e.popWord());
        system().setOrder(i32(e.popWord()), order);
        return LyN::Script::NativeResult{};
    });

    r.add(0x17AC0000, [](LyN::Script::Evaluator& e) {  // 0x6766C0 -> 0x517890: STR_MaterialSet
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR STR material has no world host");

        // VIS_MaterialGet's token for the visual's .mat (0x7DB960 returns the pointer)
        const auto visual = env->materialVisual(e.popWord());
        LyN::Objects::Modifier* selected = visual ? env->modifier(*visual) : nullptr;
        MAT* mat = selected ? LyN::K3D::VIS_MaterialGet(selected->handle()) : nullptr;

        if (!mat) return LyN::Script::NativeResult::stop("SCR STR material is unresolved");
        const auto& submaterials = *reinterpret_cast<const std::vector<u32>*>(mat);
        e.pushWord(u32(system().selectMaterial(mat, materialSources(env->world().library(), submaterials))));
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::Strings
