#include "str/system.h"

#include <algorithm>
#include <utility>

namespace str {
namespace {

// 0x517BC0 reads the decimal prefix of a /M.../ or /m.../ marker.
u32 markerNumber(std::u16string_view text, size_t from) {
    u32 value = 0;
    for (size_t i = from; i < text.size() && text[i] != u'/'; ++i) {
        if (text[i] < u'0' || text[i] > u'9') break;
        value = value * 10 + u32(text[i] - u'0');
    }
    return value;
}

}  // namespace

System& system() {
    static System instance;  // 0xD94DA0 is one process-wide STR store.
    return instance;
}

const Entry* System::entry(i32 index) const {
    return index >= 0 && size_t(index) < entries_.size() && entries_[index].displayed
               ? &entries_[index] : nullptr;
}

i32 System::display(std::u16string_view text, std::array<f32, 3> position,
                    u32 viewport, u32 option) {
    // 0x517C30 -> 0x517590 uses the first non-displayed slot, then grows in blocks of
    // 32 through at most 1024 slots. The 0xFFFF string capacity is a 16-bit field.
    size_t index = 0;
    while (index < entries_.size() && entries_[index].displayed) ++index;
    if (index == entries_.size()) {
        if (entries_.size() >= 1024) return -1;
        for (size_t i = 0; i < 32; ++i) entries_.emplace_back();
    }
    if (text.size() >= 65536) return -1;
    Entry& item = entries_[index];
    item = {};
    item.text = text;
    item.position = position;
    item.viewport = viewport;
    item.option = option;
    item.displayed = true;
    return i32(index);
}

void System::displayTransient(std::u16string_view text, std::array<f32, 3> position,
                              u32 viewport, u32 option) {
    // STR_DisplayViewport_W's caller has no returned handle. It is submitted
    // again each menu frame by 0x10009A60 and consumed by that frame's draw.
    Entry entry{};
    entry.text = text;
    entry.position = position;
    entry.viewport = viewport;
    entry.option = option;
    entry.displayed = true;
    transient_.push_back(std::move(entry));
}

void System::erase(i32 index) {
    // 0x517540 clears the slot's flags and releases its UTF-16 span.
    if (index >= 0 && size_t(index) < entries_.size()) entries_[index] = {};
}

std::optional<size_t> System::insertionOffset(std::u16string_view text, i32 position) {
    if (position < 0) return text.size();  // 0x517690: negative means append.
    if (position >= 20000) {
        const size_t offset = size_t(position - 20000);
        return offset < text.size() + 1 ? std::optional<size_t>(offset) : std::nullopt;
    }
    if (position >= 10001) {
        // 0x517DC0: seek a /M<n>/ or /m<n>/ tag, returning just after it.
        const u32 marker = u32(position - 10000);
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] != u'/' || i + 2 >= text.size() ||
                (text[i + 1] != u'M' && text[i + 1] != u'm')) continue;
            const size_t end = text.find(u'/', i + 2);
            if (end == std::u16string_view::npos) return std::nullopt;
            if (markerNumber(text, i + 2) == marker) return end + 1;
            i = end;
        }
        return std::nullopt;
    }
    // 0x517AC0: count visible characters, skipping /.../ markup. A /&.../
    // character escape counts as one visible character at its closing slash.
    i32 visible = 0;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == 0) return i;
        if (text[i] == u'/') {
            const bool glyph = i + 1 < text.size() && text[i + 1] == u'&';
            const size_t end = text.find(u'/', i + 1);
            if (end == std::u16string_view::npos) return text.size();
            if (glyph) {
                if (visible == position) return end + 1;
                ++visible;
            }
            i = end + 1;
        } else {
            if (visible == position) return i;
            ++visible;
            ++i;
        }
    }
    return text.size();
}

bool System::insert(i32 index, i32 position, std::u16string_view source) {
    if (!entry(index)) return false;
    Entry& item = entries_[index];
    const auto offset = insertionOffset(item.text, position);
    if (!offset || item.text.size() + source.size() >= 65536) return false;
    // STR_StringGet_W can supply a pointer into the same store; copy before mutation.
    item.text.insert(*offset, std::u16string(source));
    return true;
}

std::optional<std::u16string_view> System::string(i32 index) const {
    const Entry* item = entry(index);
    return item ? std::optional<std::u16string_view>(item->text) : std::nullopt;
}

bool System::set3D(i32 index, u32 objectSerial, u8 option) {
    if (!entry(index)) return false;
    Entry& item = entries_[index];
    item.threeD = true;
    item.objectSerial = objectSerial;
    item.threeDOption = option;
    return true;
}

bool System::setOrder(i32 index, u8 order) {
    if (!entry(index)) return false;
    entries_[index].order = order;
    return true;
}

void System::reset() {
    for (Entry& item : entries_) item = {};
    material_ = nullptr;
    sources_.clear();
}

i32 System::selectMaterial(const void* material, std::vector<std::optional<GlyphSource>> sources) {
    if (material_ == material) return 0;
    reset();
    material_ = material;
    sources_ = std::move(sources);
    return i32(std::count_if(sources_.begin(), sources_.end(),
                             [](const auto& source) { return source.has_value(); }));
}

}  // namespace str
