#include "Render/FireRecording.h"

#include <cstring>

#include "FIRe/FIRePlayer.h"
#include "FIRe/Movie.h"

namespace Host::Render {
namespace {

// The vertex formats' sizes (0x4BF970)
constexpr u32 kVertexSizeXY = 8;
constexpr u32 kVertexSizeXYColor = 12;
constexpr u32 kVertexSizeXYUV = 16;
constexpr u32 kVertexSizeXYUVColor = 20;

u32 vertexBytes(LyN::FIRe::VertexFormat format) {
    switch (format) {
        case LyN::FIRe::VertexFormat::XY:
            return kVertexSizeXY;
        case LyN::FIRe::VertexFormat::XYUV:
            return kVertexSizeXYUV;
        case LyN::FIRe::VertexFormat::XYColor:
            return kVertexSizeXYColor;
        case LyN::FIRe::VertexFormat::XYUVColor:
            return kVertexSizeXYUVColor;
    }

    return kVertexSizeXY;
}

}  // namespace

FireRecording FireRecording::record(LyN::FIRe::Player& player, u32 displayWidth, u32 displayHeight) {
    FireRecording recording;
    recording.displayWidth_ = displayWidth;
    recording.displayHeight_ = displayHeight;
    recording.flags_ = player.flags();
    recording.stage_ = player.movie().stage();
    player.draw(recording);

    return recording;
}

void FireRecording::drawTriangles(const LyN::FIRe::DrawState& state, LyN::FIRe::VertexFormat format,
                                  const void* vertices, u32 count) {
    Call call(Call::Kind::Draw);
    call.state = state;
    call.format = format;
    call.count = count;
    call.offset = vertices_.size();
    const size_t bytes = size_t(count) * vertexBytes(format);
    vertices_.resize(call.offset + bytes);
    if (bytes) std::memcpy(vertices_.data() + call.offset, vertices, bytes);

    // The ramp is the player's: its copy is kept once per ramp (a gradient's id is a hash of its key)
    call.state.ramp = nullptr;
    if (state.ramp) {
        for (size_t i = 0; i < ramps_.size() && call.ramp < 0; ++i)
            if (ramps_[i].id == state.ramp->id) call.ramp = i32(i);
        if (call.ramp < 0) {
            call.ramp = i32(ramps_.size());
            ramps_.push_back(*state.ramp);
        }
    }

    calls_.push_back(std::move(call));
}

void FireRecording::replay(LyN::FIRe::RenderDevice& device) const {
    for (const Call& call : calls_) {
        switch (call.kind) {
            case Call::Kind::BeginDisplay:
                device.beginDisplay();
                break;
            case Call::Kind::EndDisplay:
                device.endDisplay();
                break;
            case Call::Kind::Draw: {
                LyN::FIRe::DrawState state = call.state;
                state.ramp = call.ramp >= 0 ? &ramps_[size_t(call.ramp)] : nullptr;
                device.drawTriangles(state, call.format, vertices_.data() + call.offset, call.count);
                break;
            }
            case Call::Kind::BeginSubmitMask:
                device.beginSubmitMask();
                break;
            case Call::Kind::NextNestedMask:
                device.nextNestedMask();
                break;
            case Call::Kind::EndSubmitMask:
                device.endSubmitMask();
                break;
            case Call::Kind::DisableMask:
                device.disableMask();
                break;
        }
    }
}

}  // namespace Host::Render
