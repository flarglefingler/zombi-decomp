#include "fire/movie_element.h"

#include <cmath>
#include <cstdlib>

#include "core/log.h"
#include "fire/display_list/movie_clip.h"
#include "fire/display_list/text_field.h"

namespace fire {

namespace {

// Flash's _xscale, _yscale and _rotation over a matrix: the columns' lengths and the first's angle
struct Decomposed {
    f64 xscale, yscale, rotation, skew;
};

Decomposed decompose(const Matrix& m) {
    Decomposed d;
    d.xscale = std::sqrt(f64(m.a) * m.a + f64(m.b) * m.b);
    d.yscale = std::sqrt(f64(m.c) * m.c + f64(m.d) * m.d);
    d.rotation = std::atan2(f64(m.b), f64(m.a));
    d.skew = std::atan2(-f64(m.c), f64(m.d)) - d.rotation;  // the y axis's turn beyond the x axis's
    return d;
}

void compose(Matrix& m, const Decomposed& d) {
    m.a = f32(d.xscale * std::cos(d.rotation));
    m.b = f32(d.xscale * std::sin(d.rotation));
    m.c = f32(-d.yscale * std::sin(d.rotation + d.skew));
    m.d = f32(d.yscale * std::cos(d.rotation + d.skew));
}

}  // namespace

bool setElementProperty(MovieClip& root, const std::string& path, const std::string& property, const std::string& value) {
    DisplayObject* obj = root.find(path);
    if (!obj) return false;
    const f64 v = std::strtod(value.c_str(), nullptr);
    Matrix m = obj->matrix();
    if (property == "x" || property == "y") {
        (property == "x" ? m.tx : m.ty) = f32(v * 20.0);
        obj->setMatrix(m);
        obj->markScripted();
        return true;
    }
    if (property == "xscale" || property == "yscale" || property == "rotation") {
        Decomposed d = decompose(m);
        if (property == "xscale") d.xscale = v / 100.0;
        if (property == "yscale") d.yscale = v / 100.0;
        if (property == "rotation") d.rotation = v * 3.14159265358979323846 / 180.0;
        compose(m, d);
        obj->setMatrix(m);
        obj->markScripted();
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
        obj->markScripted();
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
            const TextField::AutoSize a = value == "left" || value == "true"   ? TextField::kLeft
                                          : value == "center"                  ? TextField::kCenter
                                          : value == "right"                   ? TextField::kRight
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
                LOG_WARN("fire: can't set %s of '%s' to '%s'", prop.c_str(), path.c_str(), value.c_str());
        }
    }
}

}  // namespace fire
