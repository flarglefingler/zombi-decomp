#pragma once

#include <memory>
#include <string>
#include <unordered_map>

#include "fire/font.h"
#include "fire/movie.h"
#include "fire/movie_clip.h"
#include "fire/tessellator.h"
#include "fire/text_layout.h"

namespace big {
class Library;
}

// A player: a movie instance on a stage, the unit the gamecode addresses (docs/formats/fire.md
// 2.3). It holds the movie's root clip, advances it at the movie's frame rate and draws it
// through a render device. The manager's ten players and their events come with stage 4.
namespace fire {

class RenderDevice;
class TextField;

class Player {
public:
    // The fonts' .ffd files are read through the library, for `language` (tag 251's language
    // names; "English" picks FetteMitD's 44D05544).
    Player(std::shared_ptr<const Movie> movie, const big::Library& library, std::string language = "English");
    ~Player();

    const Movie& movie() const { return *movie_; }
    MovieClip& root() { return *root_; }

    // The player's flags: the .fir player's 0x137 [I: that this word is the player's +0x18; bit 0
    // screen space, bit 2 every bitmap smoothed (0x4BF700)]
    u32 flags() const { return flags_; }
    void setFlags(u32 f) { flags_ = f; }

    // One engine frame's dt (TIME's, seconds): the movie's clock runs on, and the root's timeline
    // ticks once its next frame is due (docs/formats/fire.md 8.2)
    void advance(f32 dt);

    // The display list, depth by depth, through the device (the stage's background first)
    void draw(RenderDevice& device);

    // The layout of a text field's text (cached with its text)
    const TextLayout& layout(const TextField& field);
    // The tessellation of a shape drawn at that scale (cached by the scale's power of two)
    const ShapeMesh& mesh(const Shape& shape, f32 quarterPixelsPerTwip);
    // The .ffd of a face (the movie's font of that name, or the field's font) for the language
    const Font* font(const std::string& face, u16 fieldFontId);

private:
    std::shared_ptr<const Movie> movie_;
    const big::Library& library_;
    std::string language_;
    std::unique_ptr<MovieClip> root_;
    u32 flags_ = 0x137;
    u64 clockUs_ = 0;  // the dt summed (0xABFC30)
    u32 lastFrameMs_ = 0, nextFrameMs_ = 0;
    std::unordered_map<const Shape*, std::unordered_map<i32, ShapeMesh>> meshes_;  // by the scale's exponent
    struct CachedLayout {
        u32 revision = ~0u;
        u64 drawn = 0;  // the last display that used it
        TextLayout layout;
    };
    u64 displays_ = 0;
    std::unordered_map<u64, CachedLayout> layouts_;  // by the field's serial
    std::unordered_map<u32, std::unique_ptr<Font>> fonts_;  // by .ffd key (nullptr: failed)
};

}  // namespace fire
