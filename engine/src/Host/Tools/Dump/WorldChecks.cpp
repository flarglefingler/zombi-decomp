#include "Tools/Dump/WorldChecks.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "Actions/Action.h"
#include "AiNative/ClassRegistrator.h"
#include "CollisionObject/COB.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Gear/Bytes.h"
#include "Gear/Math/Math.h"
#include "K3D/Visual/Visual.h"
#include "Reflection/IdentifiableServices.h"
#include "Reflection/NodeStream.h"
#include "Resource/ResourceContainer.h"
#include "Strings/Layout.h"
#include "Strings/StringSystem.h"
#include "Texts/DialogSDK.h"

// WorldChecks (source): four of zd_dump's self checks, each comparing the engine with a fact traced from the exe.
//   worldNativesCheck  (--check-world-natives)  the DialogSDK's language table and the collision normals' snapping
//   itemSpansCheck     (--check-item-spans)     the sub-spans the shipped actions' items play
//   saveStreamCheck    (--check-save-stream)    the reflection stream's compatibility rules, on synthetic records
//   strTimedCheck      (--check-str-timed)      the STR store's timed entries and the handles it returns
// Specified in docs/open-traces/a-physics-world.md (Round 3), docs/formats/census.md 3; each part keeps its own
// comments, addresses and markers.
// Was: world_natives_check.cpp, item_spans_check.cpp, save_stream_check.cpp, str_timed_check.cpp.

namespace Host::Tools {

namespace {

using reflx::Node;

// ---- shared by the checks: the count of failed expectations of the run ----

int failedExpectations = 0;

// ---- worldNativesCheck: the language table (0x6A1A60) ----

// The values the language check feeds the setters: from -2 up to (not including) 0x24.
constexpr int kFirstLanguageTried = -2;
constexpr int kEndLanguageTried = 0x24;

// The voices' language keeps 0, 2 to 5 and 0x1A; the texts' also 6, 7 and 0xB (0x6A1A60).
constexpr int kVoiceLanguageRangeFirst = 2;
constexpr int kVoiceLanguageRangeLast = 5;
constexpr int kVoiceLanguageExtra = 0x1A;
constexpr int kTextOnlyLanguage6 = 6;
constexpr int kTextOnlyLanguage7 = 7;
constexpr int kTextOnlyLanguageB = 0xB;

// ---- worldNativesCheck: the collision normals (0x7BA650) ----

// The test mesh's triangles: both use the same three points (the third corner is point 2).
constexpr int kTriangleSecondPoint = 1;
constexpr int kTriangleThirdPoint = 2;

// ---- itemSpansCheck ----

// A file name ends in ".act" (four characters)
constexpr size_t kActionExtensionLength = 4;

// ---- saveStreamCheck: the synthetic records ----

// The record classes (their class hashes) and the fields' hashes the fixture registers.
constexpr u32 kRecordClass = 1;
constexpr u32 kElementClass = 2;
constexpr u32 kRecordScalarField = 10;
constexpr u32 kRecordFixedField = 11;
constexpr u32 kRecordVectorField = 12;
constexpr u32 kRecordTextField = 13;
constexpr u32 kElementNumberField = 21;

// The fields' type words, as the saves' descriptors spell them (Rabbids/Save/Records/Records.h: the attribute bit
// 0x00200000 puts a field in the stream, the bits 10-19 are the kind, the low bits the type).
constexpr u32 kScalarU32Type = 0x00200406;    // one u32
constexpr u32 kFixedU32Type = 0x00201006;     // a u32 array of a fixed count
constexpr u32 kClassVectorType = 0x00201420;  // a vector of a nested record class
constexpr u32 kUtf16StringType = 0x00200434;  // a UTF-16 string

// The fixed array's registered count
constexpr u32 kFixedFieldCount = 3;

// The values the fixture writes and expects back
constexpr u32 kScalarValue = 42;                       // the record's scalar field
constexpr u32 kNestedValue = 99;                       // the vector element's number
constexpr u32 kElementConstructedValue = 0xFFFFFFFF;   // what the element's constructor puts in its number

// IdentifiableServices::write / read: the stream's kind, and the attribute mask that selects every field
constexpr u32 kStreamKind = 1;
constexpr u8 kAllFieldsMask = 0xFF;

// [I] The stream's class descriptor word, at +4 of the written bytes: 0x400 (kind: one value) | 0x20 (type: a
// nested class), the field type word of a class field without the saved attribute bit
constexpr size_t kClassDescriptorOffset = 4;
constexpr u32 kClassDescriptorWord = 0x420;

// A fixed array holds integers of four bytes
constexpr u32 kBytesPerInteger = 4;

// ---- strTimedCheck ----

// One frame at 60 fps, and the guard against a count that never ends
constexpr f32 kFrameSeconds = 1.0f / 60.0f;
constexpr int kMaxFramesCounted = 1000;

// "2 s at 60 fps runs out in the 120th or 121st count"
constexpr int kFramesInTwoSecondsFirst = 120;
constexpr int kFramesInTwoSecondsSecond = 121;

// The display's option of the menu pointer: 1e-5 s as the float's bits (0x3727C5AC), which one count spends
constexpr i64 kMenuPointerTimeBits = 0x3727C5AC;

// The layout's viewport, the test font's glyph size, and the frames the negative time is run for
constexpr u32 kViewportWidth = 1280;
constexpr u32 kViewportHeight = 720;
constexpr u32 kTestFontSize = 16;
constexpr int kFramesOfNegativeTime = 600;

void expect(bool condition, const char* description) {
    std::printf("%s  %s\n", condition ? "ok  " : "FAIL", description);
    if (!condition) failedExpectations++;
}

// 0x6A1A60 through the DialogSDK's setters (0x6A1C60 / 0x6A1C90): the voices' language keeps 0, 2, 3,
// 4, 5 and 0x1A, the texts' also 6, 7 and 0xB; any other value, a negative one too, is 0
void languages(const LyN::BigFile::Library& library) {
    LyN::Texts::DialogSdk sdk(library);
    bool table = true;
    for (int language = kFirstLanguageTried; language < kEndLanguageTried; ++language) {
        sdk.languagesSet(language, language);

        const bool voices = language == 0 ||
                            (language >= kVoiceLanguageRangeFirst && language <= kVoiceLanguageRangeLast) ||
                            language == kVoiceLanguageExtra;
        const bool texts = voices || language == kTextOnlyLanguage6 || language == kTextOnlyLanguage7 ||
                           language == kTextOnlyLanguageB;

        if (sdk.audioLanguageGet() != (voices ? language : 0) || sdk.textLanguageGet() != (texts ? language : 0))
            table = false;
    }

    expect(table, "language table: 0, 2-5, 0x1A kept; 6, 7, 0xB kept for the texts only; the rest 0 (0x6A1A60)");
}

// 0x7BA650 snaps a triangle's face normal in place (components under 1e-5 become 0) at its first test:
// until then the mesh reaper's neighbour read (0x6B87A0) sees the file's value, afterwards the snapped one
// (OT-0002); the shipped collision meshes hold 22,597 such components in 662 of 832 meshes (zd_physics
// --cob-census)
void normalSnapping() {
    // one mesh of the right-angled triangle (0,0,0) (1,0,0) (0,1,0), twice in one element
    LyN::K3D::GeometricMesh mesh;
    mesh.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};

    LyN::K3D::Element element;
    LyN::K3D::Triangle triangle{};
    triangle.point[1] = kTriangleSecondPoint;
    triangle.point[2] = kTriangleThirdPoint;
    element.triangles = {triangle, triangle};

    // the first normal has two components under 1e-5, the second one of 2e-5 (which stays)
    element.faceNormals = {{3e-6f, 0.5f, -2e-7f}, {2e-5f, 0.0f, 1.0f}};
    mesh.elements = {element};

    const LyN::CollisionObject::Geometry geometry = LyN::CollisionObject::buildGeometry(mesh);
    const auto& stored = geometry.elements[0].normals;
    expect(stored[0].x == 3e-6f && stored[0].z == -2e-7f, "face normals: the file's value until the first test");

    const Gear::Vec3 snapped = geometry.normalSnapped(0, 0);
    expect(snapped.x == 0.0f && snapped.y == 0.5f && snapped.z == 0.0f,
           "face normals: the first test snaps below 1e-5 to 0");
    expect(stored[0].x == 0.0f && stored[1].x == 2e-5f,
           "face normals: snapped in place, the other triangle's untouched");
    expect(geometry.normalSnapped(0, 1).x == 2e-5f, "face normals: a component of 1e-5 or more stays");
}

// ---- helpers of saveStreamCheck ----

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Node& field(Node& node, u32 hash) {
    const auto found = std::find_if(node.children.begin(), node.children.end(),
                                    [hash](const Node& child) { return child.hash == hash; });
    if (found == node.children.end()) throw std::runtime_error("missing fixture field");

    return *found;
}

// A field's value is the little-endian bytes of one integer
void set(Node& node, u32 value) {
    node.value.resize(kBytesPerInteger);
    for (u32 byteIndex = 0; byteIndex < kBytesPerInteger; ++byteIndex)
        node.value[byteIndex] = u8(value >> (8 * byteIndex));
}

// A fixed array or vector's elements follow each other as little-endian integers
void array(Node& node, std::initializer_list<u32> values) {
    node.value.clear();
    node.elements.clear();
    for (u32 value : values) {
        node.elements.push_back(node.value.size());
        for (u32 byteIndex = 0; byteIndex < kBytesPerInteger; ++byteIndex)
            node.value.push_back(u8(value >> (8 * byteIndex)));
    }
}

// ---- helper of strTimedCheck ----

u32 floatBits(f32 seconds) { return std::bit_cast<u32>(seconds); }

}  // namespace

int worldNativesCheck(const LyN::BigFile::Library& library) {
    languages(library);
    normalSnapping();

    return failedExpectations ? 1 : 0;
}

int itemSpansCheck(const LyN::BigFile::Library& library) {
    // each track list is loaded once; one that doesn't load is remembered as null
    std::map<u32, std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList>> trackLists;
    auto cachedTrackList = [&](u32 key) -> const LyN::EdgeAnimation::AnimationTrackList* {
        if (!key) return nullptr;

        auto cached = trackLists.find(key);
        if (cached == trackLists.end()) {
            std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList> list;
            try {
                if (auto bytes = library.read(key))
                    list = std::make_unique<LyN::EdgeAnimation::AnimationTrackList>(
                        LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes))));
            } catch (const std::exception&) {}

            cached = trackLists.emplace(key, std::move(list)).first;
        }

        return cached->second.get();
    };

    size_t itemCount = 0;
    size_t itemsWithByte = 0;
    size_t subSpanItems = 0;
    size_t wrongSpans = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kActionExtensionLength ||
                entry.name.compare(entry.name.size() - kActionExtensionLength, kActionExtensionLength, ".act") != 0)
                continue;

            auto bytes = library.read(entry.key);
            if (!bytes) continue;

            LyN::Actions::Action action;
            try {
                action = LyN::Actions::Action::load(LyN::Resource::Resource(std::move(*bytes)));
            } catch (const std::exception&) {
                continue;
            }

            for (size_t i = 0; i < action.items.size(); i++) {
                LyN::Actions::Item& item = action.items[i];
                itemCount++;
                item.trl = cachedTrackList(item.trlKey);
                if (item.byte10 != LyN::Actions::Item::kWholeTrackList) itemsWithByte++;

                const LyN::Actions::Item::Range span = item.range();
                const f32 whole = item.trl ? item.trl->duration() : 0.0f;
                if (span.start == 0.0f && span.end == whole) continue;

                subSpanItems++;
                std::printf("item %s #%zu byte %u: span %.4f .. %.4f of %.4f s\n", entry.name.c_str(), i, item.byte10,
                            double(span.start), double(span.end), double(whole));

                // the span is the named signal's time and length
                bool found = false;
                for (const LyN::EdgeAnimation::SignalList& list : item.trl->signalLists()) {
                    if (list.id != LyN::Actions::kSpanSignalList || item.byte10 >= list.signals.size()) continue;

                    const LyN::EdgeAnimation::Signal& signal = list.signals[item.byte10];
                    found = span.start == signal.time && span.end == signal.time + signal.length;
                }

                if (!found) {
                    std::printf("FAIL  that span is not the signal's\n");
                    wrongSpans++;
                }
            }
        }
    }

    std::printf("%zu items, %zu with a byte +0x10 other than 0xFF, %zu playing a sub-span\n", itemCount, itemsWithByte,
                subSpanItems);
    std::printf(
        "%s  exactly one item plays a part of its track list, Interaction_SmashDoor (BackPack_Search_End names a\n"
        "      signal of list 60000 that covers all of its)\n",
        subSpanItems == 1 ? "ok  " : "FAIL");

    return (wrongSpans || subSpanItems != 1) ? 1 : 0;
}

int saveStreamCheck() {
    try {
        // Synthetic records isolate the EXE's compatibility rules without game data.
        // The descriptors are the same scalar/fixed/vector/string kinds as the saves.
        LyN::AiNative::ClassRegistrator classes;
        classes.recordRegister(
            {"element", kElementClass, {{"number", kElementNumberField, kScalarU32Type, 0, 0}}, [](Node& node) {
                 set(field(node, kElementNumberField), kElementConstructedValue);
             }});
        classes.recordRegister({"record",
                                kRecordClass,
                                {
                                    {"scalar", kRecordScalarField, kScalarU32Type, 0, 0},
                                    {"fixed", kRecordFixedField, kFixedU32Type, 0, kFixedFieldCount},
                                    {"vector", kRecordVectorField, kClassVectorType, kElementClass, 0},
                                    {"text", kRecordTextField, kUtf16StringType, 0, 0},
                                },
                                nullptr});

        LyN::Reflection::IdentifiableServices service(classes);
        Node value = service.construct(kRecordClass);
        set(field(value, kRecordScalarField), kScalarValue);
        array(field(value, kRecordFixedField), {1, 2, 3});
        field(value, kRecordVectorField).children.push_back(service.construct(kElementClass));
        set(field(field(value, kRecordVectorField).children[0], kElementNumberField), kNestedValue);

        const auto bytes = service.write(value, kRecordClass, kStreamKind, kAllFieldsMask);
        require(Gear::readU32(bytes.data() + kClassDescriptorOffset) == kClassDescriptorWord, "class descriptor");

        Node stream = LyN::Reflection::streamRead(bytes);
        require(stream.children.front().hash == kRecordTextField && stream.children.back().hash == kRecordScalarField,
                "reverse field registration order");
        require(field(stream, kRecordTextField).value == std::vector<u8>({1, 0, 0, 0, 0, 0}),
                "empty UTF-16 string must include one terminator");

        Node restored = service.construct(kRecordClass);
        service.read(bytes, restored, kAllFieldsMask);
        require(Gear::readU32(field(restored, kRecordScalarField).value.data()) == kScalarValue, "scalar round trip");
        require(
            Gear::readU32(field(field(restored, kRecordVectorField).children[0], kElementNumberField).value.data()) ==
                kNestedValue,
            "nested vector round trip");

        // 0xBB2200: fixed arrays preserve their suffix or skip surplus elements.
        Node partial = stream;
        partial.children = {field(stream, kRecordFixedField)};
        array(partial.children[0], {7});
        service.read(LyN::Reflection::streamWrite(partial), restored, kAllFieldsMask);
        require(field(restored, kRecordFixedField).value == std::vector<u8>({7, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0}),
                "short fixed array must retain its tail");

        array(partial.children[0], {8, 9, 10, 11});
        service.read(LyN::Reflection::streamWrite(partial), restored, kAllFieldsMask);
        require(field(restored, kRecordFixedField).value == std::vector<u8>({8, 0, 0, 0, 9, 0, 0, 0, 10, 0, 0, 0}),
                "long fixed array must ignore surplus values");
        require(Gear::readU32(field(restored, kRecordScalarField).value.data()) == kScalarValue,
                "absent field must survive");

        // 0xBB2570: equal vector length reads existing elements. A length change
        // reconstructs all elements, then reads the fields present in the stream.
        partial.children = {field(stream, kRecordVectorField)};
        partial.children[0].children[0].children.clear();
        service.read(LyN::Reflection::streamWrite(partial), restored, kAllFieldsMask);
        require(
            Gear::readU32(field(field(restored, kRecordVectorField).children[0], kElementNumberField).value.data()) ==
                kNestedValue,
            "same-sized vector must preserve absent members");

        partial.children[0].children.push_back(partial.children[0].children.front());
        service.read(LyN::Reflection::streamWrite(partial), restored, kAllFieldsMask);
        for (auto& element : field(restored, kRecordVectorField).children)
            require(Gear::readU32(field(element, kElementNumberField).value.data()) == kElementConstructedValue,
                    "resized vector must run element constructors");

        auto truncated = bytes;
        truncated.pop_back();
        bool rejected = false;
        try {
            service.read(truncated, restored, kAllFieldsMask);
        } catch (const std::exception&) {
            rejected = true;
        }

        require(rejected, "truncated stream must be rejected");
        std::puts("save stream: descriptors, order, UTF-16, fixed tails, vector constructors, absent fields, "
                  "truncation pass");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "save stream: %s\n", error.what());
        return 1;
    }
}

int strTimedCheck() {
    // The STR store's timed entries (0x517C30 stores the display's option as the entry's time, +0x18;
    // 0x4AAF70 counts it down by each frame's dt and releases the entry one frame late, 0x4AA9A0 drawing
    // it once more) and the handle STR_DisplayViewport_W (0x6758F0) returns
    LyN::Strings::System& store = LyN::Strings::system();
    store.reset();
    const Gear::Vec3 screenMiddle{0.5f, 0.5f, 0.0f};

    // A two second text, drawn while its time lasts and once more in the frame it runs out
    const i64 timedHandle = LyN::Strings::STR_DisplayViewport_W(u"HI", &screenMiddle, i64(floatBits(2.0f)), 0);
    expect(timedHandle == 0, "the first display takes slot 0");

    int frames = 0;
    while (store.entry(i32(timedHandle)) && frames < kMaxFramesCounted) {
        store.tick(kFrameSeconds);
        frames++;
    }

    const LyN::Strings::Entry& slot = store.entries()[size_t(timedHandle)];
    expect(frames == kFramesInTwoSecondsFirst || frames == kFramesInTwoSecondsSecond,
           "2 s at 60 fps runs out in the 120th or 121st count");
    expect(!slot.displayed && slot.expiring, "the entry in its last frame is no longer in use but is drawn once more");

    // It is laid out in that frame, as the render draws it (the menu pointer and the minimap's dots live
    // no longer: a layout of an entry that is not "in use" would draw none of them), and not after
    std::vector<std::optional<LyN::Strings::GlyphSource>> fonts(1);
    fonts[0].emplace();
    fonts[0]->height = kTestFontSize;
    fonts[0]->width = fonts[0]->height;
    fonts[0]->textureKey = 1;
    for (auto& uv : fonts[0]->uv) uv = {0.0f, 0.1f, 0.0f, 0.1f};

    expect(LyN::Strings::layout(slot, fonts, kViewportWidth, kViewportHeight).glyphs.size() == 2,
           "the entry in its last frame is laid out (HI: 2 glyphs)");
    store.tick(kFrameSeconds);
    expect(!slot.displayed && !slot.expiring, "the next count clears it");
    expect(LyN::Strings::layout(slot, fonts, kViewportWidth, kViewportHeight).glyphs.empty(), "and laid out no more");

    // The menu pointer: 1e-5 s, gone after its first count, its slot taken again at once
    const i64 pointerHandle =
        LyN::Strings::STR_DisplayViewport_W(u"/FFFFFFFF/+", &screenMiddle, kMenuPointerTimeBits, 0);
    expect(pointerHandle == 0, "a free slot is taken again");
    store.tick(kFrameSeconds);
    expect(store.entries()[size_t(pointerHandle)].expiring, "1e-5 s is spent by one count");

    const i64 nextHandle = LyN::Strings::STR_DisplayViewport_W(u"/FFFFFFFF/+", &screenMiddle, kMenuPointerTimeBits, 0);
    expect(nextHandle == 0, "an expired entry's slot is free for the next frame's display");

    // A negative time stays; a zero dt counts nothing
    const i64 staysHandle = LyN::Strings::STR_DisplayViewport_W(u"STAY", &screenMiddle, i64(floatBits(-1.0f)), 0);
    for (int i = 0; i < kFramesOfNegativeTime; i++) store.tick(kFrameSeconds);
    expect(store.entry(i32(staysHandle)) != nullptr, "a negative time is never counted down");

    const i64 stillHandle = LyN::Strings::STR_DisplayViewport_W(u"STILL", &screenMiddle, i64(floatBits(0.0f)), 0);
    store.tick(0.0f);
    expect(store.entry(i32(stillHandle)) != nullptr, "a count of 0 s spends nothing");

    // STR_InsText_W puts markup in front of a displayed text, and fails on a number that isn't
    LyN::Strings::STR_InsText_W(stillHandle, 0, u"/jxcyc//S2.0/");
    expect(store.string(i32(stillHandle)) == std::u16string_view(u"/jxcyc//S2.0/STILL"),
           "the text inserted at its start");
    LyN::Strings::STR_InsText_W(-1, 0, u"x");
    expect(LyN::Strings::STR_DisplayViewport_W(nullptr, &screenMiddle, 0, 0) == -1,
           "no text gives -1, which inserts nothing");

    // Exec_DisplayText with an empty text for 2 s (the data's one call)
    const i64 emptyHandle = LyN::Strings::STR_DisplayViewport_W(u"", &screenMiddle, i64(floatBits(2.0f)), 0);
    LyN::Strings::STR_InsText_W(emptyHandle, 0, u"/jxcyc//S2.0/");
    expect(store.string(i32(emptyHandle)) == std::u16string_view(u"/jxcyc//S2.0/"),
           "an empty text takes the markup alone");

    store.reset();
    std::printf("%s\n", failedExpectations ? "FAIL" : "PASS");

    return failedExpectations ? 1 : 0;
}

}  // namespace Host::Tools
