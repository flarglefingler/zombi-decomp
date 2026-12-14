#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "Abi/FIRe.h"
#include "FIRe/Draw.h"
#include "FIRe/EdgeAnchors.h"
#include "FIRe/Swf/Records.h"
#include "Gear/Types.h"

// The interface the gamecode calls into FIRe through, and what FIRe draws through.
// Interface: FIRe::FIRe_Interface over the manager's players (events, flags, movie elements, listeners).
// RenderDevice, DrawState, VertexFormat, BlendMode: the render device the Metal renderer implements and
// what a draw hands it. fsCommand2Id / fsCommand2Fixed: Flash Lite's fscommand2 table (Interface.cpp).
// Was: Interface.h / RenderDevice.h / Fscommand2.h
// Specs: docs/formats/fire.md 3, 2.4, 8.2, 8.10.

namespace LyN::FIRe {

class Manager;

// FIRe::FIRe_Implementation (constructor 0x6E4340, vtable 0xC9D7C8): the interface the gamecode
// gets as "FIRe::FIRe_Interface" (Abi/FIRe.h), over the manager's players (FIRe/Manager.h):
// events, the players' and movies' flags, the movie elements, and the eight listeners the
// movies' fscommand2 goes to (0x6E5350). docs/formats/fire.md 3.
class Interface final : public ::FIRe::FIRe_Interface {
public:
    explicit Interface(Manager& manager);
    ~Interface();

    bool eventCall(u32 player, const char* name, u16 count, const char* const* args) override;
    void playerFlag80Set(u32 player, bool on) override;
    void playerActiveSet(u32 player, bool on) override;
    bool playerActiveGet(u32 player) override;
    void playerDrawnSet(u32 player, bool on) override;
    bool playerDrawnGet(u32 player) override;
    void movieRunSet(u32 player, bool on) override;
    bool movieRunGet(u32 player) override;
    bool playerMovieLoaded(u32 player) override;
    void movieFlag2Set(u32 player, bool on) override;
    void playerDisplaySet(u32 player, i16 display) override;
    i32 movieElementCreate(u32 player, const char* name) override;
    bool movieElementRemove(u32 player, i32 element) override;
    bool movieElementSetPosXY(u32 player, i32 element, f32 x, f32 y) override;
    bool movieElementSetScale(u32 player, i32 element, f32 x, f32 y) override;
    bool movieElementSetSize(u32 player, i32 element, f32 width, f32 height) override;
    bool movieElementSetRotation(u32 player, i32 element, f32 radians) override;
    bool movieElementSetVisible(u32 player, i32 element, bool visible) override;
    bool movieElementSetAlpha(u32 player, i32 element, f32 alpha) override;
    bool movieElementSetText(u32 player, i32 element, const char* text) override;
    bool movieElementGotoFrame(u32 player, i32 element, i32 frame, bool play) override;
    bool movieElementGotoFrameLabel(u32 player, i32 element, const char* label, bool play) override;
    bool isMovieElementValid(u32 player, i32 element) override;
    bool isMovieElementVisible(u32 player, i32 element) override;
    bool movieElementSizeGet(u32 player, i32 element, f32* width, f32* height) override;
    bool movieElementScaleGet(u32 player, i32 element, f32* x, f32* y) override;
    void movieElementCopies(u32 player, i32 element, const Placement* copies, u32 count) override;
    bool movieElementPosGet(u32 player, i32 element, f32* x, f32* y) override;
    i32 listenerAdd(::FIRe::Listener* listener) override;
    bool listenerRemove(::FIRe::Listener* listener) override;

    // Tools: every event call as it's made (ZOMBI --headless --hud), with whether the movie took it
    using EventLog =
        std::function<void(u32 player, const std::string& name, const std::vector<std::string>& args, bool sent)>;
    void setEventLog(EventLog log) { eventLog_ = std::move(log); }

    // Tools: every movie element property set as it's made (ZOMBI --headless --hud): the player, the
    // element's _fireDPSId name, the property (x/y, xscale/yscale, width/height, rotation, visible,
    // alpha, text, frame, label), its value and whether FIRe took it
    using ElementLog = std::function<void(u32 player, const std::string& element, const std::string& property,
                                          const std::string& value, bool taken)>;
    void setElementLog(ElementLog log) { elementLog_ = std::move(log); }

private:
    // 0x6E5350: the fscommand2's arguments to every listener
    void fsCommand(u16 player, const std::vector<std::string>& args);

    // The tools' log of a setter's call
    bool logged(u32 player, i32 element, const char* property, const std::string& value, bool taken);

    Manager& manager_;
    static constexpr size_t kMaxListeners = 8;  // the eight listeners the interface holds (0x6E5350)

    std::array<::FIRe::Listener*, kMaxListeners> listeners_{};  // +4...+0x20
    EventLog eventLog_;
    ElementLog elementLog_;
};

// What FIRe's player draws through: the render device, which K3D implements for it (the exe's
// vtable 0xC6BC58, 0x4BF600-0x4C3300; docs/formats/fire.md 2.4, 8.2) and the engine's Metal
// renderer implements here (Render/Metal/fire.mm). The player hands it triangle lists in one of
// four vertex formats (0x4BF970) with a draw's state: its matrix to the display, the colour
// constants of basic_Rendering.fx's Fire techniques, a texture and how to sample it, a blend mode.
// 0x4BF970: 8, 16, 12 and 20 bytes a vertex
enum class VertexFormat : u8 {
    XY = 0,         // float x, y (tech_FireBasicTexUVGen: the UVs through mat_FireUV)
    XYUV = 1,       // + float u, v (tech_FireBasicTex)
    XYColor = 2,    // + a D3DCOLOR
    XYUVColor = 3,  // + u, v and the colour
};

// The device's blend states (0x4C1EA0), indexed in the order of the Flash IDE's blend mode menu
// (the names at 0xCFC468); the SWF's blend byte maps to them through 0xB0E700 and 0xC3C4E0
enum class BlendMode : u8 {
    Normal = 0,
    Layer = 1,
    Darken = 2,
    Multiply = 3,
    Lighten = 4,
    Screen = 5,
    Overlay = 6,
    Hardlight = 7,
    Add = 8,
    Subtract = 9,
    Difference = 10,
    Invert = 11,
    Alpha = 12,
    Erase = 13,
};

BlendMode blendModeOf(u8 swfBlendMode);

struct DrawState {
    // The vertices' coordinates (twips) to the display's pixels: the node's matrix after the
    // stage's (0xADF8F0: scaled to fit and centred, docs/formats/fire.md 8.2)
    Affine matrix;

    // VS_FireConst.colorTransformMul = SetColor's colour (vt+0x28, the draw's +0x50) times
    // SetColorTransform's multipliers (vt+0x38, +0x60); PS_ElemConst.colorTransformAdd its
    // additions (+0x90); 0-1 units
    f32 color[4] = {1, 1, 1, 1};
    f32 mult[4] = {1, 1, 1, 1};
    f32 add[4] = {0, 0, 0, 0};
    u32 texture = 0;          // a .tex key; 0: the default texture, white (solid fills)

    // A gradient fill's ramp (0xB3C4B0 -> the gradient texture, vt+0x3C 0x4BF660), sampled instead
    // of `texture`: linear with the wrap sampler (global sampler 6; 2, clamped, only while a bound
    // texture is the render target)
    const GradientRamp* ramp = nullptr;
    bool textureBc4 = false;  // TEX_IN_BC4: coverage in red (the font pages; texture flag 0x400)
    Affine uvMatrix;          // VertexFormat::XY: the vertices' coordinates (twips) to (u, v)
    bool smooth = true;       // SetBitmap's (vt+0x2C): bilinear, else nearest
    bool repeat = false;      // SetWrap's (vt+0x34): wrap, else clamp
    BlendMode blend = BlendMode::Normal;

    // The screen edge of the HUD element the draw belongs to (FIRe/EdgeAnchors.h): none in the exe; the host's Fill
    // setting moves the draw out by that edge's margin (docs/after-finishing/widescreen.md 4.5)
    Anchor anchor = Anchor::None;
};

class RenderDevice {
public:
    virtual ~RenderDevice() = default;

    // The display the player draws into, in pixels (the device's +0xA4 / +0xA8, 0x4C1620)
    virtual void displaySize(u32& width, u32& height) const = 0;

    // BeginDisplay (vt+0x04, 0x4BF7C0) and EndDisplay (vt+0x08, 0x4BFF70)
    virtual void beginDisplay() = 0;
    virtual void endDisplay() = 0;

    // A triangle list of `count` vertices of `format` (DrawUP, vt+0x1C, 0x4C0FB0)
    virtual void drawTriangles(const DrawState& state, VertexFormat format, const void* vertices, u32 count) = 0;

    // The masks in force, submitted as a chain each time it changes (0xAD8050): the first mask's
    // triangles (BeginSubmitMask, vt+0x4C, 0x4C1440), each further one's (NextNestedMask, vt+0x50,
    // 0x4C0240), then what they mask (EndSubmitMask, vt+0x54, 0x4BFE90), until DisableMask
    // (vt+0x5C, 0x4BFF40)
    virtual void beginSubmitMask() = 0;
    virtual void nextNestedMask() = 0;
    virtual void endSubmitMask() = 0;
    virtual void disableMask() = 0;
};

// FIRe's fscommand2 (action 0x2D, 0xB1EC10 -> 0xB00FC0): Flash Lite's commands by name. The name is
// looked up in a sorted table of 58 (0xD05E28, 26 bytes each: `escape` ... `unescape`), compared
// without regard to case by 0xAD5510's table, the id being the position; the id picks the case of
// 0xB00FC0's switch. The shipped movies call one command, `Send` (7 sites: HUD's ClearCross, the
// credits' CreditsFinished, the notebook's NotebookPage and NotebookIsFlipping); the rest of the
// table answers what the player's state gives it (the device, the clock, the network) and isn't
// reproduced (docs/formats/fire.md 8.10).
constexpr i32 kFsCommand2Send = 0x30;
constexpr i32 kFsCommand2Unknown = -1;

// 0xB00CD0: the id of a command, -1 when the table has no such name
i32 fsCommand2Id(const std::string& name);

// 0xB00FC0 for the commands that answer without the device: true and the value pushed. `send` (0x30)
// is not here: it goes to the host (Player::Host::fscommand2). False: a command whose answer comes
// from state the engine has no counterpart of (the clock, the network, the dialogs)
bool fsCommand2Fixed(i32 id, i32& answer);

}  // namespace LyN::FIRe
