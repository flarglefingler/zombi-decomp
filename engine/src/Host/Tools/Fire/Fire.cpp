// zd_fire <Data dir> [options]: FIRe's files without a window (docs/formats/fire.md).
//
//   --check                 read every .feu, .ffd and .fir in the archives and print what each
//                           holds (the counts tools/zombi/feu.py, ffd.py and fir.py print)
//   --movie <name or key>   one movie, a static view (no scripts): its header and counts, then with
//     --frame N             the root at frame N (1-based) instead of the first
//     --set "path:prop=value,...;..."   movie element properties (FIRe/MovieElement.h), as ZD_FIRE_SET
//     --advance seconds     the player's clock run that long first, at 60 engine frames a second
//                           (the timelines play; no scripts)
//     --tree                the display list: every instance with its depth, name, character,
//                           place on the stage (pixels), matrix and colour transform
//     --draws               what the player hands the render device, draw by draw, for a display
//                           of the stage's size
//   --run <name or key> [steps...]   one movie with its ActionScript (stage 3), the steps in order:
//     --frames N            run N of the movie's frames (the engine's clock at 60 Hz)
//     --seconds S           run the clock S seconds
//     --event NAME [ARG...] the gamecode's event call: NAME's ExtendedEvents listeners get
//                           onEvent(ARG...) (the arguments up to the next --option; '' is an
//                           empty one)
//     --set "..."           movie element properties, as for --movie
//     --tree [PATH]         the display list (from an instance path)
//     --draws               the draws
//     --get PATH.NAME       a member of the object at an instance path, as the scripts see it
//     --events              the events the movie listens to, with their listener counts
//     --wallclock           getTimer from the wall clock (FIRe's) rather than the engine's
//   --run-swf FILE [steps...]   an uncompressed SWF file's ActionScript, as --run, its trace() output
//                           printed as Flash prints it (for testing the runtime against other
//                           players' test files)
//   --shapes                what every movie's shapes ask of the tessellator (fills by kind, strokes by
//                           width and flags, curves, the winding flag)
//   --as-coverage           with any run: the actions and natives its scripts reached (all 300 frames of --run-all, say)
//   --masks                 what each movie's masks (clip depths) put in the stencil, counted by the mask's character
//   --gradients             each movie's gradient fills and tag 250 characters, with the ramp sizes made of them
//   --tess-all              every movie's shapes meshed at a few scales and turns, placed or not
//   --tess-dump SCALE       every shape's fills as paths with their triangles' hashes at that 16.16 scale, for
//                           tools/fire_tess_golden.py --check-dump (the game's art: keep it out of the repository)
//   --number-check F        FIRe's number arithmetic and conversions against the exe's (tools/fire_number_golden.txt);
//                           needs no data
//   --tess-check F          FIRe's tessellator against the exe's own (tools/fire_tess_golden.txt); needs no data
//   --tess-coverage         with any run: the tessellator's branches that run reached, at the end
//   --run-all N             every movie with its ActionScript, N frames each: its objects, the
//                           events it listens to and the script errors it hit
//   The movie's trace() output (ZD_FIRE_TRACE=1: also every action; 2: the calls and events),
//   its fscommand2 calls and the script errors it hit are printed.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Gear/Logging/Fatal.h"
#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/Conversions.h"
#include "FIRe/ActionScript/Coverage.h"
#include "FIRe/ActionScript/ExtendedEvents.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/Font.h"
#include "FIRe/GradientRamp.h"
#include "FIRe/Draw.h"
#include "FIRe/manager_file.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/MovieElement.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/RenderDevice.h"
#include "FIRe/Tessellation/coverage.h"
#include "FIRe/Tessellation/mesh.h"
#include "FIRe/Tessellation/ShapePaths.h"
#include "FIRe/Tessellator.h"
#include "FIRe/DisplayList/TextField.h"
#include "Resource/ResourceContainer.h"
#include "Tools/Fire/fire_matrix.h"
#include "Tools/Fire/fire_number.h"
#include "Tools/Fire/fire_ramp.h"
#include "Tools/Fire/fire_tess.h"
#include "Gear/Logging/DebugSwitches.h"

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(u8(c)));
    return s;
}

bool endsWith(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// Every key whose file name ends with the extension, by name
std::vector<std::pair<std::string, u32>> filesOf(const LyN::BigFile::Library& lib, const std::string& ext) {
    std::vector<std::pair<std::string, u32>> out;
    for (const auto& a : lib.archives())
        for (const LyN::BigFile::Entry& e : a->entries())
            if (endsWith(lower(e.name), ext)) out.push_back({e.name, e.key});
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());

    return out;
}

u32 keyOf(const LyN::BigFile::Library& lib, const std::string& text, const std::string& ext) {
    char* end = nullptr;
    const u32 asKey = u32(std::strtoul(text.c_str(), &end, 16));
    if (end && *end == 0 && lib.find(asKey)) return asKey;
    for (const auto& [name, key] : filesOf(lib, ext))
        if (lower(name) == lower(text) || lower(name) == lower(text) + ext) return key;

    return 0;
}

std::unique_ptr<LyN::FIRe::Movie> loadMovie(const LyN::BigFile::Library& lib, u32 key) {
    auto bytes = lib.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    return LyN::FIRe::Movie::fromResource(LyN::Resource::Resource(std::move(*bytes)));
}

void printMovie(const LyN::BigFile::Library& lib, u32 key) {
    auto m = loadMovie(lib, key);
    const LyN::FIRe::Rect& s = m->stage();
    size_t sprites = 0, shapes = 0, texts = 0, bitmaps = 0, fonts = 0;

    for (u32 id = 0; id < 0x10000; id++) {
        auto t = m->typeOf(u16(id));
        if (!t) continue;
        sprites += *t == LyN::FIRe::CharacterType::Sprite;
        shapes += *t == LyN::FIRe::CharacterType::Shape;
        texts += *t == LyN::FIRe::CharacterType::EditText;
        bitmaps += *t == LyN::FIRe::CharacterType::Bitmap;
        fonts += *t == LyN::FIRe::CharacterType::Font;
    }

    std::printf(
        "%08X %-28s SWF %u, stage %gx%g, %g fps, %u frames, %zu tags, %zu sprites, %zu characters, %zu exports, "
        "%zu init actions (%zu shapes, %zu text fields, %zu bitmaps, %zu fonts)\n",
        key, lib.nameOf(key).c_str(), m->version(), (s.xMax - s.xMin) / 20.0, (s.yMax - s.yMin) / 20.0, m->frameRate(),
        m->root().frameCount, m->tagCount(), sprites, m->characterCount(), m->exports().size(), m->initActions().size(),
        shapes, texts, bitmaps, fonts);
}

// What the movie's shapes ask of the tessellator, over every shape character and morph shape
// (at its ends): the fills by kind, the strokes by width, caps, joins and flags, the curves, the
// winding flag (docs/formats/fire.md 8.7)
void printShapes(const LyN::BigFile::Library& lib, u32 key) {
    auto m = loadMovie(lib, key);
    size_t shapes = 0, edges = 0, curves = 0, layers = 0, winding = 0;
    std::map<std::string, size_t> fills, lines;

    auto scan = [&](const LyN::FIRe::Shape& s) {
        shapes++;
        edges += s.edges.size();
        for (const LyN::FIRe::Edge& e : s.edges) curves += e.curve;
        layers += s.layers.size() > 1;
        winding += s.nonZeroWinding();
        for (const LyN::FIRe::FillStyle& f : s.fills) fills[Gear::format("type %#x", f.type)]++;
        for (const LyN::FIRe::LineStyle& l : s.lines) {
            const u32 startCap = (l.flags >> 6) & 3, join = (l.flags >> 4) & 3, endCap = (l.flags >> 8) & 3;
            lines[Gear::format("width %u v%u flags %#06x (start cap %u, join %u, end cap %u, fill %d)", l.width,
                               s.version, l.flags, startCap, join, endCap, int(l.hasFill))]++;
        }
    };

    for (u32 id = 0; id < 0x10000; id++) {
        if (const LyN::FIRe::Shape* s = m->shape(u16(id))) scan(*s);
        if (const LyN::FIRe::MorphShape* ms = m->morphShape(u16(id))) {
            scan(ms->at(0));
            scan(ms->at(65535));
        }
    }

    std::printf("%08X %-24s %zu shapes, %zu edges (%zu curves), %zu with new styles, %zu with the winding flag\n", key,
                lib.nameOf(key).c_str(), shapes, edges, curves, layers, winding);
    for (const auto& [k, n] : fills) std::printf("    fill %s x %zu\n", k.c_str(), n);
    for (const auto& [k, n] : lines) std::printf("    line %s x %zu\n", k.c_str(), n);
}

// What a movie's masks (the placements with a clip depth) put in the stencil, by the character that
// is the mask: counted over every sprite's frames (docs/formats/fire.md 8.8; the regression's
// coverage counts of the mask paths)
void printMasks(const LyN::BigFile::Library& lib, u32 key) {
    auto m = loadMovie(lib, key);
    std::map<std::string, size_t> kinds;
    std::map<u16, std::string> memo;

    std::function<std::string(u16)> kindOf = [&](u16 id) -> std::string {
        if (auto it = memo.find(id); it != memo.end()) return it->second;
        memo[id] = "cycle";
        std::string k = "missing";
        if (const auto t = m->typeOf(id)) {
            switch (*t) {
                case LyN::FIRe::CharacterType::Shape:
                    k = "shape";
                    break;
                case LyN::FIRe::CharacterType::MorphShape:
                    k = "morph shape";
                    break;
                case LyN::FIRe::CharacterType::EditText:
                    k = "text field";
                    break;
                case LyN::FIRe::CharacterType::Sprite: {
                    std::set<u16> placed;
                    for (const auto& frame : m->sprite(id)->frames)
                        for (const LyN::FIRe::ControlTag& tag : frame)
                            if (const auto* po = std::get_if<LyN::FIRe::PlaceObject>(&tag))
                                if (po->character) placed.insert(*po->character);
                    k = "sprite without children (no record)";
                    bool draws = false;
                    for (u16 c : placed) {
                        const std::string ck = kindOf(c);
                        draws |=
                            ck == "shape" || ck == "morph shape" || ck == "text field" || ck == "sprite that draws";
                    }
                    if (!placed.empty())
                        k = draws ? "sprite that draws" : "sprite with children, none draws (empty record)";
                    break;
                }
                default:
                    k = "other";
                    break;
            }
        }
        return memo[id] = k;
    };

    auto walk = [&](const LyN::FIRe::SpriteDef& sp) {
        for (const auto& frame : sp.frames)
            for (const LyN::FIRe::ControlTag& tag : frame)
                if (const auto* po = std::get_if<LyN::FIRe::PlaceObject>(&tag))
                    if (po->clipDepth && *po->clipDepth) kinds[po->character ? kindOf(*po->character) : "move"]++;
    };

    walk(m->root());
    for (u32 id = 0; id < 0x10000; id++)
        if (const LyN::FIRe::SpriteDef* sp = m->sprite(u16(id))) walk(*sp);
    std::printf("%08X %-24s", key, lib.nameOf(key).c_str());
    if (kinds.empty()) std::printf(" no masks");
    std::printf("\n");
    for (const auto& [k, n] : kinds) std::printf("    mask %s x %zu\n", k.c_str(), n);
}

// The gradient fills of a movie's shapes: the stops, the kind, the spread and interpolation bits the
// SWF carries (FIRe reads neither), the texture made of them (FIRe/GradientRamp.h); FIRe's own
// gradient characters (tag 250) beside them (docs/formats/fire.md 8.9)
void printGradients(const LyN::BigFile::Library& lib, u32 key) {
    auto m = loadMovie(lib, key);
    std::string out;
    size_t fills = 0, tag250 = 0;

    auto scan = [&](const LyN::FIRe::Shape& s, u32 id) {
        for (size_t i = 0; i < s.fills.size(); i++) {
            const LyN::FIRe::FillStyle& f = s.fills[i];
            if (!f.isGradient()) continue;
            fills++;
            LyN::FIRe::GradientKey k;
            const size_t n = std::min<size_t>(f.gradient.records.size(), 16);
            k.count = u8(n);
            k.mode = f.type == LyN::FIRe::FillStyle::kLinearGradient   ? 0
                     : f.type == LyN::FIRe::FillStyle::kRadialGradient ? 1
                                                                       : 2;
            std::string stops;
            for (size_t j = 0; j < n; j++) {
                const LyN::FIRe::GradientRecord& r = f.gradient.records[j];
                k.ratio[j] = r.ratio;
                k.rgba[j][0] = r.color.r;
                k.rgba[j][1] = r.color.g;
                k.rgba[j][2] = r.color.b;
                k.rgba[j][3] = r.color.a;
                stops += Gear::format(" %u:%02X%02X%02X%02X", r.ratio, r.color.r, r.color.g, r.color.b, r.color.a);
            }

            u32 w = 0, h = 0;
            if (n > 1) LyN::FIRe::gradientRampSize(k, w, h);
            out += Gear::format(
                "    shape %u v%u fill %zu: type %#x, spread %u, interpolation %u, %zu stops%s -> %s%ux%u\n", id,
                s.version, i + 1, f.type, f.gradient.spreadMode, f.gradient.interpolationMode,
                f.gradient.records.size(), stops.c_str(), n > 1 ? "" : "a solid colour ", w, h);
        }
    };

    for (u32 id = 0; id < 0x10000; id++) {
        if (const LyN::FIRe::Shape* s = m->shape(u16(id))) scan(*s, id);
        if (const LyN::FIRe::GradientDef* g = m->gradient(u16(id))) {
            tag250++;
            std::string stops;
            for (const LyN::FIRe::GradientRecord& r : g->stops)
                stops += Gear::format(" %u:%02X%02X%02X%02X", r.ratio, r.color.r, r.color.g, r.color.b, r.color.a);
            out += Gear::format("    tag 250 character %u: flags %#x,%s\n", id, g->flags, stops.c_str());
        }
    }

    std::printf("%08X %-24s %zu gradient fills, %zu tag 250 characters\n%s", key, lib.nameOf(key).c_str(), fills,
                tag250, out.c_str());
}

u32 g_dumpScale = 0;

// The fills of every shape (and morph shape ends) of a movie as the tessellator takes them, with what it
// makes of them at a scale, in the format of tools/fire_tess_golden.txt: `tools/fire_tess_golden.py
// --check-dump` runs the exe's code on the same paths. For checking against the shipped movies' shapes;
// the output holds the game's vector art and stays out of the repository.
void dumpFills(const LyN::BigFile::Library& lib, u32 key) {
    auto m = loadMovie(lib, key);
    auto dump = [&](const LyN::FIRe::Shape& s) {
        const LyN::FIRe::Tessellation::ShapePaths sp = LyN::FIRe::Tessellation::buildShapePaths(s);
        const auto out = LyN::FIRe::Tessellation::tessellateFills(sp.records, g_dumpScale);
        std::printf("fills %u %zu\n", g_dumpScale, sp.records.size());
        for (const LyN::FIRe::Tessellation::FillPaths& r : sp.records) {
            std::printf("fill %u %zu\n", r.flags, r.paths.size());
            for (const LyN::FIRe::Tessellation::Path& p : r.paths) {
                std::printf("path %zu %d %d", p.nodes.size() + 1, p.x0, p.y0);
                for (const LyN::FIRe::Tessellation::PathNode& n : p.nodes)
                    std::printf(" %d %d %d %d", n.cx, n.cy, n.ex, n.ey);
                std::printf("\n");
            }
        }

        for (const std::vector<f32>& v : out) {
            if (v.empty()) continue;
            u64 h = 0xCBF29CE484222325ull;
            for (f32 f : v) {
                u32 w;
                std::memcpy(&w, &f, 4);
                for (int i = 0; i < 4; i++) {
                    h ^= (w >> (8 * i)) & 0xFF;
                    h *= 0x100000001B3ull;
                }
            }

            std::printf("out %zu %016llx\n", v.size(), (unsigned long long)h);
        }
    };

    for (u32 id = 0; id < 0x10000; id++) {
        if (const LyN::FIRe::Shape* s = m->shape(u16(id))) dump(*s);
        if (const LyN::FIRe::MorphShape* ms = m->morphShape(u16(id))) {
            dump(ms->at(0));
            dump(ms->at(65535));
        }
    }
}

// Every shape and morph shape of a movie meshed as if drawn at a few scales and turns (twips to quarter
// pixels: the stage at 1:1 is 0.2, 16.16 0x3333), whether or not the timelines place it: the
// tessellator's branches the movie can ask for (--tess-coverage prints them)
void meshAll(const LyN::BigFile::Library& lib, u32 key) {
    auto m = loadMovie(lib, key);
    struct Turn {
        f64 scale, angle;
    };

    static const Turn turns[] = {{0.2, 0}, {0.1, 0}, {0.6, 0}, {1.7, 0}, {0.2, 0.52}, {0.4, 1.5708}, {0.25, 3.0}};
    size_t shapes = 0;
    auto mesh = [&](const LyN::FIRe::Shape& s) {
        shapes++;
        LyN::FIRe::ShapeMeshes meshes(s);
        for (const Turn& t : turns) {
            const f64 c = std::cos(t.angle), sn = std::sin(t.angle);
            const i32 matrix[4] = {i32(std::lround(c * t.scale * 65536)), i32(std::lround(sn * t.scale * 65536)),
                                   i32(std::lround(-sn * t.scale * 65536)), i32(std::lround(c * t.scale * 65536))};

            meshes.at(matrix);
        }
    };

    for (u32 id = 0; id < 0x10000; id++) {
        if (const LyN::FIRe::Shape* s = m->shape(u16(id))) mesh(*s);
        if (const LyN::FIRe::MorphShape* ms = m->morphShape(u16(id))) {
            mesh(ms->at(0));
            mesh(ms->at(65535));
        }
    }

    std::printf("%08X %-24s %zu shapes meshed\n", key, lib.nameOf(key).c_str(), shapes);
}

void printFont(const LyN::BigFile::Library& lib, u32 key) {
    auto bytes = lib.read(key);
    if (!bytes) throw Gear::LoadError("not in the archives");
    auto f = LyN::FIRe::Font::fromResource(LyN::Resource::Resource(std::move(*bytes)));
    size_t rotated = 0;
    for (u32 c = 0; c < 0x10000; c++)
        if (const LyN::FIRe::Glyph* g = f->glyph(c)) rotated += g->rotated();
    std::printf("%08X %-36s font '%s' flags %#04x, %zu glyphs (%zu turned), ascent %u descent %u leading %d, pages",
                key, lib.nameOf(key).c_str(), f->name().c_str(), f->flags(), f->glyphCount(), rotated, f->ascent(),
                f->descent(), f->leading());
    for (u32 p : f->pages()) std::printf(" %08X", p);
    std::printf("\n");
}

void printManager(const LyN::BigFile::Library& lib, u32 key) {
    auto bytes = lib.read(key);
    if (!bytes) throw Gear::LoadError("not in the archives");
    const LyN::FIRe::ManagerFile m = LyN::FIRe::parseManager(LyN::Resource::Resource(std::move(*bytes)));
    std::printf("%08X %s: %zu movies, %zu players\n", key, lib.nameOf(key).c_str(), m.movies.size(), m.players.size());
    for (size_t i = 0; i < m.movies.size(); i++)
        std::printf("  movie %zu: %08X %s flags %#x value %u\n", i, m.movies[i].key,
                    lib.nameOf(m.movies[i].key).c_str(), m.movies[i].flags, m.movies[i].value);
    for (size_t i = 0; i < m.players.size(); i++)
        std::printf("  player %zu '%s': movie %08X %s screen %u (%#x, %u)\n", i, m.players[i].name.c_str(),
                    m.players[i].movieKey, lib.nameOf(m.players[i].movieKey).c_str(), m.players[i].screen,
                    m.players[i].a, m.players[i].b);
}

const char* kindName(LyN::FIRe::DisplayObject::Kind k) {
    switch (k) {
        case LyN::FIRe::DisplayObject::Kind::Shape:
            return "shape";
        case LyN::FIRe::DisplayObject::Kind::MorphShape:
            return "morph";
        case LyN::FIRe::DisplayObject::Kind::MovieClip:
            return "clip";
        case LyN::FIRe::DisplayObject::Kind::TextField:
            return "text";
    }

    return "?";
}

void printTree(const LyN::FIRe::Movie& movie, const LyN::FIRe::DisplayObject& obj, const LyN::FIRe::Matrix& parent,
               int indent) {
    const LyN::FIRe::Matrix m = parent * obj.matrix();
    const LyN::FIRe::ColorTransform& c = obj.colorTransform();
    std::printf("%*sd%u %s #%u", indent * 2, "", obj.depth(), kindName(obj.kind()), obj.characterId());
    const std::string exportName = movie.exportName(obj.characterId());
    if (!exportName.empty()) std::printf(" '%s'", exportName.c_str());
    if (!obj.name().empty()) std::printf(" name=%s", obj.name().c_str());
    std::printf(" at (%.2f, %.2f) m=(%.3f %.3f %.3f %.3f)", m.tx / 20.0, m.ty / 20.0, m.aReal(), m.bReal(), m.cReal(),
                m.dReal());
    if (!c.isIdentity())
        std::printf(" cx=(%d %d %d %d | %d %d %d %d)", c.mult[0], c.mult[1], c.mult[2], c.mult[3], c.add[0], c.add[1],
                    c.add[2], c.add[3]);
    if (obj.clipDepth()) std::printf(" clip=%u", obj.clipDepth());
    if (obj.blendMode()) std::printf(" blend=%u", obj.blendMode());
    if (!obj.visible()) std::printf(" hidden");
    if (obj.kind() == LyN::FIRe::DisplayObject::Kind::MovieClip) {
        const auto& clip = static_cast<const LyN::FIRe::MovieClip&>(obj);
        std::printf(" frame %u/%u", clip.currentFrame() + 1, clip.frameCount());
    }

    if (obj.kind() == LyN::FIRe::DisplayObject::Kind::TextField)
        std::printf(" text=\"%s\"", static_cast<const LyN::FIRe::TextField&>(obj).text().c_str());
    std::printf("\n");
    if (obj.kind() == LyN::FIRe::DisplayObject::Kind::MovieClip)
        for (const auto& [depth, child] : static_cast<const LyN::FIRe::MovieClip&>(obj).children())
            printTree(movie, *child, m, indent + 1);
}

// The render device as text: each draw's state and its vertices' bounds on the display, the
// stage's size (pixels)
class PrintDevice : public LyN::FIRe::RenderDevice {
public:
    PrintDevice(u32 w, u32 h) : w_(w), h_(h) {
        // ZD_FIRE_DISPLAY=WxH: the display the stage is fitted to (the game's is 800 x 450, 0x4C1620), not the stage's size
        if (const char* v = Gear::switchGet("ZD_FIRE_DISPLAY")) {
            unsigned dw = 0, dh = 0;
            if (std::sscanf(v, "%ux%u", &dw, &dh) == 2) w_ = dw, h_ = dh;
        }
    }

    void displaySize(u32& w, u32& h) const override {
        w = w_;
        h = h_;
    }

    void beginDisplay() override { std::printf("display %ux%u\n", w_, h_); }
    void drawTriangles(const LyN::FIRe::DrawState& s, LyN::FIRe::VertexFormat f, const void* vertices,
                       u32 count) override {
        const u32 stride = f == LyN::FIRe::VertexFormat::XY        ? 2
                           : f == LyN::FIRe::VertexFormat::XYUV    ? 4
                           : f == LyN::FIRe::VertexFormat::XYColor ? 3
                                                                   : 5;
        const f32* v = static_cast<const f32*>(vertices);
        f32 x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f, u0 = 1e30f, v0 = 1e30f, u1 = -1e30f, v1 = -1e30f;

        for (u32 i = 0; i < count; i++) {
            f32 x, y;
            s.matrix.apply(v[i * stride], v[i * stride + 1], x, y);
            x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
            if (stride >= 4) {
                u0 = std::min(u0, v[i * stride + 2]), u1 = std::max(u1, v[i * stride + 2]);
                v0 = std::min(v0, v[i * stride + 3]), v1 = std::max(v1, v[i * stride + 3]);
            }
        }

        std::printf(
            "%sdraw %u verts fmt %u (%.2f, %.2f)-(%.2f, %.2f) colour (%.3f %.3f %.3f %.3f) mult (%.3f %.3f %.3f %.3f) "
            "add (%.3f %.3f %.3f %.3f)",
            pad().c_str(), count, unsigned(f), x0, y0, x1, y1, s.color[0], s.color[1], s.color[2], s.color[3],
            s.mult[0], s.mult[1], s.mult[2], s.mult[3], s.add[0], s.add[1], s.add[2], s.add[3]);
        if (s.texture)
            std::printf(" tex %08X%s%s%s", s.texture, s.textureBc4 ? " bc4" : "", s.smooth ? " smooth" : "",
                        s.repeat ? " repeat" : "");
        if (s.ramp)
            std::printf(" ramp %ux%u %016llx%s%s", s.ramp->width, s.ramp->height, (unsigned long long)s.ramp->id,
                        s.smooth ? " smooth" : "", s.repeat ? " repeat" : "");
        if (stride >= 4 && (s.texture || s.ramp)) std::printf(" uv (%.4f, %.4f)-(%.4f, %.4f)", u0, v0, u1, v1);
        if (s.blend != LyN::FIRe::BlendMode::Normal) std::printf(" blend %u", unsigned(s.blend));
        std::printf("\n");
    }

    void beginSubmitMask() override { std::printf("mask {\n"); }
    void nextNestedMask() override { std::printf("nested mask\n"); }
    void endSubmitMask() override {
        std::printf("} masked:\n");
        masked_ = true;
    }

    void disableMask() override {
        masked_ = false;
        std::printf("no mask\n");
    }

    void endDisplay() override { std::printf("end display\n"); }

private:
    std::string pad() const { return masked_ ? "  " : ""; }
    u32 w_, h_;
    bool masked_ = false;
};


std::string valueText(LyN::FIRe::ActionScript::Runtime& rt, const LyN::FIRe::ActionScript::Value& v) {
    using T = LyN::FIRe::ActionScript::Value::Type;
    switch (v.type()) {
        case T::String:
            return "\"" + v.string() + "\"";
        case T::Object: {
            LyN::FIRe::ActionScript::Object* o = v.object();
            if (o->cls() == LyN::FIRe::ActionScript::Object::Class::Stage) {
                auto* so = static_cast<LyN::FIRe::ActionScript::StageObject*>(o);
                return so->display() ? "[clip " + LyN::FIRe::ActionScript::displayPath(*so->display()) + "]"
                                     : "[removed clip]";
            }

            return o->isFunction() ? "[function]" : "[object]";
        }
        default:
            return rt.toString(v);
    }
}

// A trace line as Flash's log has it: each CR a line break, a lone surrogate U+FFFD
std::string flashTraceLine(const std::string& text) {
    std::u16string u = LyN::FIRe::ActionScript::toUtf16(text);
    for (size_t k = 0; k < u.size(); k++) {
        const bool high = u[k] >= 0xD800 && u[k] < 0xDC00, low = u[k] >= 0xDC00 && u[k] < 0xE000;
        if (high && k + 1 < u.size() && u[k + 1] >= 0xDC00 && u[k + 1] < 0xE000) {
            k++;
        } else if (high || low) {
            u[k] = 0xFFFD;
        } else if (u[k] == '\r') {
            u[k] = '\n';
        }
    }

    return LyN::FIRe::ActionScript::toUtf8(u);
}

// --run: the movie with its scripts, the steps in order
int runMovie(const LyN::BigFile::Library& lib, std::shared_ptr<const LyN::FIRe::Movie> movie, int argc, char** argv,
             int i, bool flashTrace) {
    bool wall = false;
    for (int k = i; k < argc; k++)
        if (std::string(argv[k]) == "--wallclock") wall = true;
    LyN::FIRe::Player player(movie, lib, "English", true, [&](LyN::FIRe::ActionScript::Runtime& rt) {
        if (flashTrace)
            rt.setTraceSink([](const std::string& t) { std::printf("%s\n", flashTraceLine(t).c_str()); });
        else
            rt.setTraceSink([](const std::string& t) { std::printf("trace: %s\n", t.c_str()); });
        rt.flashTrace = flashTrace;
    });

    player.useEngineClock(!wall);
    LyN::FIRe::ActionScript::Runtime& rt = *player.runtime();
    player.setFsCommand2Handler([&player](const std::string& c, const std::vector<std::string>& args) {
        std::printf("frame %u: fscommand2 %s", player.framesRun(), c.c_str());
        for (const std::string& a : args) std::printf(" \"%s\"", a.c_str());
        std::printf("\n");
    });

    std::printf("loaded: %zu objects, %zu errors\n", rt.heap().size(), rt.errorCount());
    const f32 dt = 1.0f / 60.0f;
    for (; i < argc; i++) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                LOG_ERROR("%s needs a value", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--frames") {
            const u32 n = u32(std::max(0, std::atoi(value().c_str())));
            const u32 target = player.framesRun() + n;
            while (player.framesRun() < target) player.advance(dt);
            std::printf("frame %u (%.3f s, getTimer %u)\n", player.framesRun(), player.timerMs() / 1000.0,
                        player.timerMs());
        } else if (a == "--seconds") {
            const f32 sec = f32(std::atof(value().c_str()));
            for (f32 t = 0; t + 1e-6f < sec; t += dt) player.advance(dt);
            std::printf("frame %u (%.3f s, getTimer %u)\n", player.framesRun(), player.timerMs() / 1000.0,
                        player.timerMs());
        } else if (a == "--event") {
            const std::string name = value();
            std::vector<std::string> args;

            // '' stands for an empty argument (for scripts that can't pass one)
            while (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) {
                const std::string arg = argv[++i];
                args.push_back(arg == "''" ? std::string() : arg);
            }

            const bool sent = player.event(name, args);
            std::printf("frame %u: event %s(", player.framesRun(), name.c_str());
            for (size_t k = 0; k < args.size(); k++) std::printf("%s\"%s\"", k ? ", " : "", args[k].c_str());
            std::printf(") %s\n", sent ? "sent" : "no listener");
        } else if (a == "--pointer") {
            // FIRe's mouse feed (docs/formats/fire.md 8.12): a move / press / release at the pointer area's x y
            const std::string kind = value();
            const i32 x = std::atoi(value().c_str());
            const i32 y = std::atoi(value().c_str());
            const bool ok = player.pointerEvent(kind == "press"     ? LyN::FIRe::Player::PointerEvent::Press
                                                : kind == "release" ? LyN::FIRe::Player::PointerEvent::Release
                                                                    : LyN::FIRe::Player::PointerEvent::Move,
                                                x, y);

            std::printf("frame %u: pointer %s %d,%d %s\n", player.framesRun(), kind.c_str(), x, y,
                        ok ? "sent" : "refused");
        } else if (a == "--set") {
            LyN::FIRe::applyElementSettings(player.root(), value());
        } else if (a == "--tree") {
            LyN::FIRe::DisplayObject* from = &player.root();
            if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) {
                const std::string path = argv[++i];
                from = player.root().find(path);
                if (!from) {
                    std::printf("tree %s: no such instance\n", path.c_str());
                    continue;
                }
            }

            // the matrix down to `from`
            std::vector<const LyN::FIRe::DisplayObject*> chain;
            for (const LyN::FIRe::DisplayObject* d = from->parent(); d; d = d->parent()) chain.push_back(d);
            LyN::FIRe::Matrix m;
            for (auto it = chain.rbegin(); it != chain.rend(); ++it) m = m * (*it)->matrix();
            std::printf("tree at frame %u:\n", player.framesRun());
            printTree(*movie, *from, m, 0);
        } else if (a == "--draws") {
            const LyN::FIRe::Rect& st = movie->stage();
            PrintDevice device(u32((st.xMax - st.xMin) / 20), u32((st.yMax - st.yMin) / 20));
            player.draw(device);
        } else if (a == "--get") {
            const std::string path = value();
            const size_t dot = path.find_last_of('.');
            LyN::FIRe::DisplayObject* d =
                dot == std::string::npos ? &player.root() : player.root().find(path.substr(0, dot));
            const std::string name = dot == std::string::npos ? path : path.substr(dot + 1);

            if (!d) {
                std::printf("get %s: no such instance\n", path.c_str());
                continue;
            }

            LyN::FIRe::ActionScript::Value v = LyN::FIRe::ActionScript::objectOf(rt, d).object()->get(rt, name);
            std::printf("get %s = %s\n", path.c_str(), valueText(rt, v).c_str());
        } else if (a == "--call") {
            // PATH.method [args...]: a script method of the instance at PATH called from outside
            // (numbers and strings as the arguments), its answer printed
            const std::string path = value();
            std::vector<std::string> callArgs;
            while (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) {
                const std::string arg = argv[++i];
                callArgs.push_back(arg == "''" ? std::string() : arg);
            }

            std::string answer;
            if (player.callMethod(path, callArgs, answer))
                std::printf("call %s = %s\n", path.c_str(), answer.c_str());
            else
                std::printf("call %s: no such instance\n", path.c_str());
        } else if (a == "--events") {
            for (const auto& [name, n] : rt.extendedEvents().events())
                std::printf("listens to %s (%zu)\n", name.c_str(), n);
        } else if (a == "--wallclock") {
        } else {
            LOG_ERROR("--run: unknown step %s", a.c_str());
            return 2;
        }
    }

    std::printf("script errors: %zu\n", rt.errorCount());
    for (const std::string& e : rt.errorMessages()) std::printf("  %s\n", e.c_str());
    return 0;
}

// --run-all: each movie's scripts for some frames, what they made and the errors they hit
int runAll(const LyN::BigFile::Library& lib, u32 frames) {
    int failures = 0;
    for (const auto& [name, key] : filesOf(lib, ".feu")) {
        try {
            std::shared_ptr<const LyN::FIRe::Movie> movie = loadMovie(lib, key);
            LyN::FIRe::Player player(movie, lib, "English", true);
            player.useEngineClock(true);
            LyN::FIRe::ActionScript::Runtime& rt = *player.runtime();
            const size_t loadErrors = rt.errorCount();
            while (player.framesRun() < frames) player.advance(1.0f / 60.0f);
            std::printf("%08X %-28s %u frames: %zu objects, listens to %zu events, %zu script errors (%zu at load)\n",
                        key, name.c_str(), player.framesRun(), rt.heap().size(), rt.extendedEvents().events().size(),
                        rt.errorCount(), loadErrors);
            for (const std::string& e : rt.errorMessages()) std::printf("  %s\n", e.c_str());
        } catch (const std::exception& e) {
            std::printf("%08X %s: FAILED: %s\n", key, name.c_str(), e.what());
            failures++;
        }
    }

    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    Gear::installFatalHandler();
    if (argc < 2) {
        std::fprintf(stderr, "usage: zd_fire <Data dir> [--check] [--movie name|key ...] [--run name|key steps...]\n");
        return 2;
    }

    // FIRe's tessellator against the exe's: no data needed (docs/formats/fire.md 8.7)
    for (int i = 1; i + 1 < argc && i < 3; i++)
        if (std::string(argv[i]) == "--tess-check") return Host::Tools::fireTessCheck(argv[i + 1]);

    // FIRe's number arithmetic and conversions against the exe's: no data needed (docs/formats/fire.md 8.11)
    for (int i = 1; i + 1 < argc && i < 3; i++)
        if (std::string(argv[i]) == "--number-check") return Host::Tools::fireNumberCheck(argv[i + 1]);

    // FIRe's 16.16 matrices against the exe's: no data needed (docs/formats/fire.md 8.13)
    for (int i = 1; i + 1 < argc && i < 3; i++)
        if (std::string(argv[i]) == "--matrix-check") return Host::Tools::fireMatrixCheck(argv[i + 1]);

    // FIRe's gradient ramp against the exe's, and one ramp printed (docs/formats/fire.md 8.9)
    for (int i = 1; i + 1 < argc && i < 3; i++) {
        if (std::string(argv[i]) == "--ramp-check") return Host::Tools::fireRampCheck(argv[i + 1]);
        if (std::string(argv[i]) == "--ramp") return Host::Tools::fireRampPrint(argc - i - 1, argv + i + 1);
    }

    // the tessellator's branches reached, printed when the run ends
    for (int i = 1; i < argc; i++)
        if (std::string(argv[i]) == "--tess-coverage")
            std::atexit([] {
                std::printf("tessellator branches reached:\n%s",
                            LyN::FIRe::Tessellation::coverage().describe().c_str());
            });

    // the actions and natives the run's scripts reached, printed when it ends (docs/formats/fire.md 8.10)
    for (int i = 1; i < argc; i++)
        if (std::string(argv[i]) == "--as-coverage") {
            LyN::FIRe::ActionScript::coverage().enabled = true;
            std::atexit([] { std::printf("%s", LyN::FIRe::ActionScript::describeCoverage().c_str()); });
        }

    // the masks the draws met, by what they put in the stencil
    for (int i = 1; i < argc; i++)
        if (std::string(argv[i]) == "--mask-coverage")
            std::atexit([] {
                const LyN::FIRe::MaskCoverage& c = LyN::FIRe::maskCoverage();
                std::printf("masks met: %llu without a record, %llu empty, %llu that draw\n",
                            (unsigned long long)c.count[0], (unsigned long long)c.count[1],
                            (unsigned long long)c.count[2]);
            });
    LyN::BigFile::Library lib(argv[1]);
    bool check = false, tree = false, draws = false, masksScan = false, gradientsScan = false, shapesScan = false,
         meshScan = false, dumpScan = false;
    std::string movieArg, setArg;
    u32 frame = 1;
    f32 advance = 0;

    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                LOG_ERROR("%s needs a value", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--run-all") return runAll(lib, u32(std::max(0, std::atoi(value().c_str()))));
        if (a == "--run") {
            const std::string name = value();
            const u32 key = keyOf(lib, name, ".feu");
            if (!key) {
                LOG_ERROR("--run %s: no such movie", name.c_str());
                return 2;
            }

            try {
                return runMovie(lib, loadMovie(lib, key), argc, argv, i + 1, false);
            } catch (const std::exception& e) {
                std::printf("%08X: FAILED: %s\n", key, e.what());
                return 1;
            }
        }

        if (a == "--run-swf") {
            const std::string path = value();
            std::FILE* f = std::fopen(path.c_str(), "rb");
            if (!f) {
                LOG_ERROR("--run-swf %s: can't open", path.c_str());
                return 2;
            }

            std::vector<u8> bytes;
            u8 buf[65536];
            for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) bytes.insert(bytes.end(), buf, buf + n);
            std::fclose(f);
            try {
                return runMovie(lib, std::make_shared<LyN::FIRe::Movie>(std::move(bytes)), argc, argv, i + 1, true);
            } catch (const std::exception& e) {
                std::printf("%s: FAILED: %s\n", path.c_str(), e.what());
                return 1;
            }
        }

        if (a == "--check")
            check = true;
        else if (a == "--movie")
            movieArg = value();
        else if (a == "--frame")
            frame = u32(std::max(1, std::atoi(value().c_str())));
        else if (a == "--set")
            setArg = value();
        else if (a == "--advance")
            advance = f32(std::atof(value().c_str()));
        else if (a == "--tree")
            tree = true;
        else if (a == "--draws")
            draws = true;
        else if (a == "--shapes")
            shapesScan = true;
        else if (a == "--masks")
            masksScan = true;
        else if (a == "--mask-coverage" || a == "--as-coverage") {
        } else if (a == "--gradients")
            gradientsScan = true;
        else if (a == "--tess-all")
            meshScan = true;
        else if (a == "--tess-dump") {
            g_dumpScale = u32(std::strtoul(value().c_str(), nullptr, 0));
            dumpScan = true;
        } else if (a == "--tess-coverage") {
        } else {
            LOG_ERROR("unknown option %s", a.c_str());
            return 2;
        }
    }

    int failures = 0;
    auto guarded = [&](auto fn, u32 key) {
        try {
            fn(lib, key);
        } catch (const std::exception& e) {
            std::printf("%08X %s: FAILED: %s\n", key, lib.nameOf(key).c_str(), e.what());
            failures++;
        }
    };

    if (dumpScan) {
        for (const auto& [name, key] : filesOf(lib, ".feu")) guarded(dumpFills, key);
    }

    if (meshScan) {
        for (const auto& [name, key] : filesOf(lib, ".feu")) guarded(meshAll, key);
    }

    if (masksScan) {
        for (const auto& [name, key] : filesOf(lib, ".feu")) guarded(printMasks, key);
    }

    if (gradientsScan) {
        for (const auto& [name, key] : filesOf(lib, ".feu")) guarded(printGradients, key);
    }

    if (shapesScan) {
        for (const auto& [name, key] : filesOf(lib, ".feu")) guarded(printShapes, key);
    }

    if (check) {
        for (const auto& [name, key] : filesOf(lib, ".feu")) guarded(printMovie, key);
        for (const auto& [name, key] : filesOf(lib, ".ffd")) guarded(printFont, key);
        for (const auto& [name, key] : filesOf(lib, ".fir")) guarded(printManager, key);
    }

    if (!movieArg.empty()) {
        const u32 key = keyOf(lib, movieArg, ".feu");
        if (!key) {
            LOG_ERROR("--movie %s: no such movie", movieArg.c_str());
            return 2;
        }

        guarded(printMovie, key);
        if (tree || draws) {
            std::shared_ptr<const LyN::FIRe::Movie> movie = loadMovie(lib, key);
            LyN::FIRe::Player player(movie, lib);
            player.root().gotoFrame(frame - 1);

            // 60 engine frames a second
            for (f32 t = 0; t + 1e-6f < advance; t += 1.0f / 60.0f) player.advance(1.0f / 60.0f);
            if (!setArg.empty()) LyN::FIRe::applyElementSettings(player.root(), setArg);
            if (tree) printTree(*movie, player.root(), LyN::FIRe::Matrix::identity(), 0);
            if (draws) {
                const LyN::FIRe::Rect& st = movie->stage();
                PrintDevice device(u32((st.xMax - st.xMin) / 20), u32((st.yMax - st.yMin) / 20));
                player.draw(device);
            }
        }
    }

    return failures ? 1 : 0;
}
