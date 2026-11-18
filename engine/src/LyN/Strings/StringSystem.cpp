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

// The STR text store, its font data and its natives. In order: the file-local constants, the numbered text store
// (System: display, tick, erase, insert, material and reset), the font data (parseFontData, materialSources: one
// glyph source per submaterial of a .mat), then the AI table's STR_* natives and the scripts' stack wrappers
// (scrRegister, the exe's 0x657520 table).
// Was: StringSystem.cpp (the store), FontData.cpp (the font data), StringNatives.cpp (the natives).
// Specified by docs/formats/fire.md (the STR text module) and the addresses cited below.

namespace LyN::Strings {

namespace {

// The numbered store's limits (0x517590): the first slot not in use is taken, the store grows by a block of
// slots up to the most it holds; the string length is a 16-bit field (0xFFFF characters at most).
constexpr size_t kSlotBlockSize = 32;
constexpr size_t kMaxSlots = 1024;
constexpr size_t kTextLengthLimit = 65536;

// The insertion positions of 0x517690: below 0 appends, from 20000 on a character offset (position - 20000),
// from 10001 on the marker /M<n>/ (n = position - 10000), else a visible character.
constexpr i32 kAbsolutePositionBase = 20000;
constexpr i32 kMarkerPositionFirst = 10001;
constexpr i32 kMarkerPositionBase = 10000;

// The font data (FOD_ resource, 0x54EFF0): the marker and version words, the glyph record (the u16 code and
// four f32 UVs: 2 + 4 * 4 bytes) and the last code the PC's 256 slots take.
constexpr u16 kFontDataMarker = 0xC0DE;
constexpr u16 kFontDataVersion = 1;
constexpr size_t kGlyphRecordSize = 18;
constexpr u16 kLastGlyphCode = 255;

// The TEX header (0x54E730): the u16 image dimensions follow the first 6 bytes; the reference whose role is
// 16 is the font data (TEX's FOD callback, 0x54E8E0 -> 0x54EFF0).
constexpr size_t kTextureHeaderSkip = 6;
constexpr u32 kTextureFontRole = 16;

// The text of a number for STR_InsInt, STR_InsHexa and STR_InsFloat: the narrow formats' buffer, and the
// capacity of 0x675D70's wide-character buffer (64 characters, vswprintf_s).
constexpr size_t kNumberBufferSize = 256;
constexpr int kFloatTextCapacity = 64;

// The scripts' STR natives, by native word (the AI table's names; the exe's addresses are cited at each one).
constexpr u32 kNativeStrDisplayW = 0x17CC0000;          // STR_Display_W
constexpr u32 kNativeStrDisplayViewportW = 0x17CE0000;  // STR_DisplayViewport_W
constexpr u32 kNativeStrDel = 0x17C30000;               // STR_Del
constexpr u32 kNativeStrInsTextW = 0x17CF0000;          // STR_InsText_W
constexpr u32 kNativeStrInsInt = 0x17BA0000;            // STR_InsInt
constexpr u32 kNativeStrInsHexa = 0x17BB0000;           // STR_InsHexa
constexpr u32 kNativeStrInsFloat = 0x17BC0000;          // STR_InsFloat
constexpr u32 kNativeStrStringGetW = 0x17D00000;        // STR_StringGet_W
constexpr u32 kNativeStrSet3D = 0x17C00000;             // STR_Set3D
constexpr u32 kNativeStrSetOrder = 0x17C50000;          // STR_SetOrder
constexpr u32 kNativeStrMaterialSet = 0x17AC0000;       // STR_MaterialSet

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
        if (entries_.size() >= kMaxSlots) return -1;
        for (size_t i = 0; i < kSlotBlockSize; ++i) entries_.emplace_back();
    }

    if (text.size() >= kTextLengthLimit) return -1;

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

    if (position >= kAbsolutePositionBase) {
        const size_t offset = size_t(position - kAbsolutePositionBase);
        return offset < text.size() + 1 ? std::optional<size_t>(offset) : std::nullopt;
    }

    if (position >= kMarkerPositionFirst) {
        // 0x517DC0: seek a /M<n>/ or /m<n>/ tag, returning just after it.
        const u32 marker = u32(position - kMarkerPositionBase);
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
    if (!offset || item.text.size() + source.size() >= kTextLengthLimit) return false;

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
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU16() != kFontDataMarker || reader.readU16() != kFontDataVersion)
        throw Gear::LoadError("FOD: unsupported marker or version");

    GlyphSource result;
    result.scaleX = reader.readF32();
    result.scaleY = reader.readF32();
    if (reader.remaining() % kGlyphRecordSize) throw Gear::LoadError("FOD: incomplete glyph record");

    while (reader.remaining()) {
        const u16 code = reader.readU16();
        if (code > kLastGlyphCode) throw Gear::LoadError("FOD: glyph outside the PC's 256 slots");

        for (f32& uv : result.uv[code]) uv = reader.readF32();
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

        auto textureBytes = library.read(textureKey);
        if (!textureBytes) continue;

        const LyN::Resource::Resource texture(std::move(*textureBytes));

        // 0x54E730 reads these u16 image dimensions from the TEX header for
        // both versions 16 and 19 shipped by FONTS.mat's four source pages.
        LyN::Resource::Reader textureReader(texture.data());
        textureReader.skip(kTextureHeaderSkip);
        const u16 width = textureReader.readU16();
        const u16 height = textureReader.readU16();
        for (const LyN::Resource::Ref& ref : texture.refs()) {
            if (ref.role != kTextureFontRole) continue;  // TEX's FOD callback (0x54E8E0 -> 0x54EFF0)

            auto fontBytes = library.read(ref.key);
            if (!fontBytes) break;

            GlyphSource source = parseFontData(LyN::Resource::Resource(std::move(*fontBytes)));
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

void scrRegister(LyN::Script::Registry& registry) {
    // STR_Display_W / STR_DisplayViewport_W (0x6759B0 / 0x675880 -> 0x517C30): text, vector and
    // option, the latter with a fourth viewport byte; both pass the option as 0x517C30's param_5
    // and only the latter supplies param_8
    for (const u32 word : {kNativeStrDisplayW, kNativeStrDisplayViewportW}) {
        registry.add(word, [word](LyN::Script::Evaluator& evaluator) {
            if (!evaluator.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");

            const u32 viewport = word == kNativeStrDisplayViewportW ? evaluator.popWord() : 0;
            const u32 option = evaluator.popWord();
            const auto position = evaluator.popVector();
            const std::u16string value = evaluator.popWideString();

            evaluator.pushWord(u32(system().display(value, position, viewport, option)));
            return LyN::Script::NativeResult{};
        });
    }

    registry.add(kNativeStrDel, [](LyN::Script::Evaluator& evaluator) {  // 0x675110 -> 0x517540: STR_Del
        if (!evaluator.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");

        system().erase(i32(evaluator.popWord()));
        return LyN::Script::NativeResult{};
    });

    // STR_InsText_W (0x6764D0 -> 0x517690), STR_InsInt (0x6761F0), STR_InsHexa (0x6760F0),
    // STR_InsFloat (0x675D70): the text or number, its position and the slot
    for (const u32 word : {kNativeStrInsTextW, kNativeStrInsInt, kNativeStrInsHexa, kNativeStrInsFloat}) {
        registry.add(word, [word](LyN::Script::Evaluator& evaluator) {
            if (!evaluator.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");

            std::u16string value;
            if (word == kNativeStrInsTextW) {
                value = evaluator.popWideString();
            } else {
                const i32 number = i32(evaluator.popWord());
                char buffer[kNumberBufferSize] = {};
                if (word == kNativeStrInsInt) {
                    std::snprintf(buffer, sizeof(buffer), "%d", number);
                } else if (word == kNativeStrInsHexa) {
                    std::snprintf(buffer, sizeof(buffer), "%X", u32(number));
                } else {
                    // 0x675D70: "%f" for precision -1 (0x675C60 sign-extends it to 64 bits), else
                    // "%.<precision>f" (0x45DC80's L"%%.%df"), formatted into 64 wide characters
                    // by vswprintf_s. [I] A text that doesn't fit, or a precision below -1, fails
                    // vswprintf_s; its handler's result isn't traced and the engine inserts
                    // nothing then.
                    const i32 precision = number;
                    const f32 scalar = evaluator.popFloat();
                    int written = -1;

                    if (precision == -1)
                        written = std::snprintf(buffer, sizeof(buffer), "%f", double(scalar));
                    else if (precision >= 0)
                        written = std::snprintf(buffer, sizeof(buffer), "%.*f", precision, double(scalar));

                    if (written < 0 || written >= kFloatTextCapacity) buffer[0] = 0;
                }

                for (const char* character = buffer; *character; ++character) value.push_back(char16_t(u8(*character)));
            }

            const i32 position = i32(evaluator.popWord());
            const i32 index = i32(evaluator.popWord());
            system().insert(index, position, value);
            return LyN::Script::NativeResult{};
        });
    }

    // 0x676C40 -> 0x517650: STR_StringGet_W
    registry.add(kNativeStrStringGetW, [](LyN::Script::Evaluator& evaluator) {
        if (!evaluator.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");

        const i32 index = i32(evaluator.popWord());
        if (!system().string(index)) return LyN::Script::NativeResult::stop("SCR STR string handle is invalid");

        evaluator.pushWord(evaluator.textPointer(index));  // a pointer into the slot's text

        return LyN::Script::NativeResult{};
    });

    // 0x6767A0: STR_Set3D(slot, object, option)
    registry.add(kNativeStrSet3D, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR STR has no world host");

        const u8 option = u8(evaluator.popWord());
        const u32 object = evaluator.popWord();
        const i32 index = i32(evaluator.popWord());
        LyN::Objects::GameObject* target = object ? environment->object(object) : nullptr;

        system().set3D(index, target ? target->debugSerialGet() : 0, option);
        return LyN::Script::NativeResult{};
    });

    // 0x676930: STR_SetOrder(slot, order)
    registry.add(kNativeStrSetOrder, [](LyN::Script::Evaluator& evaluator) {
        if (!evaluator.environment()) return LyN::Script::NativeResult::stop("SCR STR has no world host");

        const u8 order = u8(evaluator.popWord());
        system().setOrder(i32(evaluator.popWord()), order);
        return LyN::Script::NativeResult{};
    });

    // 0x6766C0 -> 0x517890: STR_MaterialSet
    registry.add(kNativeStrMaterialSet, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR STR material has no world host");

        // VIS_MaterialGet's token for the visual's .mat (0x7DB960 returns the pointer)
        const auto visual = environment->materialVisual(evaluator.popWord());
        LyN::Objects::Modifier* selected = visual ? environment->modifier(*visual) : nullptr;
        MAT* material = selected ? LyN::K3D::VIS_MaterialGet(selected->handle()) : nullptr;

        if (!material) return LyN::Script::NativeResult::stop("SCR STR material is unresolved");

        const auto& submaterials = *reinterpret_cast<const std::vector<u32>*>(material);
        evaluator.pushWord(
            u32(system().selectMaterial(material, materialSources(environment->world().library(), submaterials))));
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::Strings
