// zd_fire <Data dir> [options]: FIRe's files without a window (docs/formats/fire.md).
//
//   --check                 read every .feu, .ffd and .fir in the archives and print what each
//                           holds (the counts tools/zombi/feu.py, ffd.py and fir.py print)
//   --movie <name or key>   one movie, a static view (no scripts): its header and counts, then with
//     --frame N             the root at frame N (1-based) instead of the first
//     --set "path:prop=value,...;..."   movie element properties (FIRe/Movie.h), as ZD_FIRE_SET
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

// What this file holds: one printer per report of the options above (printMovie, printShapes,
// printMasks, printGradients, dumpFills, meshAll, printFont, printManager, printTree), PrintDevice (the
// render device that prints each draw as a line of text), the two script runners (runMovie behind --run
// and --run-swf, runAll behind --run-all) and main, which reads the options and calls them. The golden
// checks (--tess-check, --number-check, --matrix-check, --ramp-check, --ramp) are in FireChecks.cpp.
// Specified by docs/formats/fire.md.
// Was: fire.cpp.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "Gear/Logging/Log.h"
#include "BigFile/Archive.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionNames.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/TextLayout.h"
#include "FIRe/Draw.h"
#include "FIRe/Manager.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/Interface.h"
#include "FIRe/Tessellation/Mesh.h"
#include "FIRe/Tessellation/ShapePaths.h"
#include "FIRe/DisplayList/DisplayObject.h"
#include "Resource/ResourceContainer.h"
#include "Tools/Fire/FireChecks.h"
#include "Gear/Logging/DebugSwitches.h"

namespace {

// Character ids are 16 bits wide: a movie's characters are visited by asking for each possible id
constexpr u32 kCharacterIdCount = 0x10000;

// A morph shape is read at a ratio: 0 is its start shape, 65535 (the whole 16-bit range) its end shape
constexpr u16 kMorphRatioEnd = 65535;

// Glyphs are looked up by 16-bit code point
constexpr u32 kCodePointCount = 0x10000;

// The SWF measures lengths in twips, 20 to the pixel
constexpr i32 kTwipsPerPixel = 20;

// The player's clock runs at the engine's 60 frames a second
constexpr f32 kEngineFrameSeconds = 1.0f / 60.0f;

// A clock loop stops this close to the end, so rounding of the summed frame times can't add a frame
constexpr f32 kClockEpsilon = 1e-6f;

// getTimer counts milliseconds
constexpr f64 kMillisecondsPerSecond = 1000.0;

// A line style's flags word: the 2-bit start cap, join and end cap sit at these shifts
constexpr u32 kLineStartCapShift = 6;
constexpr u32 kLineJoinShift = 4;
constexpr u32 kLineEndCapShift = 8;

// The 16.16 fixed-point one the tessellator's matrices are made in (docs/formats/fire.md 8.7)
constexpr i32 kFixed16One = 65536;

// FNV-1a over 64 bits: the hash --tess-dump prints for each fill's output floats (offset basis, prime)
constexpr u64 kFnv64OffsetBasis = 0xCBF29CE484222325ull;
constexpr u64 kFnv64Prime = 0x100000001B3ull;

// A bounding box starts empty: every minimum above and every maximum below any real coordinate
constexpr f32 kBoundsFarAway = 1e30f;

// UTF-16 surrogates (the trace output's lone surrogates become U+FFFD)
constexpr i32 kHighSurrogateFirst = 0xD800;
constexpr i32 kLowSurrogateFirst = 0xDC00;
constexpr i32 kSurrogateEnd = 0xE000;
constexpr i32 kReplacementCharacter = 0xFFFD;

// The check options (--tess-check ...) are only looked for in argv[1] and argv[2], before the data directory is used
constexpr int kLeadingOptionLimit = 3;

// How many bytes --run-swf reads from the file at a time
constexpr size_t kSwfReadChunkSize = 65536;

// The kinds of MaskCoverage::count (FIRe/Draw.h): a clip without children, an empty record, shapes that draw
constexpr u32 kMaskNoRecord = 0;
constexpr u32 kMaskEmptyRecord = 1;
constexpr u32 kMaskDraws = 2;

// GradientKey::mode (FIRe/Draw.h)
constexpr u8 kGradientModeLinear = 0;
constexpr u8 kGradientModeRadial = 1;
constexpr u8 kGradientModeFocal = 2;

// The turns --tess-all meshes every shape at: the scale (twips to quarter pixels, 0.2 is the stage at 1:1,
// 16.16 0x3333) and the rotation in radians
struct Turn {
    f64 scale;
    f64 angle;
};

//                                  scale, angle
constexpr Turn kTurns[] = {
    {0.2, 0}, {0.1, 0}, {0.6, 0}, {1.7, 0}, {0.2, 0.52}, {0.4, 1.5708}, {0.25, 3.0},
};

std::string lower(std::string text) {
    for (char& character : text) character = char(std::tolower(u8(character)));
    return text;
}

bool endsWith(const std::string& text, const std::string& ending) {
    return text.size() >= ending.size() && text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
}

// Every key whose file name ends with the extension, by name
std::vector<std::pair<std::string, u32>> filesOf(const LyN::BigFile::Library& library, const std::string& extension) {
    std::vector<std::pair<std::string, u32>> files;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (endsWith(lower(entry.name), extension)) files.push_back({entry.name, entry.key});
        }
    }

    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());

    return files;
}

u32 keyOf(const LyN::BigFile::Library& library, const std::string& text, const std::string& extension) {
    char* end = nullptr;
    const u32 asKey = u32(std::strtoul(text.c_str(), &end, 16));
    if (end && *end == 0 && library.find(asKey)) return asKey;

    for (const auto& [name, key] : filesOf(library, extension)) {
        if (lower(name) == lower(text) || lower(name) == lower(text) + extension) return key;
    }

    return 0;
}

std::unique_ptr<LyN::FIRe::Movie> loadMovie(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));

    return LyN::FIRe::Movie::fromResource(LyN::Resource::Resource(std::move(*bytes)));
}

void printMovie(const LyN::BigFile::Library& library, u32 key) {
    auto movie = loadMovie(library, key);
    const LyN::FIRe::Rect& stage = movie->stage();
    size_t sprites = 0;
    size_t shapes = 0;
    size_t texts = 0;
    size_t bitmaps = 0;
    size_t fonts = 0;

    for (u32 id = 0; id < kCharacterIdCount; id++) {
        auto type = movie->typeOf(u16(id));
        if (!type) continue;

        sprites += *type == LyN::FIRe::CharacterType::Sprite;
        shapes += *type == LyN::FIRe::CharacterType::Shape;
        texts += *type == LyN::FIRe::CharacterType::EditText;
        bitmaps += *type == LyN::FIRe::CharacterType::Bitmap;
        fonts += *type == LyN::FIRe::CharacterType::Font;
    }

    std::printf(
        "%08X %-28s SWF %u, stage %gx%g, %g fps, %u frames, %zu tags, %zu sprites, %zu characters, %zu exports, "
        "%zu init actions (%zu shapes, %zu text fields, %zu bitmaps, %zu fonts)\n",
        key, library.nameOf(key).c_str(), movie->version(), (stage.xMax - stage.xMin) / f64(kTwipsPerPixel),
        (stage.yMax - stage.yMin) / f64(kTwipsPerPixel), movie->frameRate(), movie->root().frameCount,
        movie->tagCount(), sprites, movie->characterCount(), movie->exports().size(), movie->initActions().size(),
        shapes, texts, bitmaps, fonts);
}

// What the movie's shapes ask of the tessellator, over every shape character and morph shape
// (at its ends): the fills by kind, the strokes by width, caps, joins and flags, the curves, the
// winding flag (docs/formats/fire.md 8.7)
void printShapes(const LyN::BigFile::Library& library, u32 key) {
    auto movie = loadMovie(library, key);
    size_t shapes = 0;
    size_t edges = 0;
    size_t curves = 0;
    size_t layers = 0;
    size_t winding = 0;
    std::map<std::string, size_t> fills;
    std::map<std::string, size_t> lines;

    auto scan = [&](const LyN::FIRe::Shape& shape) {
        shapes++;
        edges += shape.edges.size();

        for (const LyN::FIRe::Edge& edge : shape.edges) curves += edge.curve;

        layers += shape.layers.size() > 1;
        winding += shape.nonZeroWinding();

        for (const LyN::FIRe::FillStyle& fill : shape.fills) fills[Gear::format("type %#x", fill.type)]++;

        for (const LyN::FIRe::LineStyle& line : shape.lines) {
            const u32 startCap = (line.flags >> kLineStartCapShift) & 3;
            const u32 join = (line.flags >> kLineJoinShift) & 3;
            const u32 endCap = (line.flags >> kLineEndCapShift) & 3;

            lines[Gear::format("width %u v%u flags %#06x (start cap %u, join %u, end cap %u, fill %d)", line.width,
                               shape.version, line.flags, startCap, join, endCap, int(line.hasFill))]++;
        }
    };

    for (u32 id = 0; id < kCharacterIdCount; id++) {
        if (const LyN::FIRe::Shape* shape = movie->shape(u16(id))) scan(*shape);

        if (const LyN::FIRe::MorphShape* morphShape = movie->morphShape(u16(id))) {
            scan(morphShape->at(0));
            scan(morphShape->at(kMorphRatioEnd));
        }
    }

    std::printf("%08X %-24s %zu shapes, %zu edges (%zu curves), %zu with new styles, %zu with the winding flag\n", key,
                library.nameOf(key).c_str(), shapes, edges, curves, layers, winding);

    for (const auto& [fillText, count] : fills) std::printf("    fill %s x %zu\n", fillText.c_str(), count);
    for (const auto& [lineText, count] : lines) std::printf("    line %s x %zu\n", lineText.c_str(), count);
}

// What a movie's masks (the placements with a clip depth) put in the stencil, by the character that
// is the mask: counted over every sprite's frames (docs/formats/fire.md 8.8; the regression's
// coverage counts of the mask paths)
void printMasks(const LyN::BigFile::Library& library, u32 key) {
    auto movie = loadMovie(library, key);
    std::map<std::string, size_t> kinds;
    std::map<u16, std::string> memo;

    std::function<std::string(u16)> kindOf = [&](u16 id) -> std::string {
        if (auto found = memo.find(id); found != memo.end()) return found->second;

        memo[id] = "cycle";
        std::string kind = "missing";

        if (const auto type = movie->typeOf(id)) {
            switch (*type) {
                case LyN::FIRe::CharacterType::Shape:
                    kind = "shape";
                    break;
                case LyN::FIRe::CharacterType::MorphShape:
                    kind = "morph shape";
                    break;
                case LyN::FIRe::CharacterType::EditText:
                    kind = "text field";
                    break;
                case LyN::FIRe::CharacterType::Sprite: {
                    std::set<u16> placed;

                    for (const auto& frame : movie->sprite(id)->frames) {
                        for (const LyN::FIRe::ControlTag& tag : frame) {
                            if (const auto* placement = std::get_if<LyN::FIRe::PlaceObject>(&tag)) {
                                if (placement->character) placed.insert(*placement->character);
                            }
                        }
                    }

                    kind = "sprite without children (no record)";
                    bool draws = false;

                    for (u16 child : placed) {
                        const std::string childKind = kindOf(child);
                        draws |= childKind == "shape" || childKind == "morph shape" || childKind == "text field" ||
                                 childKind == "sprite that draws";
                    }

                    if (!placed.empty()) {
                        kind = draws ? "sprite that draws" : "sprite with children, none draws (empty record)";
                    }

                    break;
                }
                default:
                    kind = "other";
                    break;
            }
        }

        return memo[id] = kind;
    };

    auto walk = [&](const LyN::FIRe::SpriteDef& sprite) {
        for (const auto& frame : sprite.frames) {
            for (const LyN::FIRe::ControlTag& tag : frame) {
                if (const auto* placement = std::get_if<LyN::FIRe::PlaceObject>(&tag)) {
                    if (placement->clipDepth && *placement->clipDepth) {
                        kinds[placement->character ? kindOf(*placement->character) : "move"]++;
                    }
                }
            }
        }
    };

    walk(movie->root());

    for (u32 id = 0; id < kCharacterIdCount; id++) {
        if (const LyN::FIRe::SpriteDef* sprite = movie->sprite(u16(id))) walk(*sprite);
    }

    std::printf("%08X %-24s", key, library.nameOf(key).c_str());
    if (kinds.empty()) std::printf(" no masks");
    std::printf("\n");

    for (const auto& [kind, count] : kinds) std::printf("    mask %s x %zu\n", kind.c_str(), count);
}

// The gradient fills of a movie's shapes: the stops, the kind, the spread and interpolation bits the
// SWF carries (FIRe reads neither), the texture made of them (FIRe/Draw.h); FIRe's own
// gradient characters (tag 250) beside them (docs/formats/fire.md 8.9)
void printGradients(const LyN::BigFile::Library& library, u32 key) {
    auto movie = loadMovie(library, key);
    std::string report;
    size_t fills = 0;
    size_t tag250 = 0;

    auto scan = [&](const LyN::FIRe::Shape& shape, u32 id) {
        for (size_t i = 0; i < shape.fills.size(); i++) {
            const LyN::FIRe::FillStyle& fill = shape.fills[i];
            if (!fill.isGradient()) continue;

            fills++;
            LyN::FIRe::GradientKey gradientKey;
            const size_t stopCount = std::min<size_t>(fill.gradient.records.size(), LyN::FIRe::GradientKey::kMaxStops);
            gradientKey.count = u8(stopCount);

            // the mode: linear, radial or (anything else) focal (a chain of ternaries: an if chain compiles to
            // other instructions)
            gradientKey.mode = fill.type == LyN::FIRe::FillStyle::kLinearGradient   ? kGradientModeLinear
                               : fill.type == LyN::FIRe::FillStyle::kRadialGradient ? kGradientModeRadial
                                                                                    : kGradientModeFocal;

            std::string stops;

            for (size_t j = 0; j < stopCount; j++) {
                const LyN::FIRe::GradientRecord& record = fill.gradient.records[j];
                gradientKey.ratio[j] = record.ratio;
                gradientKey.rgba[j][0] = record.color.r;
                gradientKey.rgba[j][1] = record.color.g;
                gradientKey.rgba[j][2] = record.color.b;
                gradientKey.rgba[j][3] = record.color.a;
                stops += Gear::format(" %u:%02X%02X%02X%02X", record.ratio, record.color.r, record.color.g,
                                      record.color.b, record.color.a);
            }

            u32 rampWidth = 0;
            u32 rampHeight = 0;
            if (stopCount > 1) LyN::FIRe::gradientRampSize(gradientKey, rampWidth, rampHeight);

            report += Gear::format(
                "    shape %u v%u fill %zu: type %#x, spread %u, interpolation %u, %zu stops%s -> %s%ux%u\n", id,
                shape.version, i + 1, fill.type, fill.gradient.spreadMode, fill.gradient.interpolationMode,
                fill.gradient.records.size(), stops.c_str(), stopCount > 1 ? "" : "a solid colour ", rampWidth,
                rampHeight);
        }
    };

    for (u32 id = 0; id < kCharacterIdCount; id++) {
        if (const LyN::FIRe::Shape* shape = movie->shape(u16(id))) scan(*shape, id);

        if (const LyN::FIRe::GradientDef* gradient = movie->gradient(u16(id))) {
            tag250++;
            std::string stops;

            for (const LyN::FIRe::GradientRecord& record : gradient->stops) {
                stops += Gear::format(" %u:%02X%02X%02X%02X", record.ratio, record.color.r, record.color.g,
                                      record.color.b, record.color.a);
            }

            report += Gear::format("    tag 250 character %u: flags %#x,%s\n", id, gradient->flags, stops.c_str());
        }
    }

    std::printf("%08X %-24s %zu gradient fills, %zu tag 250 characters\n%s", key, library.nameOf(key).c_str(), fills,
                tag250, report.c_str());
}

// The 16.16 scale --tess-dump tessellates at (its argument)
u32 g_dumpScale = 0;

// The fills of every shape (and morph shape ends) of a movie as the tessellator takes them, with what it
// makes of them at a scale, in the format of tools/fire_tess_golden.txt: `tools/fire_tess_golden.py
// --check-dump` runs the exe's code on the same paths. For checking against the shipped movies' shapes;
// the output holds the game's vector art and stays out of the repository.
void dumpFills(const LyN::BigFile::Library& library, u32 key) {
    auto movie = loadMovie(library, key);

    auto dump = [&](const LyN::FIRe::Shape& shape) {
        const LyN::FIRe::Tessellation::ShapePaths shapePaths = LyN::FIRe::Tessellation::buildShapePaths(shape);
        const auto output = LyN::FIRe::Tessellation::tessellateFills(shapePaths.records, g_dumpScale);
        std::printf("fills %u %zu\n", g_dumpScale, shapePaths.records.size());

        for (const LyN::FIRe::Tessellation::FillPaths& fillPaths : shapePaths.records) {
            std::printf("fill %u %zu\n", fillPaths.flags, fillPaths.paths.size());

            for (const LyN::FIRe::Tessellation::Path& path : fillPaths.paths) {
                std::printf("path %zu %d %d", path.nodes.size() + 1, path.x0, path.y0);

                for (const LyN::FIRe::Tessellation::PathNode& node : path.nodes) {
                    std::printf(" %d %d %d %d", node.cx, node.cy, node.ex, node.ey);
                }

                std::printf("\n");
            }
        }

        for (const std::vector<f32>& floats : output) {
            if (floats.empty()) continue;

            // FNV-1a over the bytes of the floats' bits, low byte first
            u64 hash = kFnv64OffsetBasis;

            for (f32 value : floats) {
                u32 bits;
                std::memcpy(&bits, &value, 4);

                for (int i = 0; i < 4; i++) {
                    hash ^= (bits >> (8 * i)) & 0xFF;
                    hash *= kFnv64Prime;
                }
            }

            std::printf("out %zu %016llx\n", floats.size(), (unsigned long long)hash);
        }
    };

    for (u32 id = 0; id < kCharacterIdCount; id++) {
        if (const LyN::FIRe::Shape* shape = movie->shape(u16(id))) dump(*shape);

        if (const LyN::FIRe::MorphShape* morphShape = movie->morphShape(u16(id))) {
            dump(morphShape->at(0));
            dump(morphShape->at(kMorphRatioEnd));
        }
    }
}

// Every shape and morph shape of a movie meshed as if drawn at a few scales and turns (twips to quarter
// pixels: the stage at 1:1 is 0.2, 16.16 0x3333), whether or not the timelines place it: the
// tessellator's branches the movie can ask for (--tess-coverage prints them)
void meshAll(const LyN::BigFile::Library& library, u32 key) {
    auto movie = loadMovie(library, key);
    size_t shapes = 0;

    auto mesh = [&](const LyN::FIRe::Shape& shape) {
        shapes++;
        LyN::FIRe::ShapeMeshes meshes(shape);

        for (const Turn& turn : kTurns) {
            const f64 cosine = std::cos(turn.angle);
            const f64 sine = std::sin(turn.angle);

            // the 2x2 matrix (a, b, c, d) of the turn at the scale, in 16.16
            const i32 matrix[4] = {
                i32(std::lround(cosine * turn.scale * kFixed16One)),
                i32(std::lround(sine * turn.scale * kFixed16One)),
                i32(std::lround(-sine * turn.scale * kFixed16One)),
                i32(std::lround(cosine * turn.scale * kFixed16One)),
            };

            meshes.at(matrix);
        }
    };

    for (u32 id = 0; id < kCharacterIdCount; id++) {
        if (const LyN::FIRe::Shape* shape = movie->shape(u16(id))) mesh(*shape);

        if (const LyN::FIRe::MorphShape* morphShape = movie->morphShape(u16(id))) {
            mesh(morphShape->at(0));
            mesh(morphShape->at(kMorphRatioEnd));
        }
    }

    std::printf("%08X %-24s %zu shapes meshed\n", key, library.nameOf(key).c_str(), shapes);
}

void printFont(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError("not in the archives");

    auto font = LyN::FIRe::Font::fromResource(LyN::Resource::Resource(std::move(*bytes)));
    size_t rotated = 0;

    for (u32 codePoint = 0; codePoint < kCodePointCount; codePoint++) {
        if (const LyN::FIRe::Glyph* glyph = font->glyph(codePoint)) rotated += glyph->rotated();
    }

    std::printf("%08X %-36s font '%s' flags %#04x, %zu glyphs (%zu turned), ascent %u descent %u leading %d, pages",
                key, library.nameOf(key).c_str(), font->name().c_str(), font->flags(), font->glyphCount(), rotated,
                font->ascent(), font->descent(), font->leading());

    for (u32 page : font->pages()) std::printf(" %08X", page);

    std::printf("\n");
}

void printManager(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError("not in the archives");

    const LyN::FIRe::ManagerFile manager = LyN::FIRe::parseManager(LyN::Resource::Resource(std::move(*bytes)));
    std::printf("%08X %s: %zu movies, %zu players\n", key, library.nameOf(key).c_str(), manager.movies.size(),
                manager.players.size());

    for (size_t i = 0; i < manager.movies.size(); i++) {
        std::printf("  movie %zu: %08X %s flags %#x value %u\n", i, manager.movies[i].key,
                    library.nameOf(manager.movies[i].key).c_str(), manager.movies[i].flags, manager.movies[i].value);
    }

    for (size_t i = 0; i < manager.players.size(); i++) {
        std::printf("  player %zu '%s': movie %08X %s screen %u (%#x, %u)\n", i, manager.players[i].name.c_str(),
                    manager.players[i].movieKey, library.nameOf(manager.players[i].movieKey).c_str(),
                    manager.players[i].screen, manager.players[i].a, manager.players[i].b);
    }
}

const char* kindName(LyN::FIRe::DisplayObject::Kind kind) {
    switch (kind) {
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

// One line for the object, then its children (clips only) one level deeper
void printTree(const LyN::FIRe::Movie& movie, const LyN::FIRe::DisplayObject& displayObject,
               const LyN::FIRe::Matrix& parentMatrix, int indent) {
    const LyN::FIRe::Matrix matrix = parentMatrix * displayObject.matrix();
    const LyN::FIRe::ColorTransform& colorTransform = displayObject.colorTransform();

    std::printf("%*sd%u %s #%u", indent * 2, "", displayObject.depth(), kindName(displayObject.kind()),
                displayObject.characterId());

    const std::string exportName = movie.exportName(displayObject.characterId());
    if (!exportName.empty()) std::printf(" '%s'", exportName.c_str());
    if (!displayObject.name().empty()) std::printf(" name=%s", displayObject.name().c_str());

    std::printf(" at (%.2f, %.2f) m=(%.3f %.3f %.3f %.3f)", matrix.tx / f64(kTwipsPerPixel),
                matrix.ty / f64(kTwipsPerPixel), matrix.aReal(), matrix.bReal(), matrix.cReal(), matrix.dReal());

    if (!colorTransform.isIdentity()) {
        std::printf(" cx=(%d %d %d %d | %d %d %d %d)", colorTransform.mult[0], colorTransform.mult[1],
                    colorTransform.mult[2], colorTransform.mult[3], colorTransform.add[0], colorTransform.add[1],
                    colorTransform.add[2], colorTransform.add[3]);
    }

    if (displayObject.clipDepth()) std::printf(" clip=%u", displayObject.clipDepth());
    if (displayObject.blendMode()) std::printf(" blend=%u", displayObject.blendMode());
    if (!displayObject.visible()) std::printf(" hidden");

    if (displayObject.kind() == LyN::FIRe::DisplayObject::Kind::MovieClip) {
        const auto& clip = static_cast<const LyN::FIRe::MovieClip&>(displayObject);
        std::printf(" frame %u/%u", clip.currentFrame() + 1, clip.frameCount());
    }

    if (displayObject.kind() == LyN::FIRe::DisplayObject::Kind::TextField) {
        std::printf(" text=\"%s\"", static_cast<const LyN::FIRe::TextField&>(displayObject).text().c_str());
    }

    std::printf("\n");

    if (displayObject.kind() == LyN::FIRe::DisplayObject::Kind::MovieClip) {
        for (const auto& [depth, child] : static_cast<const LyN::FIRe::MovieClip&>(displayObject).children()) {
            printTree(movie, *child, matrix, indent + 1);
        }
    }
}

// The render device as text: each draw's state and its vertices' bounds on the display, the
// stage's size (pixels)
class PrintDevice : public LyN::FIRe::RenderDevice {
public:
    PrintDevice(u32 width, u32 height) : width_(width), height_(height) {
        // ZD_FIRE_DISPLAY=WxH: the display the stage is fitted to (the game's is 800 x 450, 0x4C1620),
        // not the stage's size
        if (const char* text = Gear::switchGet("ZD_FIRE_DISPLAY")) {
            unsigned displayWidth = 0;
            unsigned displayHeight = 0;

            if (std::sscanf(text, "%ux%u", &displayWidth, &displayHeight) == 2) {
                width_ = displayWidth;
                height_ = displayHeight;
            }
        }
    }

    void displaySize(u32& width, u32& height) const override {
        width = width_;
        height = height_;
    }

    void beginDisplay() override { std::printf("display %ux%u\n", width_, height_); }

    void drawTriangles(const LyN::FIRe::DrawState& state, LyN::FIRe::VertexFormat format, const void* vertices,
                       u32 count) override {
        // how many floats one vertex takes in the format (FIRe/Interface.h): x y, then u v, then a colour
        // (a chain of ternaries: an if chain compiles to other instructions)
        const u32 stride = format == LyN::FIRe::VertexFormat::XY        ? 2
                           : format == LyN::FIRe::VertexFormat::XYUV    ? 4
                           : format == LyN::FIRe::VertexFormat::XYColor ? 3
                                                                        : 5;
        const f32* floats = static_cast<const f32*>(vertices);

        // the bounds of the vertices on the display (x, y) and of their texture coordinates (u, v)
        f32 minX = kBoundsFarAway;
        f32 minY = kBoundsFarAway;
        f32 maxX = -kBoundsFarAway;
        f32 maxY = -kBoundsFarAway;
        f32 minU = kBoundsFarAway;
        f32 minV = kBoundsFarAway;
        f32 maxU = -kBoundsFarAway;
        f32 maxV = -kBoundsFarAway;

        for (u32 i = 0; i < count; i++) {
            f32 x, y;
            state.matrix.apply(floats[i * stride], floats[i * stride + 1], x, y);

            minX = std::min(minX, x);
            minY = std::min(minY, y);
            maxX = std::max(maxX, x);
            maxY = std::max(maxY, y);

            if (stride >= 4) {
                minU = std::min(minU, floats[i * stride + 2]);
                maxU = std::max(maxU, floats[i * stride + 2]);
                minV = std::min(minV, floats[i * stride + 3]);
                maxV = std::max(maxV, floats[i * stride + 3]);
            }
        }

        std::printf(
            "%sdraw %u verts fmt %u (%.2f, %.2f)-(%.2f, %.2f) colour (%.3f %.3f %.3f %.3f) mult (%.3f %.3f %.3f %.3f) "
            "add (%.3f %.3f %.3f %.3f)",
            pad().c_str(), count, unsigned(format), minX, minY, maxX, maxY, state.color[0], state.color[1],
            state.color[2], state.color[3], state.mult[0], state.mult[1], state.mult[2], state.mult[3], state.add[0],
            state.add[1], state.add[2], state.add[3]);

        if (state.texture) {
            std::printf(" tex %08X%s%s%s", state.texture, state.textureBc4 ? " bc4" : "", state.smooth ? " smooth" : "",
                        state.repeat ? " repeat" : "");
        }

        if (state.ramp) {
            std::printf(" ramp %ux%u %016llx%s%s", state.ramp->width, state.ramp->height,
                        (unsigned long long)state.ramp->id, state.smooth ? " smooth" : "",
                        state.repeat ? " repeat" : "");
        }

        if (stride >= 4 && (state.texture || state.ramp)) {
            std::printf(" uv (%.4f, %.4f)-(%.4f, %.4f)", minU, minV, maxU, maxV);
        }

        if (state.blend != LyN::FIRe::BlendMode::Normal) std::printf(" blend %u", unsigned(state.blend));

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
    // the draws inside a mask are indented
    std::string pad() const { return masked_ ? "  " : ""; }

    u32 width_;
    u32 height_;
    bool masked_ = false;
};

std::string valueText(LyN::FIRe::ActionScript::Runtime& runtime, const LyN::FIRe::ActionScript::Value& value) {
    using ValueType = LyN::FIRe::ActionScript::Value::Type;

    switch (value.type()) {
        case ValueType::String:
            return "\"" + value.string() + "\"";
        case ValueType::Object: {
            LyN::FIRe::ActionScript::Object* object = value.object();

            if (object->cls() == LyN::FIRe::ActionScript::Object::Class::Stage) {
                auto* stageObject = static_cast<LyN::FIRe::ActionScript::StageObject*>(object);

                return stageObject->display()
                           ? "[clip " + LyN::FIRe::ActionScript::displayPath(*stageObject->display()) + "]"
                           : "[removed clip]";
            }

            return object->isFunction() ? "[function]" : "[object]";
        }
        default:
            return runtime.toString(value);
    }
}

// A trace line as Flash's log has it: each CR a line break, a lone surrogate U+FFFD
std::string flashTraceLine(const std::string& text) {
    std::u16string utf16 = LyN::FIRe::ActionScript::toUtf16(text);

    for (size_t k = 0; k < utf16.size(); k++) {
        const bool high = utf16[k] >= kHighSurrogateFirst && utf16[k] < kLowSurrogateFirst;
        const bool low = utf16[k] >= kLowSurrogateFirst && utf16[k] < kSurrogateEnd;

        if (high && k + 1 < utf16.size() && utf16[k + 1] >= kLowSurrogateFirst && utf16[k + 1] < kSurrogateEnd) {
            // a surrogate pair stays as it is
            k++;
        } else if (high || low) {
            utf16[k] = kReplacementCharacter;
        } else if (utf16[k] == '\r') {
            utf16[k] = '\n';
        }
    }

    return LyN::FIRe::ActionScript::toUtf8(utf16);
}

// --run: the movie with its scripts, the steps in order (argv[argIndex ...]). One function holding the
// list of steps, as the option list of a tool's main does
int runMovie(const LyN::BigFile::Library& library, std::shared_ptr<const LyN::FIRe::Movie> movie, int argc, char** argv,
             int argIndex, bool flashTrace) {
    bool wallClock = false;

    for (int k = argIndex; k < argc; k++) {
        if (std::string(argv[k]) == "--wallclock") wallClock = true;
    }

    LyN::FIRe::Player player(movie, library, "English", true, [&](LyN::FIRe::ActionScript::Runtime& runtime) {
        if (flashTrace) {
            runtime.setTraceSink([](const std::string& text) { std::printf("%s\n", flashTraceLine(text).c_str()); });
        } else {
            runtime.setTraceSink([](const std::string& text) { std::printf("trace: %s\n", text.c_str()); });
        }

        runtime.flashTrace = flashTrace;
    });

    player.useEngineClock(!wallClock);
    LyN::FIRe::ActionScript::Runtime& runtime = *player.runtime();

    player.setFsCommand2Handler([&player](const std::string& command, const std::vector<std::string>& arguments) {
        std::printf("frame %u: fscommand2 %s", player.framesRun(), command.c_str());
        for (const std::string& argument : arguments) std::printf(" \"%s\"", argument.c_str());
        std::printf("\n");
    });

    std::printf("loaded: %zu objects, %zu errors\n", runtime.heap().size(), runtime.errorCount());
    const f32 dt = kEngineFrameSeconds;

    for (; argIndex < argc; argIndex++) {
        const std::string step = argv[argIndex];

        // the step's value: the next argument
        auto value = [&]() -> std::string {
            if (argIndex + 1 >= argc) {
                LOG_ERROR(Gear::Module::Fire, "%s needs a value", step.c_str());
                std::exit(2);
            }

            return argv[++argIndex];
        };

        if (step == "--frames") {
            const u32 frameCount = u32(std::max(0, std::atoi(value().c_str())));
            const u32 target = player.framesRun() + frameCount;

            while (player.framesRun() < target) player.advance(dt);

            std::printf("frame %u (%.3f s, getTimer %u)\n", player.framesRun(),
                        player.timerMs() / kMillisecondsPerSecond, player.timerMs());
        } else if (step == "--seconds") {
            const f32 seconds = f32(std::atof(value().c_str()));

            for (f32 elapsed = 0; elapsed + kClockEpsilon < seconds; elapsed += dt) player.advance(dt);

            std::printf("frame %u (%.3f s, getTimer %u)\n", player.framesRun(),
                        player.timerMs() / kMillisecondsPerSecond, player.timerMs());
        } else if (step == "--event") {
            const std::string name = value();
            std::vector<std::string> arguments;

            // '' stands for an empty argument (for scripts that can't pass one)
            while (argIndex + 1 < argc && std::string(argv[argIndex + 1]).rfind("--", 0) != 0) {
                const std::string argument = argv[++argIndex];
                arguments.push_back(argument == "''" ? std::string() : argument);
            }

            const bool sent = player.event(name, arguments);
            std::printf("frame %u: event %s(", player.framesRun(), name.c_str());

            for (size_t k = 0; k < arguments.size(); k++) {
                std::printf("%s\"%s\"", k ? ", " : "", arguments[k].c_str());
            }

            std::printf(") %s\n", sent ? "sent" : "no listener");
        } else if (step == "--pointer") {
            // FIRe's mouse feed (docs/formats/fire.md 8.12): a move / press / release at the pointer area's x y
            const std::string kind = value();
            const i32 x = std::atoi(value().c_str());
            const i32 y = std::atoi(value().c_str());

            const LyN::FIRe::Player::PointerEvent pointerEvent =
                kind == "press"     ? LyN::FIRe::Player::PointerEvent::Press
                : kind == "release" ? LyN::FIRe::Player::PointerEvent::Release
                                    : LyN::FIRe::Player::PointerEvent::Move;

            const bool accepted = player.pointerEvent(pointerEvent, x, y);

            std::printf("frame %u: pointer %s %d,%d %s\n", player.framesRun(), kind.c_str(), x, y,
                        accepted ? "sent" : "refused");
        } else if (step == "--set") {
            LyN::FIRe::applyElementSettings(player.root(), value());
        } else if (step == "--tree") {
            LyN::FIRe::DisplayObject* from = &player.root();

            if (argIndex + 1 < argc && std::string(argv[argIndex + 1]).rfind("--", 0) != 0) {
                const std::string path = argv[++argIndex];
                from = player.root().find(path);

                if (!from) {
                    std::printf("tree %s: no such instance\n", path.c_str());
                    continue;
                }
            }

            // the matrix down to `from`
            std::vector<const LyN::FIRe::DisplayObject*> ancestors;
            for (const LyN::FIRe::DisplayObject* ancestor = from->parent(); ancestor; ancestor = ancestor->parent()) {
                ancestors.push_back(ancestor);
            }

            LyN::FIRe::Matrix matrix;
            for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) matrix = matrix * (*it)->matrix();

            std::printf("tree at frame %u:\n", player.framesRun());
            printTree(*movie, *from, matrix, 0);
        } else if (step == "--draws") {
            const LyN::FIRe::Rect& stage = movie->stage();
            PrintDevice device(u32((stage.xMax - stage.xMin) / kTwipsPerPixel),
                               u32((stage.yMax - stage.yMin) / kTwipsPerPixel));

            player.draw(device);
        } else if (step == "--get") {
            const std::string path = value();
            const size_t dot = path.find_last_of('.');
            LyN::FIRe::DisplayObject* displayObject =
                dot == std::string::npos ? &player.root() : player.root().find(path.substr(0, dot));
            const std::string name = dot == std::string::npos ? path : path.substr(dot + 1);

            if (!displayObject) {
                std::printf("get %s: no such instance\n", path.c_str());
                continue;
            }

            LyN::FIRe::ActionScript::Value member =
                LyN::FIRe::ActionScript::objectOf(runtime, displayObject).object()->get(runtime, name);
            std::printf("get %s = %s\n", path.c_str(), valueText(runtime, member).c_str());
        } else if (step == "--call") {
            // PATH.method [args...]: a script method of the instance at PATH called from outside
            // (numbers and strings as the arguments), its answer printed
            const std::string path = value();
            std::vector<std::string> callArguments;

            while (argIndex + 1 < argc && std::string(argv[argIndex + 1]).rfind("--", 0) != 0) {
                const std::string argument = argv[++argIndex];
                callArguments.push_back(argument == "''" ? std::string() : argument);
            }

            std::string answer;

            if (player.callMethod(path, callArguments, answer)) {
                std::printf("call %s = %s\n", path.c_str(), answer.c_str());
            } else {
                std::printf("call %s: no such instance\n", path.c_str());
            }
        } else if (step == "--events") {
            for (const auto& [name, listenerCount] : runtime.extendedEvents().events()) {
                std::printf("listens to %s (%zu)\n", name.c_str(), listenerCount);
            }
        } else if (step == "--wallclock") {
            // read before the steps run (it picks the clock)
        } else {
            LOG_ERROR(Gear::Module::Fire, "--run: unknown step %s", step.c_str());
            return 2;
        }
    }

    std::printf("script errors: %zu\n", runtime.errorCount());
    for (const std::string& message : runtime.errorMessages()) std::printf("  %s\n", message.c_str());

    return 0;
}

// --run-all: each movie's scripts for some frames, what they made and the errors they hit
int runAll(const LyN::BigFile::Library& library, u32 frames) {
    int failures = 0;

    for (const auto& [name, key] : filesOf(library, ".feu")) {
        try {
            std::shared_ptr<const LyN::FIRe::Movie> movie = loadMovie(library, key);
            LyN::FIRe::Player player(movie, library, "English", true);
            player.useEngineClock(true);
            LyN::FIRe::ActionScript::Runtime& runtime = *player.runtime();
            const size_t loadErrors = runtime.errorCount();

            while (player.framesRun() < frames) player.advance(kEngineFrameSeconds);

            std::printf("%08X %-28s %u frames: %zu objects, listens to %zu events, %zu script errors (%zu at load)\n",
                        key, name.c_str(), player.framesRun(), runtime.heap().size(),
                        runtime.extendedEvents().events().size(), runtime.errorCount(), loadErrors);

            for (const std::string& message : runtime.errorMessages()) std::printf("  %s\n", message.c_str());
        } catch (const std::exception& error) {
            std::printf("%08X %s: FAILED: %s\n", key, name.c_str(), error.what());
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
    for (int i = 1; i + 1 < argc && i < kLeadingOptionLimit; i++) {
        if (std::string(argv[i]) == "--tess-check") return Host::Tools::fireTessCheck(argv[i + 1]);
    }

    // FIRe's number arithmetic and conversions against the exe's: no data needed (docs/formats/fire.md 8.11)
    for (int i = 1; i + 1 < argc && i < kLeadingOptionLimit; i++) {
        if (std::string(argv[i]) == "--number-check") return Host::Tools::fireNumberCheck(argv[i + 1]);
    }

    // FIRe's 16.16 matrices against the exe's: no data needed (docs/formats/fire.md 8.13)
    for (int i = 1; i + 1 < argc && i < kLeadingOptionLimit; i++) {
        if (std::string(argv[i]) == "--matrix-check") return Host::Tools::fireMatrixCheck(argv[i + 1]);
    }

    // FIRe's gradient ramp against the exe's, and one ramp printed (docs/formats/fire.md 8.9)
    for (int i = 1; i + 1 < argc && i < kLeadingOptionLimit; i++) {
        if (std::string(argv[i]) == "--ramp-check") return Host::Tools::fireRampCheck(argv[i + 1]);
        if (std::string(argv[i]) == "--ramp") return Host::Tools::fireRampPrint(argc - i - 1, argv + i + 1);
    }

    // the tessellator's branches reached, printed when the run ends
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "--tess-coverage") {
            std::atexit([] {
                std::printf("tessellator branches reached:\n%s",
                            LyN::FIRe::Tessellation::coverage().describe().c_str());
            });
        }
    }

    // the actions and natives the run's scripts reached, printed when it ends (docs/formats/fire.md 8.10)
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "--as-coverage") {
            LyN::FIRe::ActionScript::coverage().enabled = true;
            std::atexit([] { std::printf("%s", LyN::FIRe::ActionScript::describeCoverage().c_str()); });
        }
    }

    // the masks the draws met, by what they put in the stencil
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "--mask-coverage") {
            std::atexit([] {
                const LyN::FIRe::MaskCoverage& coverage = LyN::FIRe::maskCoverage();
                std::printf("masks met: %llu without a record, %llu empty, %llu that draw\n",
                            (unsigned long long)coverage.count[kMaskNoRecord],
                            (unsigned long long)coverage.count[kMaskEmptyRecord],
                            (unsigned long long)coverage.count[kMaskDraws]);
            });
        }
    }

    LyN::BigFile::Library library(argv[1]);
    bool check = false;
    bool tree = false;
    bool draws = false;
    bool masksScan = false;
    bool gradientsScan = false;
    bool shapesScan = false;
    bool meshScan = false;
    bool dumpScan = false;
    std::string movieArg;
    std::string setArg;
    u32 frame = 1;
    f32 advanceSeconds = 0;

    for (int i = 2; i < argc; i++) {
        const std::string option = argv[i];

        // the option's value: the next argument
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                LOG_ERROR(Gear::Module::Fire, "%s needs a value", option.c_str());
                std::exit(2);
            }

            return argv[++i];
        };

        if (option == "--run-all") return runAll(library, u32(std::max(0, std::atoi(value().c_str()))));

        if (option == "--run") {
            const std::string name = value();
            const u32 key = keyOf(library, name, ".feu");

            if (!key) {
                LOG_ERROR(Gear::Module::Fire, "--run %s: no such movie", name.c_str());
                return 2;
            }

            try {
                return runMovie(library, loadMovie(library, key), argc, argv, i + 1, false);
            } catch (const std::exception& error) {
                std::printf("%08X: FAILED: %s\n", key, error.what());
                return 1;
            }
        }

        if (option == "--run-swf") {
            const std::string path = value();
            std::FILE* file = std::fopen(path.c_str(), "rb");

            if (!file) {
                LOG_ERROR(Gear::Module::Fire, "--run-swf %s: can't open", path.c_str());
                return 2;
            }

            std::vector<u8> bytes;
            u8 chunk[kSwfReadChunkSize];

            for (size_t bytesRead; (bytesRead = std::fread(chunk, 1, sizeof chunk, file)) > 0;) {
                bytes.insert(bytes.end(), chunk, chunk + bytesRead);
            }

            std::fclose(file);

            try {
                return runMovie(library, std::make_shared<LyN::FIRe::Movie>(std::move(bytes)), argc, argv, i + 1, true);
            } catch (const std::exception& error) {
                std::printf("%s: FAILED: %s\n", path.c_str(), error.what());
                return 1;
            }
        }

        if (option == "--check") {
            check = true;
        } else if (option == "--movie") {
            movieArg = value();
        } else if (option == "--frame") {
            frame = u32(std::max(1, std::atoi(value().c_str())));
        } else if (option == "--set") {
            setArg = value();
        } else if (option == "--advance") {
            advanceSeconds = f32(std::atof(value().c_str()));
        } else if (option == "--tree") {
            tree = true;
        } else if (option == "--draws") {
            draws = true;
        } else if (option == "--shapes") {
            shapesScan = true;
        } else if (option == "--masks") {
            masksScan = true;
        } else if (option == "--mask-coverage" || option == "--as-coverage") {
            // handled before the loop (they only switch counting on)
        } else if (option == "--gradients") {
            gradientsScan = true;
        } else if (option == "--tess-all") {
            meshScan = true;
        } else if (option == "--tess-dump") {
            g_dumpScale = u32(std::strtoul(value().c_str(), nullptr, 0));
            dumpScan = true;
        } else if (option == "--tess-coverage") {
            // handled before the loop (it only switches counting on)
        } else {
            LOG_ERROR(Gear::Module::Fire, "unknown option %s", option.c_str());
            return 2;
        }
    }

    // runs one printer over one file, counting the ones that throw
    int failures = 0;
    auto guarded = [&](auto printer, u32 key) {
        try {
            printer(library, key);
        } catch (const std::exception& error) {
            std::printf("%08X %s: FAILED: %s\n", key, library.nameOf(key).c_str(), error.what());
            failures++;
        }
    };

    if (dumpScan) {
        for (const auto& [name, key] : filesOf(library, ".feu")) guarded(dumpFills, key);
    }

    if (meshScan) {
        for (const auto& [name, key] : filesOf(library, ".feu")) guarded(meshAll, key);
    }

    if (masksScan) {
        for (const auto& [name, key] : filesOf(library, ".feu")) guarded(printMasks, key);
    }

    if (gradientsScan) {
        for (const auto& [name, key] : filesOf(library, ".feu")) guarded(printGradients, key);
    }

    if (shapesScan) {
        for (const auto& [name, key] : filesOf(library, ".feu")) guarded(printShapes, key);
    }

    if (check) {
        for (const auto& [name, key] : filesOf(library, ".feu")) guarded(printMovie, key);
        for (const auto& [name, key] : filesOf(library, ".ffd")) guarded(printFont, key);
        for (const auto& [name, key] : filesOf(library, ".fir")) guarded(printManager, key);
    }

    if (!movieArg.empty()) {
        const u32 key = keyOf(library, movieArg, ".feu");

        if (!key) {
            LOG_ERROR(Gear::Module::Fire, "--movie %s: no such movie", movieArg.c_str());
            return 2;
        }

        guarded(printMovie, key);

        if (tree || draws) {
            std::shared_ptr<const LyN::FIRe::Movie> movie = loadMovie(library, key);
            LyN::FIRe::Player player(movie, library);
            player.root().gotoFrame(frame - 1);

            // 60 engine frames a second
            for (f32 elapsed = 0; elapsed + kClockEpsilon < advanceSeconds; elapsed += kEngineFrameSeconds) {
                player.advance(kEngineFrameSeconds);
            }

            if (!setArg.empty()) LyN::FIRe::applyElementSettings(player.root(), setArg);
            if (tree) printTree(*movie, player.root(), LyN::FIRe::Matrix::identity(), 0);

            if (draws) {
                const LyN::FIRe::Rect& stage = movie->stage();
                PrintDevice device(u32((stage.xMax - stage.xMin) / kTwipsPerPixel),
                                   u32((stage.yMax - stage.yMin) / kTwipsPerPixel));

                player.draw(device);
            }
        }
    }

    return failures ? 1 : 0;
}
