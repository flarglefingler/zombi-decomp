#pragma once

#include <string>

#include "abi/ai_model.h"
#include "abi/fire.h"
#include "rabbids/reflx/reflection.h"

// rabbids::FireLocalizer (hash 0xDD4F10E0, size 0x38, registration 0x1024FA40, constructor
// 0x1024FA10, vtables 0x103452D8 / 0x10345320 / 0x1034534C; its defaults rabbids_FireLocalizer.rflxi):
// the texts FIRe's Localizer.getText asks for. No object holds one: the exe's FIRe localizer makes
// it by name (0x710380 -> 0x61DEC0: "<the first AI library>::FireLocalizer", 0x61E310) on its own
// AI modifier, and its lookup (0x708280) asks the instance's vt+0x3C for the localizer (its +0x30)
// and calls that one's vt+4 (0x1024F640).
namespace rabbids {

class FireLocalizer final : public ai::Model, public FIRe::Localizer {
public:
    static constexpr const char* kClassName = "rabbids::FireLocalizer";

    // 0x1024FA10 (the base's constructor, the three vtables)
    explicit FireLocalizer(const reflx::View& values);

    // vt+0x3C (0x1024F4C0): its +0x30
    FIRe::Localizer* zd_FireLocalizerGet() override { return this; }

    // +0x30's vt+4 (0x1024F640)
    const char* zd_Localize(const char* reference) override;

private:
    std::string text_;  // [I] the returned text's storage, until the next call (the original's is the TXT's)
};

}  // namespace rabbids
