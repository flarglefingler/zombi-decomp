#pragma once

#include <array>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <span>

#include "Gear/Types.h"
#include "BigFile/Archive.h"
#include "Resource/ResourceContainer.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// The STR text store and its font data. In order: GlyphSource (a font page's glyph UVs, read from the FOD_ data
// of a TEX), Entry and System (the numbered UTF-16 strings the scripts display, LyN's STR store), materialSources
// (one font source per submaterial of a .mat), and the STR_* natives with their script stack wrappers (the AI
// table's names keep their exact spelling).
// Was: StringSystem.h (Entry, System), FontData.h (GlyphSource), StringNatives.h (the natives).
// Specified by docs/formats/fire.md (the STR text module) and the addresses cited below.

namespace LyN::Strings {

// The number of glyph codes a font page has (the 256 four-float UV records).
constexpr size_t kGlyphCodeCount = 256;

// 0x54EFF0: TEX's optional font data. The PC allocates 256 four-float UV records
// followed by two scale floats; the texture dimensions are set by 0x518C40.
struct GlyphSource {
    std::array<std::array<f32, 4>, kGlyphCodeCount> uv{};  // u0,u1,v0,v1
    f32 scaleX = 1;
    f32 scaleY = 1;
    u16 width = 0;
    u16 height = 0;
    u32 textureKey = 0;
    f32 colorMul[4] = {1, 1, 1, 1};  // SimpleSprite VS_Element.f4_DiffuseColorMul
};

GlyphSource parseFontData(const LyN::Resource::Resource& resource);

// LyN's STR text store, separate from FIRe. ZOMBI.exe 0x517590/0x517C30 allocate and
// display numbered UTF-16 strings; 0x517690 inserts text; 0x517540 releases a number.
struct Entry {
    std::u16string text;
    std::array<f32, 3> position{};
    u32 viewport = 0;
    u32 option = 0;  // the word the display was given: the entry's time as a float (+0x18)

    // +0x18: the seconds it stays displayed (0x4AAF70 counts it down by each frame's dt while it's not
    // negative; a negative one stays until released)
    f32 time = 0;
    u32 objectSerial = 0;
    u8 order = 0;
    u8 threeDOption = 0;
    bool displayed = false;  // flag 2 (+0xC): the slot is in use
    bool expiring = false;   // flag 8: its time ran out in this frame's count; it is drawn once more
    bool threeD = false;
};

class System {
public:
    // 0x517C30 (STR_Display_W, STR_DisplayViewport_W): a numbered entry with `option` as its time (a
    // float's bits); its number, or -1 when the store is full
    i32 display(std::u16string_view text, std::array<f32, 3> position, u32 viewport, u32 option);

    // 0x4AAF70, once a frame before the render (0x63BC00): every entry's expiry flag cleared, and each
    // one in use whose time isn't negative counted down by `dt`, released (and drawn once more) when
    // it goes below 0. Nothing for a `dt` that isn't positive
    void tick(f32 dt);
    void erase(i32 index);
    bool insert(i32 index, i32 position, std::u16string_view text);
    std::optional<std::u16string_view> string(i32 index) const;
    bool set3D(i32 index, u32 objectSerial, u8 option);
    bool setOrder(i32 index, u8 order);

    // 0x517890: returns zero for the same material; otherwise the store is reset (0x518BA0) and
    // the new material's usable font sources counted.
    i32 selectMaterial(const void* material, std::vector<std::optional<GlyphSource>> sources);

    // 0x518BA0 (the world's SCR reinit 0x618D10, and a material change): every numbered slot
    // emptied (its 0x44 bytes zeroed, the slot count kept; the 0x34-byte table zeroed), the
    // material (+0x1C) and its source tables (+0x20, +0x24) dropped. (+0x40 -1, +0x44 0 and
    // 640, 480 at +0x48/+0x4C have no host field; the per-frame transient strings, T118, are
    // the host's and stay.)
    void reset();
    const Entry* entry(i32 index) const;
    const std::deque<Entry>& entries() const { return entries_; }
    const std::vector<std::optional<GlyphSource>>& sources() const { return sources_; }

private:
    static std::optional<size_t> insertionOffset(std::u16string_view text, i32 position);
    std::deque<Entry> entries_;
    const void* material_ = nullptr;
    std::vector<std::optional<GlyphSource>> sources_;
};

System& system();

// 0x517890 -> 0x518C40: one font source or null per .mat submaterial.
std::vector<std::optional<GlyphSource>> materialSources(const LyN::BigFile::Library& library,
                                                        std::span<const u32> submaterials);

}  // namespace LyN::Strings

namespace LyN::Script {
class Registry;
}

namespace LyN::Strings {

// AI table 1585, exe 0x6758F0 -> 0x517C30: a numbered entry on that viewport; `option` is its time in
// seconds (a float's bits: the generic menu's pointer /FFFFFFFF/+, DLL 0x10009A60, passes 1e-5, so it
// is drawn for one frame; Exec_DisplayText its m_timedisplay). Returns the entry's number (−1 for a
// null text or a full store), which STR_InsText_W and STR_Del take.
i64 STR_DisplayViewport_W(const char16_t* text, const Gear::Vec3* position, i64 option, i64 viewport);

// AI table 1597, exe 0x6764D0 -> 0x517690: `text` inserted into that entry at a visible-character
// position (negative: appended); nothing for a number that isn't displayed
void STR_InsText_W(i64 index, i64 position, const char16_t* text);

// AI table 1599, exe 0x6766C0 -> 0x517890; called at outgame init
// (DLL 0x102EEC20) with the m_Fonts visual's material.
void STR_MaterialSet(MAT* material);

// The STR natives' stack wrappers, which 0x657520 registers for the scripts: display, delete,
// insert (text, integer, hexadecimal, float), the text's pointer, 3D, order and the font material
void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Strings
