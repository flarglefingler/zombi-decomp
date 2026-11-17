#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <span>

#include "FIRe/Manager.h"
#include "FIRe/TextLayout.h"
#include "FIRe/Draw.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "Gear/Types.h"

// A player (a movie instance on a stage: its clock, timelines, ActionScript, caches and draw) and what
// its timelines ask of its ActionScript.
// Player: the unit the gamecode addresses through the interface (FIRe/Interface.h).
// ScriptHost: the calls a timeline makes of the player's scripts (as::TimelineScripts implements it).
// runDebugSteps: the ZD_FIRE_RUN debug steps (FIRePlayer.cpp).
// Was: FIRePlayer.h / ScriptHost.h / DebugRun.h
// Specs: docs/formats/fire.md 2.3, 8.5; docs/engine.md (ZD_FIRE_RUN).

namespace LyN::FIRe {

class DisplayObject;
class MovieClip;
class Player;

}  // namespace LyN::FIRe

namespace LyN::BigFile {
class Library;
}
namespace LyN::FIRe::ActionScript {
class Runtime;
class TimelineScripts;
}  // namespace LyN::FIRe::ActionScript

// A player: a movie instance on a stage, the unit the gamecode addresses (docs/formats/fire.md
// 2.3). It holds the movie's root clip and, when it runs scripts, the movie's ActionScript
// runtime (stage 3), advances it at the movie's frame rate and draws it through a render device.
// The manager (FIRe/Manager.h) runs the .fir's ten; the interface (FIRe/Interface.h) reaches them.
namespace LyN::FIRe {

class RenderDevice;
class TextField;

class Player {
public:
    // The fonts' .ffd files are read through the library, for `language` (tag 251's language
    // names; "English" picks FetteMitD's 44D05544). `scripts`: run the movie's ActionScript (its
    // classes, frame scripts and events); without, a static view of its timelines (stages 1-2).
    // `setup`: called with the runtime before the root's first frame runs (a tool's trace sink).
    // `engineClock`: getTimer from the engine's clock from the start (useEngineClock); the first
    // frame runs inside the constructor and may already read it (FIRe's Math.random seeds from it)
    Player(std::shared_ptr<const Movie> movie, const LyN::BigFile::Library& library, std::string language = "English",
           bool scripts = false, const std::function<void(ActionScript::Runtime&)>& setup = {},
           bool engineClock = false);
    ~Player();

    const Movie& movie() const { return *movie_; }
    MovieClip& root() { return *root_; }
    ActionScript::Runtime* runtime() { return runtime_.get(); }

    // The player's flags: the .fir player's 0x137 [I: that this word is the player's +0x18; bit 0
    // screen space, bit 2 every bitmap smoothed (0x4BF700)]
    u32 flags() const { return flags_; }
    void setFlags(u32 newFlags) { flags_ = newFlags; }

    // One engine frame's dt (TIME's, seconds): the movie's clock runs on, and the root's timeline
    // ticks once its next frame is due (docs/formats/fire.md 8.2); with scripts, a frame runs the
    // timers, the clips' enterFrame and steps, and the actions they queue
    void advance(f32 dt);
    u32 framesRun() const { return framesRun_; }

    // The gamecode's event call (FIRe::FIRe_Interface vt+0x0C, 0x6E5540 -> 0xAB2A80 -> 0xB0FA70):
    // the movie's ExtendedEvents listeners of `name` get onEvent with the arguments (strings);
    // true when one did
    bool event(const std::string& name, const std::vector<std::string>& args);

    // The host's mouse events (FIRe's own feed, 0xAC05A0 -> 0xAD2640 -> 0xAFB1B0; docs/formats/fire.md
    // 8.12): the kind and the position in the movie's pointer area (the stage's pixels). The movie
    // keeps the position for _xmouse / _ymouse; false when the call was refused (an event call
    // running, 0xAD2640's gates)
    enum class PointerEvent : u8 { Move, Release, Press };
    bool pointerEvent(PointerEvent kind, i32 x, i32 y);

    // The pointer in an object's own space (twips; _xmouse, _ymouse); false before the first event
    bool pointerInto(const DisplayObject& object, i32& x, i32& y) const;

    // The display rectangle the stage is fitted to (0xAFD590's vt+0x24 rectangle: 0, 0 to the
    // display's size; none until the first draw, when the stage keeps its own size)
    void setDisplay(u32 width, u32 height) {
        displayWidth_ = width;
        displayHeight_ = height;
    }

    // The movie's pointer area (0xAB26E0): the stage's size in pixels
    void pointerArea(i32& width, i32& height) const;

    // The debug path's call of a script method from outside (`--call`, ZD_FIRE_RUN's `call`): the
    // method `path` ("mc_notebook.autoflip": an instance path, then the name) of that instance with
    // its `this`, the arguments numbers where they read as one, else strings; the answer as text.
    // False when no such instance or no script
    bool callMethod(const std::string& path, const std::vector<std::string>& args, std::string& answer);

    // fscommand2 from the movie (action 0x2D, 0xB1EC10): the command and its arguments to the
    // host (stage 4: the HUD's gamecode watches "ClearCross"): only `Send` with arguments reaches it
    // and answers 1; the other commands are Flash Lite's table's (FIRe/Interface.h)
    using FsCommand2Handler = std::function<void(const std::string& command, const std::vector<std::string>& args)>;
    void setFsCommand2Handler(FsCommand2Handler handler) { fscommand2_ = std::move(handler); }

    // Localizer.getText's texts (0xB10030 -> the host, 0xB079D0): the host's handler, which gets
    // the arguments as strings and answers the text (nullopt: undefined)
    using LocalizeHandler = std::function<std::optional<std::string>(const std::vector<std::string>& args)>;
    void setLocalizeHandler(LocalizeHandler handler) { localize_ = std::move(handler); }

    // FIRe's registry of the display objects by _fireDPSId (FIRe/Manager.h): the movie
    // elements' entries
    DpsRegistry& dps() { return dps_; }

    // getTimer's clock: FIRe's is the wall clock since the movie loaded (0xB21639); the engine's dt
    // summed instead makes a run repeatable (zd_fire, the regression's renders)
    void useEngineClock(bool on) { engineClock_ = on; }
    u32 timerMs() const;

    // The display list, depth by depth, through the device (the stage's background first)
    void draw(RenderDevice& device);

    // The layout of a text field's text (cached with its text)
    const TextLayout& layout(const TextField& field);

    // The tessellation of a shape drawn with the matrix (twips to quarter pixels, a b c d in 16.16;
    // null where it has no determinant), cached by the scale (0xB3CCE0)
    const ShapeMesh* mesh(const Shape& shape, const i32 matrix[4]);

    // The ramp texture of a gradient fill (FIRe/Draw.h), made once per key
    const GradientRamp& ramp(const GradientKey& key);

    // A morph shape's shape at a ratio (cached by the ratio)
    const Shape& morphShape(const MorphShape& morph, u16 ratio);

    // The .ffd of a face (the movie's font of that name, or the field's font) for the language
    const Font* font(const std::string& face, u16 fieldFontId);

private:
    struct Host;
    void collectGarbage();

    std::shared_ptr<const Movie> movie_;
    const LyN::BigFile::Library& library_;
    std::string language_;
    std::unique_ptr<Host> host_;
    std::unique_ptr<ActionScript::Runtime> runtime_;
    std::unique_ptr<ActionScript::TimelineScripts> scripts_;
    DpsRegistry dps_;                  // before the root: its objects leave it as they go
    std::unique_ptr<MovieClip> root_;  // after the runtime: the display list goes first
    static constexpr u32 kDefaultFlags = 0x137;  // the .fir player's flags word (see flags())

    u32 flags_ = kDefaultFlags;
    u64 clockUs_ = 0;  // the dt summed (0xABFC30)
    u32 lastFrameMs_ = 0;
    u32 nextFrameMs_ = 0;
    u32 eventDepth_ = 0;  // event calls running (0xAD27A0: +0xD44)
    struct Pointer {
        bool valid = false;
        i32 x = 0;  // display pixels
        i32 y = 0;
    } pointer_;
    u32 displayWidth_ = 0;
    u32 displayHeight_ = 0;
    u32 framesRun_ = 0;
    bool engineClock_ = false;
    u64 loadedAtUs_ = 0;  // the wall clock when the movie loaded
    size_t heapAfterCollect_ = 0;
    FsCommand2Handler fscommand2_;
    LocalizeHandler localize_;
    std::unordered_map<const Shape*, ShapeMeshes> meshes_;
    std::unordered_map<u64, std::unique_ptr<GradientRamp>> ramps_;  // by the key's hash
    std::unordered_map<const MorphShape*, std::unordered_map<u16, Shape>> morphs_;  // by the ratio
    struct CachedLayout {
        u32 revision = ~0u;
        u64 drawn = 0;  // the last display that used it
        TextLayout layout;
    };

    u64 displays_ = 0;
    std::unordered_map<u64, CachedLayout> layouts_;  // by the field's serial
    std::unordered_map<u32, std::unique_ptr<Font>> fonts_;  // by .ffd key (nullptr: failed)
};

}  // namespace LyN::FIRe

namespace LyN::FIRe {

// What a timeline asks of the ActionScript of the player it runs in (docs/formats/fire.md 8.5;
// as::TimelineScripts implements it). A player without scripts (the static views of stages 1-2)
// gives its clips none, and their timelines only place and remove.
class ScriptHost {
public:
    virtual ~ScriptHost() = default;

    // A display object was made (by a timeline, a script or the player for its root): its script
    // object, with its symbol's registered class as prototype
    virtual void created(DisplayObject& object) = 0;

    // A clip a timeline placed: its registered class's constructor queued (before the frame's
    // actions, Flash's construct bucket)
    virtual void queueConstructor(MovieClip& clip) = 0;

    // A clip enters its first frame: its load event (onLoad) queued
    virtual void loaded(MovieClip& clip) = 0;

    // A display object leaves the display list (RemoveObject, a goto, removeMovieClip): its
    // unload event (onUnload), its script object detached
    virtual void removing(DisplayObject& object) = 0;

    // A frame's DoAction: queued
    virtual void frameScript(MovieClip& clip, std::span<const u8> code) = 0;

    // A frame's DoInitAction: run once per sprite, before the frame's other tags
    virtual void initAction(MovieClip& clip, u16 spriteId, std::span<const u8> code) = 0;

    // A clip is destroyed
    virtual void destroyed(MovieClip& clip) = 0;
};

// The debug path's run of a scripted player (ZD_FIRE_RUN, docs/engine.md): what the gamecode will
// do through the interface with stage 4, by hand. Steps separated by ';': "frames N" (the movie's
// frames, the engine's clock at 60 Hz), "seconds S", "event NAME ARG,ARG,..." (the event call, the
// arguments ','-separated, empty ones allowed), "set PATH:PROP=VALUE,..." (movie element
// properties, as ZD_FIRE_SET).
// Logs what it can't do; false on a malformed step
bool runDebugSteps(Player& player, const std::string& steps);

}  // namespace LyN::FIRe
