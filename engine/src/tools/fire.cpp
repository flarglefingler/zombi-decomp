// zd_fire <Data dir> [options]: FIRe's files without a window (docs/formats/fire.md).
//
//   --check                 read every .feu, .ffd and .fir in the archives and print what each
//                           holds (the counts tools/zombi/feu.py, ffd.py and fir.py print)
//   --movie <name or key>   one movie: its header and counts, then with
//     --frame N             the root at frame N (1-based) instead of the first
//     --set "path:prop=value,...;..."   movie element properties (fire/movie_element.h), as ZD_FIRE_SET
//     --advance seconds     the player's clock run that long first, at 60 engine frames a second
//                           (the timelines play; no scripts)
//     --tree                the display list: every instance with its depth, name, character,
//                           place on the stage (pixels), matrix and colour transform
//     --draws               what the player hands the render device, draw by draw, for a display
//                           of the stage's size

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "big/archive.h"
#include "core/log.h"
#include "fire/font.h"
#include "fire/manager.h"
#include "fire/movie.h"
#include "fire/movie_clip.h"
#include "fire/movie_element.h"
#include "fire/player.h"
#include "fire/render_device.h"
#include "fire/text_field.h"
#include "res/resource.h"

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(u8(c)));
    return s;
}

bool endsWith(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// Every key whose file name ends with the extension, by name
std::vector<std::pair<std::string, u32>> filesOf(const big::Library& lib, const std::string& ext) {
    std::vector<std::pair<std::string, u32>> out;
    for (const auto& a : lib.archives())
        for (const big::Entry& e : a->entries())
            if (endsWith(lower(e.name), ext)) out.push_back({e.name, e.key});
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

u32 keyOf(const big::Library& lib, const std::string& text, const std::string& ext) {
    char* end = nullptr;
    const u32 asKey = u32(std::strtoul(text.c_str(), &end, 16));
    if (end && *end == 0 && lib.find(asKey)) return asKey;
    for (const auto& [name, key] : filesOf(lib, ext))
        if (lower(name) == lower(text) || lower(name) == lower(text) + ext) return key;
    return 0;
}

std::unique_ptr<fire::Movie> loadMovie(const big::Library& lib, u32 key) {
    auto bytes = lib.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", key));
    return fire::Movie::fromResource(res::Resource(std::move(*bytes)));
}

void printMovie(const big::Library& lib, u32 key) {
    auto m = loadMovie(lib, key);
    const fire::Rect& s = m->stage();
    size_t sprites = 0, shapes = 0, texts = 0, bitmaps = 0, fonts = 0;
    for (u32 id = 0; id < 0x10000; id++) {
        auto t = m->typeOf(u16(id));
        if (!t) continue;
        sprites += *t == fire::CharacterType::Sprite;
        shapes += *t == fire::CharacterType::Shape;
        texts += *t == fire::CharacterType::EditText;
        bitmaps += *t == fire::CharacterType::Bitmap;
        fonts += *t == fire::CharacterType::Font;
    }
    std::printf("%08X %-28s SWF %u, stage %gx%g, %g fps, %u frames, %zu tags, %zu sprites, %zu characters, %zu exports, "
                "%zu init actions (%zu shapes, %zu text fields, %zu bitmaps, %zu fonts)\n",
                key, lib.nameOf(key).c_str(), m->version(), (s.xMax - s.xMin) / 20.0, (s.yMax - s.yMin) / 20.0,
                m->frameRate(), m->root().frameCount, m->tagCount(), sprites, m->characterCount(), m->exports().size(),
                m->initActions().size(), shapes, texts, bitmaps, fonts);
}

void printFont(const big::Library& lib, u32 key) {
    auto bytes = lib.read(key);
    if (!bytes) throw core::LoadError("not in the archives");
    auto f = fire::Font::fromResource(res::Resource(std::move(*bytes)));
    size_t rotated = 0;
    for (u32 c = 0; c < 0x10000; c++)
        if (const fire::Glyph* g = f->glyph(c)) rotated += g->rotated();
    std::printf("%08X %-36s font '%s' flags %#04x, %zu glyphs (%zu turned), ascent %u descent %u leading %d, pages", key,
                lib.nameOf(key).c_str(), f->name().c_str(), f->flags(), f->glyphCount(), rotated, f->ascent(), f->descent(),
                f->leading());
    for (u32 p : f->pages()) std::printf(" %08X", p);
    std::printf("\n");
}

void printManager(const big::Library& lib, u32 key) {
    auto bytes = lib.read(key);
    if (!bytes) throw core::LoadError("not in the archives");
    const fire::ManagerFile m = fire::parseManager(res::Resource(std::move(*bytes)));
    std::printf("%08X %s: %zu movies, %zu players\n", key, lib.nameOf(key).c_str(), m.movies.size(), m.players.size());
    for (size_t i = 0; i < m.movies.size(); i++)
        std::printf("  movie %zu: %08X %s flags %#x value %u\n", i, m.movies[i].key, lib.nameOf(m.movies[i].key).c_str(),
                    m.movies[i].flags, m.movies[i].value);
    for (size_t i = 0; i < m.players.size(); i++)
        std::printf("  player %zu '%s': movie %08X %s screen %u (%#x, %u)\n", i, m.players[i].name.c_str(), m.players[i].movieKey,
                    lib.nameOf(m.players[i].movieKey).c_str(), m.players[i].screen, m.players[i].a, m.players[i].b);
}

const char* kindName(fire::DisplayObject::Kind k) {
    switch (k) {
        case fire::DisplayObject::Kind::Shape: return "shape";
        case fire::DisplayObject::Kind::MorphShape: return "morph";
        case fire::DisplayObject::Kind::MovieClip: return "clip";
        case fire::DisplayObject::Kind::TextField: return "text";
    }
    return "?";
}

void printTree(const fire::Movie& movie, const fire::DisplayObject& obj, const fire::Matrix& parent, int indent) {
    const fire::Matrix m = parent * obj.matrix();
    const fire::ColorTransform& c = obj.colorTransform();
    std::printf("%*sd%u %s #%u", indent * 2, "", obj.depth(), kindName(obj.kind()), obj.characterId());
    const std::string exportName = movie.exportName(obj.characterId());
    if (!exportName.empty()) std::printf(" '%s'", exportName.c_str());
    if (!obj.name().empty()) std::printf(" name=%s", obj.name().c_str());
    std::printf(" at (%.2f, %.2f) m=(%.3f %.3f %.3f %.3f)", m.tx / 20.0, m.ty / 20.0, m.a, m.b, m.c, m.d);
    if (!c.isIdentity())
        std::printf(" cx=(%d %d %d %d | %d %d %d %d)", c.mult[0], c.mult[1], c.mult[2], c.mult[3], c.add[0], c.add[1], c.add[2],
                    c.add[3]);
    if (obj.clipDepth()) std::printf(" clip=%u", obj.clipDepth());
    if (obj.blendMode()) std::printf(" blend=%u", obj.blendMode());
    if (!obj.visible()) std::printf(" hidden");
    if (obj.kind() == fire::DisplayObject::Kind::MovieClip) {
        const auto& clip = static_cast<const fire::MovieClip&>(obj);
        std::printf(" frame %u/%u", clip.currentFrame() + 1, clip.frameCount());
    }
    if (obj.kind() == fire::DisplayObject::Kind::TextField)
        std::printf(" text=\"%s\"", static_cast<const fire::TextField&>(obj).text().c_str());
    std::printf("\n");
    if (obj.kind() == fire::DisplayObject::Kind::MovieClip)
        for (const auto& [depth, child] : static_cast<const fire::MovieClip&>(obj).children())
            printTree(movie, *child, m, indent + 1);
}

// The render device as text: each draw's state and its vertices' bounds on the display, the
// stage's size (pixels)
class PrintDevice : public fire::RenderDevice {
public:
    PrintDevice(u32 w, u32 h) : w_(w), h_(h) {}
    void displaySize(u32& w, u32& h) const override {
        w = w_;
        h = h_;
    }
    void beginDisplay() override { std::printf("display %ux%u\n", w_, h_); }
    void drawTriangles(const fire::DrawState& s, fire::VertexFormat f, const void* vertices, u32 count) override {
        const u32 stride = f == fire::VertexFormat::XY ? 2 : f == fire::VertexFormat::XYUV ? 4 : f == fire::VertexFormat::XYColor ? 3 : 5;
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
        std::printf("%sdraw %u verts fmt %u (%.2f, %.2f)-(%.2f, %.2f) colour (%.3f %.3f %.3f %.3f) mult (%.3f %.3f %.3f %.3f) "
                    "add (%.3f %.3f %.3f %.3f)",
                    pad().c_str(), count, unsigned(f), x0, y0, x1, y1, s.color[0], s.color[1], s.color[2], s.color[3], s.mult[0],
                    s.mult[1], s.mult[2], s.mult[3], s.add[0], s.add[1], s.add[2], s.add[3]);
        if (s.texture)
            std::printf(" tex %08X%s%s%s", s.texture, s.textureBc4 ? " bc4" : "", s.smooth ? " smooth" : "", s.repeat ? " repeat" : "");
        if (stride >= 4 && s.texture) std::printf(" uv (%.4f, %.4f)-(%.4f, %.4f)", u0, v0, u1, v1);
        if (s.blend != fire::BlendMode::Normal) std::printf(" blend %u", unsigned(s.blend));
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

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: zd_fire <Data dir> [--check] [--movie name|key]\n");
        return 2;
    }
    big::Library lib(argv[1]);
    bool check = false, tree = false, draws = false;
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
        if (a == "--check") check = true;
        else if (a == "--movie") movieArg = value();
        else if (a == "--frame") frame = u32(std::max(1, std::atoi(value().c_str())));
        else if (a == "--set") setArg = value();
        else if (a == "--advance") advance = f32(std::atof(value().c_str()));
        else if (a == "--tree") tree = true;
        else if (a == "--draws") draws = true;
        else {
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
            std::shared_ptr<const fire::Movie> movie = loadMovie(lib, key);
            fire::Player player(movie, lib);
            player.root().gotoFrame(frame - 1);
            for (f32 t = 0; t + 1e-6f < advance; t += 1.0f / 60.0f) player.advance(1.0f / 60.0f);  // 60 engine frames a second
            if (!setArg.empty()) fire::applyElementSettings(player.root(), setArg);
            if (tree) printTree(*movie, player.root(), fire::Matrix::identity(), 0);
            if (draws) {
                const fire::Rect& st = movie->stage();
                PrintDevice device(u32((st.xMax - st.xMin) / 20), u32((st.yMax - st.yMin) / 20));
                player.draw(device);
            }
        }
    }
    return failures ? 1 : 0;
}
