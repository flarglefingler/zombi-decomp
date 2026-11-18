#include "Tools/Dump/WorldChecks.h"


#include <cstdio>
#include <cmath>
#include <map>
#include <memory>
#include <algorithm>
#include <stdexcept>
#include <bit>
#include <optional>
#include <vector>

#include "CollisionObject/COB.h"
#include "K3D/Visual/Visual.h"
#include "Texts/DialogSDK.h"
#include "Actions/Action.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Resource/ResourceContainer.h"
#include "AiNative/ClassRegistrator.h"
#include "Gear/Bytes.h"
#include "Reflection/IdentifiableServices.h"
#include "Reflection/NodeStream.h"
#include "Gear/Math/Math.h"
#include "Strings/StringSystem.h"
#include "Strings/Layout.h"

// WorldChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   world_natives_check.cpp       (no class of its own)
//   item_spans_check.cpp          (no class of its own)
//   save_stream_check.cpp         (no class of its own)
//   str_timed_check.cpp           (no class of its own)

namespace Host::Tools {

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

// 0x6A1A60 through the DialogSDK's setters (0x6A1C60 / 0x6A1C90): the voices' language keeps 0, 2, 3,
// 4, 5 and 0x1A, the texts' also 6, 7 and 0xB; any other value, a negative one too, is 0
void languages(const LyN::BigFile::Library& lib) {
    LyN::Texts::DialogSdk sdk(lib);
    bool table = true;
    for (int language = -2; language < 0x24; ++language) {
        sdk.languagesSet(language, language);
        const bool voices = language == 0 || (language >= 2 && language <= 5) || language == 0x1A;
        const bool texts = voices || language == 6 || language == 7 || language == 0xB;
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
    LyN::K3D::GeometricMesh mesh;
    mesh.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    LyN::K3D::Element element;
    LyN::K3D::Triangle triangle{};
    triangle.point[1] = 1;
    triangle.point[2] = 2;
    element.triangles = {triangle, triangle};
    element.faceNormals = {{3e-6f, 0.5f, -2e-7f}, {2e-5f, 0.0f, 1.0f}};
    mesh.elements = {element};
    const LyN::CollisionObject::Geometry g = LyN::CollisionObject::buildGeometry(mesh);
    const auto& stored = g.elements[0].normals;
    expect(stored[0].x == 3e-6f && stored[0].z == -2e-7f, "face normals: the file's value until the first test");
    const Gear::Vec3 snapped = g.normalSnapped(0, 0);
    expect(snapped.x == 0.0f && snapped.y == 0.5f && snapped.z == 0.0f,
           "face normals: the first test snaps below 1e-5 to 0");
    expect(stored[0].x == 0.0f && stored[1].x == 2e-5f,
           "face normals: snapped in place, the other triangle's untouched");
    expect(g.normalSnapped(0, 1).x == 2e-5f, "face normals: a component of 1e-5 or more stays");
}

}  // namespace

int worldNativesCheck(const LyN::BigFile::Library& lib) {
    languages(lib);
    normalSnapping();
    return failures ? 1 : 0;
}

int itemSpansCheck(const LyN::BigFile::Library& lib) {
    std::map<u32, std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList>> trackLists;
    auto trackList = [&](u32 key) -> const LyN::EdgeAnimation::AnimationTrackList* {
        if (!key) return nullptr;
        auto it = trackLists.find(key);
        if (it == trackLists.end()) {
            std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList> list;
            try {
                if (auto bytes = lib.read(key))
                    list = std::make_unique<LyN::EdgeAnimation::AnimationTrackList>(
                        LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes))));
            } catch (const std::exception&) {}
            it = trackLists.emplace(key, std::move(list)).first;
        }
        return it->second.get();
    };

    size_t items = 0, withByte = 0, sub = 0, failures = 0;
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.compare(entry.name.size() - 4, 4, ".act") != 0) continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) continue;
            LyN::Actions::Action action;
            try {
                action = LyN::Actions::Action::load(LyN::Resource::Resource(std::move(*bytes)));
            } catch (const std::exception&) {
                continue;
            }

            for (size_t i = 0; i < action.items.size(); i++) {
                LyN::Actions::Item& item = action.items[i];
                items++;
                item.trl = trackList(item.trlKey);
                if (item.byte10 != 0xFF) withByte++;
                const LyN::Actions::Item::Range span = item.range();
                const f32 whole = item.trl ? item.trl->duration() : 0.0f;
                if (span.start == 0.0f && span.end == whole) continue;
                sub++;
                std::printf("item %s #%zu byte %u: span %.4f .. %.4f of %.4f s\n", entry.name.c_str(), i, item.byte10,
                            double(span.start), double(span.end), double(whole));

                // the span is the named signal's time and length
                bool found = false;
                for (const LyN::EdgeAnimation::SignalList& list : item.trl->signalLists()) {
                    if (list.id != LyN::Actions::kSpanSignalList || item.byte10 >= list.signals.size()) continue;
                    const LyN::EdgeAnimation::Signal& s = list.signals[item.byte10];
                    found = span.start == s.time && span.end == s.time + s.length;
                }

                if (!found) {
                    std::printf("FAIL  that span is not the signal's\n");
                    failures++;
                }
            }
        }
    }

    std::printf("%zu items, %zu with a byte +0x10 other than 0xFF, %zu playing a sub-span\n", items, withByte, sub);
    std::printf(
        "%s  exactly one item plays a part of its track list, Interaction_SmashDoor (BackPack_Search_End names a\n"
        "      signal of list 60000 that covers all of its)\n",
        sub == 1 ? "ok  " : "FAIL");

    return (failures || sub != 1) ? 1 : 0;
}

namespace {
using reflx::Node;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Node& field(Node& node, u32 hash) {
    const auto found = std::find_if(node.children.begin(), node.children.end(),
                                    [hash](const Node& child) { return child.hash == hash; });
    if (found == node.children.end()) throw std::runtime_error("missing fixture field");
    return *found;
}

void set(Node& node, u32 value) {
    node.value.resize(4);
    for (u32 b = 0; b < 4; ++b) node.value[b] = u8(value >> (8 * b));
}

void array(Node& node, std::initializer_list<u32> values) {
    node.value.clear();
    node.elements.clear();
    for (u32 value : values) {
        node.elements.push_back(node.value.size());
        for (u32 b = 0; b < 4; ++b) node.value.push_back(u8(value >> (8 * b)));
    }
}
}  // namespace

int saveStreamCheck() {
    try {
        // Synthetic records isolate the EXE's compatibility rules without game data.
        // The descriptors are the same scalar/fixed/vector/string kinds as the saves.
        LyN::AiNative::ClassRegistrator classes;
        classes.recordRegister(
            {"element", 2, {{"number", 21, 0x00200406, 0, 0}}, [](Node& node) { set(field(node, 21), 0xFFFFFFFF); }});
        classes.recordRegister({"record",
                                1,
                                {
                                    {"scalar", 10, 0x00200406, 0, 0},
                                    {"fixed", 11, 0x00201006, 0, 3},
                                    {"vector", 12, 0x00201420, 2, 0},
                                    {"text", 13, 0x00200434, 0, 0},
                                },
                                nullptr});
        LyN::Reflection::IdentifiableServices service(classes);
        Node value = service.construct(1);
        set(field(value, 10), 42);
        array(field(value, 11), {1, 2, 3});
        field(value, 12).children.push_back(service.construct(2));
        set(field(field(value, 12).children[0], 21), 99);
        const auto bytes = service.write(value, 1, 1, 0xFF);
        require(Gear::readU32(bytes.data() + 4) == 0x420, "class descriptor");
        Node stream = LyN::Reflection::streamRead(bytes);
        require(stream.children.front().hash == 13 && stream.children.back().hash == 10,
                "reverse field registration order");
        require(field(stream, 13).value == std::vector<u8>({1, 0, 0, 0, 0, 0}),
                "empty UTF-16 string must include one terminator");

        Node restored = service.construct(1);
        service.read(bytes, restored, 0xFF);
        require(Gear::readU32(field(restored, 10).value.data()) == 42, "scalar round trip");
        require(Gear::readU32(field(field(restored, 12).children[0], 21).value.data()) == 99,
                "nested vector round trip");

        // 0xBB2200: fixed arrays preserve their suffix or skip surplus elements.
        Node partial = stream;
        partial.children = {field(stream, 11)};
        array(partial.children[0], {7});
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        require(field(restored, 11).value == std::vector<u8>({7, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0}),
                "short fixed array must retain its tail");
        array(partial.children[0], {8, 9, 10, 11});
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        require(field(restored, 11).value == std::vector<u8>({8, 0, 0, 0, 9, 0, 0, 0, 10, 0, 0, 0}),
                "long fixed array must ignore surplus values");
        require(Gear::readU32(field(restored, 10).value.data()) == 42, "absent field must survive");

        // 0xBB2570: equal vector length reads existing elements. A length change
        // reconstructs all elements, then reads the fields present in the stream.
        partial.children = {field(stream, 12)};
        partial.children[0].children[0].children.clear();
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        require(Gear::readU32(field(field(restored, 12).children[0], 21).value.data()) == 99,
                "same-sized vector must preserve absent members");
        partial.children[0].children.push_back(partial.children[0].children.front());
        service.read(LyN::Reflection::streamWrite(partial), restored, 0xFF);
        for (auto& element : field(restored, 12).children)
            require(Gear::readU32(field(element, 21).value.data()) == 0xFFFFFFFF,
                    "resized vector must run element constructors");

        auto truncated = bytes;
        truncated.pop_back();
        bool rejected = false;
        try {
            service.read(truncated, restored, 0xFF);
        } catch (const std::exception&) {
            rejected = true;
        }

        require(rejected, "truncated stream must be rejected");
        std::puts(
            "save stream: descriptors, order, UTF-16, fixed tails, vector constructors, absent fields, truncation pass");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "save stream: %s\n", error.what());
        return 1;
    }
}

namespace {


u32 bits(f32 seconds) { return std::bit_cast<u32>(seconds); }

}  // namespace

int strTimedCheck() {
    // The STR store's timed entries (0x517C30 stores the display's option as the entry's time, +0x18;
    // 0x4AAF70 counts it down by each frame's dt and releases the entry one frame late, 0x4AA9A0 drawing
    // it once more) and the handle STR_DisplayViewport_W (0x6758F0) returns
    LyN::Strings::System& store = LyN::Strings::system();
    store.reset();
    const Gear::Vec3 middle{0.5f, 0.5f, 0.0f};

    // A two second text, drawn while its time lasts and once more in the frame it runs out
    const i64 timed = LyN::Strings::STR_DisplayViewport_W(u"HI", &middle, i64(bits(2.0f)), 0);
    expect(timed == 0, "the first display takes slot 0");
    int frames = 0;
    while (store.entry(i32(timed)) && frames < 1000) {
        store.tick(1.0f / 60.0f);
        frames++;
    }

    const LyN::Strings::Entry& slot = store.entries()[size_t(timed)];
    expect(frames == 120 || frames == 121, "2 s at 60 fps runs out in the 120th or 121st count");
    expect(!slot.displayed && slot.expiring, "the entry in its last frame is no longer in use but is drawn once more");

    // It is laid out in that frame, as the render draws it (the menu pointer and the minimap's dots live
    // no longer: a layout of an entry that is not "in use" would draw none of them), and not after
    std::vector<std::optional<LyN::Strings::GlyphSource>> fonts(1);
    fonts[0].emplace();
    fonts[0]->width = fonts[0]->height = 16;
    fonts[0]->textureKey = 1;
    for (auto& uv : fonts[0]->uv) uv = {0.0f, 0.1f, 0.0f, 0.1f};
    expect(LyN::Strings::layout(slot, fonts, 1280, 720).glyphs.size() == 2,
           "the entry in its last frame is laid out (HI: 2 glyphs)");
    store.tick(1.0f / 60.0f);
    expect(!slot.displayed && !slot.expiring, "the next count clears it");
    expect(LyN::Strings::layout(slot, fonts, 1280, 720).glyphs.empty(), "and laid out no more");

    // The menu pointer: 1e-5 s, gone after its first count, its slot taken again at once
    const i64 pointer = LyN::Strings::STR_DisplayViewport_W(u"/FFFFFFFF/+", &middle, 0x3727C5AC, 0);
    expect(pointer == 0, "a free slot is taken again");
    store.tick(1.0f / 60.0f);
    expect(store.entries()[size_t(pointer)].expiring, "1e-5 s is spent by one count");
    const i64 next = LyN::Strings::STR_DisplayViewport_W(u"/FFFFFFFF/+", &middle, 0x3727C5AC, 0);
    expect(next == 0, "an expired entry's slot is free for the next frame's display");

    // A negative time stays; a zero dt counts nothing
    const i64 stays = LyN::Strings::STR_DisplayViewport_W(u"STAY", &middle, i64(bits(-1.0f)), 0);
    for (int i = 0; i < 600; i++) store.tick(1.0f / 60.0f);
    expect(store.entry(i32(stays)) != nullptr, "a negative time is never counted down");
    const i64 still = LyN::Strings::STR_DisplayViewport_W(u"STILL", &middle, i64(bits(0.0f)), 0);
    store.tick(0.0f);
    expect(store.entry(i32(still)) != nullptr, "a count of 0 s spends nothing");

    // STR_InsText_W puts markup in front of a displayed text, and fails on a number that isn't
    LyN::Strings::STR_InsText_W(still, 0, u"/jxcyc//S2.0/");
    expect(store.string(i32(still)) == std::u16string_view(u"/jxcyc//S2.0/STILL"), "the text inserted at its start");
    LyN::Strings::STR_InsText_W(-1, 0, u"x");
    expect(LyN::Strings::STR_DisplayViewport_W(nullptr, &middle, 0, 0) == -1,
           "no text gives -1, which inserts nothing");

    // Exec_DisplayText with an empty text for 2 s (the data's one call)
    const i64 empty = LyN::Strings::STR_DisplayViewport_W(u"", &middle, i64(bits(2.0f)), 0);
    LyN::Strings::STR_InsText_W(empty, 0, u"/jxcyc//S2.0/");
    expect(store.string(i32(empty)) == std::u16string_view(u"/jxcyc//S2.0/"), "an empty text takes the markup alone");

    store.reset();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
