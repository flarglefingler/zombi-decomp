#pragma once

#include <array>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/types.h"
#include "str/font_data.h"

// LyN's STR text store, separate from FIRe. ZOMBI.exe 0x517590/0x517C30 allocate and
// display numbered UTF-16 strings; 0x517690 inserts text; 0x517540 releases a number.
namespace str {

struct Entry {
    std::u16string text;
    std::array<f32, 3> position{};
    u32 viewport = 0;
    u32 option = 0;
    u32 objectSerial = 0;
    u8 order = 0, threeDOption = 0;
    bool displayed = false;
    bool threeD = false;
};

class System {
public:
    i32 display(std::u16string_view text, std::array<f32, 3> position,
                u32 viewport, u32 option);
    void displayTransient(std::u16string_view text, std::array<f32, 3> position,
                          u32 viewport, u32 option);
    const std::vector<Entry>& transient() const { return transient_; }
    void consumeTransient() { transient_.clear(); }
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
    std::vector<Entry> transient_;
    const void* material_ = nullptr;
    std::vector<std::optional<GlyphSource>> sources_;
};

System& system();

}  // namespace str
