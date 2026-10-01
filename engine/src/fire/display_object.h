#pragma once

#include <string>

#include "fire/records.h"

// What a display list holds: an instance of a character placed at a depth, with the properties
// the timeline's PlaceObject tags (and, later, the scripts and the interface's movie elements)
// set. The kinds are the characters a movie places: shapes, sprites (MovieClip, movie_clip.h)
// and text fields (TextField, text_field.h); morph shapes are kept and not drawn (stage 5).
namespace fire {

class Movie;
struct Shape;
class MovieClip;

class DisplayObject {
public:
    enum class Kind : u8 { Shape, MorphShape, MovieClip, TextField };

    DisplayObject(Kind kind, const Movie& movie, u16 characterId)
        : kind_(kind), movie_(movie), characterId_(characterId), serial_(++serials_) {}
    virtual ~DisplayObject() = default;
    DisplayObject(const DisplayObject&) = delete;
    DisplayObject& operator=(const DisplayObject&) = delete;

    Kind kind() const { return kind_; }
    const Movie& movie() const { return movie_; }
    u16 characterId() const { return characterId_; }
    u64 serial() const { return serial_; }  // unique to this instance, for the player's caches

    MovieClip* parent() const { return parent_; }
    u16 depth() const { return depth_; }
    const std::string& name() const { return name_; }

    const Matrix& matrix() const { return matrix_; }
    const ColorTransform& colorTransform() const { return colorTransform_; }
    u16 ratio() const { return ratio_; }
    u16 clipDepth() const { return clipDepth_; }  // 0: not a mask
    u8 blendMode() const { return blendMode_; }
    bool visible() const { return visible_; }

    void setMatrix(const Matrix& m) { matrix_ = m; }
    void setColorTransform(const ColorTransform& c) { colorTransform_ = c; }
    void setVisible(bool v) { visible_ = v; }
    // A property set by a script or the interface: the timeline's moves no longer change the
    // object's matrix or colour transform (AVM1's rule for a scripted timeline object)
    void markScripted() { scripted_ = true; }
    bool scripted() const { return scripted_; }

    // Set by the parent's timeline
    void place(MovieClip* parent, u16 depth) {
        parent_ = parent;
        depth_ = depth;
    }
    void setName(const std::string& name) { name_ = name; }
    void setRatio(u16 r) { ratio_ = r; }
    void setClipDepth(u16 d) { clipDepth_ = d; }
    void setBlendMode(u8 b) { blendMode_ = b; }

    // The display list's own time step (a clip's timeline; nothing for the others)
    virtual void advance() {}

private:
    Kind kind_;
    const Movie& movie_;
    u16 characterId_;
    u64 serial_;
    static inline u64 serials_ = 0;
    MovieClip* parent_ = nullptr;
    u16 depth_ = 0;
    std::string name_;
    Matrix matrix_;
    ColorTransform colorTransform_;
    u16 ratio_ = 0;
    u16 clipDepth_ = 0;
    u8 blendMode_ = 0;
    bool visible_ = true;
    bool scripted_ = false;
};

// A shape (DefineShape 1-4) on a display list.
class ShapeObject : public DisplayObject {
public:
    ShapeObject(const Movie& movie, u16 id, const Shape& shape) : DisplayObject(Kind::Shape, movie, id), shape_(shape) {}
    const Shape& shape() const { return shape_; }

private:
    const Shape& shape_;
};

}  // namespace fire
