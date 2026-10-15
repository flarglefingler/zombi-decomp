#include "rdp/modifier.h"

namespace rdp {

Modifier::Modifier(u32 fileKey, u32 worldKey, u32 headerFlags, const wor::RenderSettings& settings,
                   k3d::RenderParamsManager* manager)
    : obj::Modifier(kType, fileKey, worldKey), headerFlags_(headerFlags), settings_(settings), fileSettings_(settings),
      manager_(manager) {
    block_.key = fileKey;
    block_.priority = settings.priority;
    block_.viewports = settings.viewports;
    block_.groups = settings.groups;
    block_.fadeIn = fileFadeIn_ = settings.fadeIn;
    block_.fadeOut = fileFadeOut_ = settings.fadeOut;
    appliedSet((headerFlags & 1) != 0);  // 0x63EBC0
}

Modifier::~Modifier() {
    if (manager_) manager_->blockForget(&block_);
}

void Modifier::prepare() {
    // 0x747380: a world's block (flag 0x40) goes in the global list each frame; [I] an object's
    // (the volumes' list +0x4A84, once) isn't made here. 0x6A2270 calls it for the applied ones
    if (manager_ && applied()) manager_->globalAdd(&block_);
}

void Modifier::zd_Setf(u64 key, f32 value) {
    // 0x7AA910: param (the key's low 16 bits) 0x67..0x644 with index 0
    if ((key >> 16) != 0) return;
    switch (key & 0xFFFF) {
        case 0x67: block_.fadeIn = settings_.fadeIn = value; break;     // +8
        case 0x68: block_.fadeOut = settings_.fadeOut = value; break;   // +0xC
        case 0x6E: case 0x6F: case 0x70: case 0x71:                     // +0xB0..+0xBC
            settings_.precompGroups[(key & 0xFFFF) - 0x6E] = value;
            break;
        case 0x72: settings_.envIntensity = value; break;               // +0xC0
        default: break;
    }
}

void Modifier::zd_Reinit() {
    // 0x7475B0: 0x7479C0 copies +0x30 over +0x2C when the header has 0x10000; 0x63EBC0
    if (headerFlags_ & 0x10000) {
        block_.fadeIn = fileFadeIn_;
        block_.fadeOut = fileFadeOut_;
        settings_ = fileSettings_;
    }
    appliedSet((headerFlags_ & 1) != 0);
}

}  // namespace rdp
