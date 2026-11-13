#include "debugfeatures/debug_features.h"

#include <algorithm>
#include <cstdio>

#include "abi/tools.h"
#include "core/debug_switches.h"
#include "devconsole/text_renderer.h"
#include "render/renderer.h"
#include "tools/player_session.h"

namespace debugfeatures {

struct DebugFeatures::Impl {
    // The renderer's second overlay: the lines of the last frame
    void draw(void* commandBuffer, void* texture, u32 width, u32 height) {
        tools::PlayerSession* session = session_ ? session_() : nullptr;
        if (!session) return;
        zd_DebugTextLine lines[256];
        const i32 n = session->debugTextGet(lines, 256);
        if (n <= 0) return;
        const bool menu = session->debugMenuActive();
        // 36 lines to the height: 20 pixels at 720p
        const f32 font = std::max(10.0f, f32(height) / 36.0f);
        text_.begin(width, height, font);
        if (menu) text_.rect(0, 0, f32(width), f32(height), {0, 0, 0, 150});
        for (i32 i = 0; i < n; ++i) {
            const zd_DebugTextLine& l = lines[i];
            text_.text(l.x * f32(width), l.y * f32(height), l.text,
                       {u8(l.argb >> 16), u8(l.argb >> 8), u8(l.argb), u8(l.argb >> 24)});
        }
        text_.draw(commandBuffer, texture);
    }

    std::function<tools::PlayerSession*()> session_;
    devconsole::TextRenderer text_;
};

DebugFeatures::DebugFeatures() : impl_(std::make_unique<Impl>()) {
    const std::string line = core::debugStartupLine();
    if (!line.empty()) std::fprintf(stderr, "%s\n", line.c_str());
}

DebugFeatures::~DebugFeatures() = default;

bool DebugFeatures::on() const {
    return core::debugFeature(core::DebugFeature::Menu) || core::debugFeature(core::DebugFeature::Displays);
}

void DebugFeatures::attach(render::Renderer* renderer, std::function<tools::PlayerSession*()> session) {
    impl_->session_ = std::move(session);
    if (!on() || !renderer) return;
    Impl* m = impl_.get();
    renderer->setDebugOverlay([m](void* cb, void* texture, u32 w, u32 h) { m->draw(cb, texture, w, h); });
}

}  // namespace debugfeatures
