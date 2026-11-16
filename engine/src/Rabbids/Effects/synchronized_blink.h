#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::SynchronizedBlink (hash 0xB09DF778, size 0xE0, registration 0x1024C1B0, constructor
// 0x1024B540, vtable 0x10344D10; base rabbids::AIRoot): a light that blinks on a curve, its light
// modifiers' multiplier, its visuals' material layers' colour alpha and its lens flares driven by
// the same value, with a beep each time the value rises past 0.85. The doors' warning lights (the
// Prepper doors' red lights while the scanner hacks them: their sequencers switch it on with
// Exec_MdfActive). docs/gameplay/scanner.md 5.
namespace rabbids {

class SynchronizedBlink final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SynchronizedBlink";

    explicit SynchronizedBlink(const reflx::View& values);

    // vt+0x18 (0x1024BC70): the clock at 0, the sound helper initialised on the object's kits
    // (0x10039B30) and item 0 played into the blink's list; each light's multiplier (MDF_Getf 1),
    // each material layer's colour alpha (MATANIM_GetFloat 0x10006) taken as its full value, the
    // lens flares' set to 0
    void start() override;

    // vt+0x1C (AIRoot's 0x10251910): vt+0x48 (0x1024B810, update()); vt+0x4C and vt+0x50 do nothing
    void update(f32 dt) override { blinkUpdate(dt); }

private:
    // 0x1024B810
    void blinkUpdate(f32 dt);

    // +0x40 m_Struct_Light: {+0 m_Light_Object, +8 m_Light_InitValue} (12 bytes); the start
    // replaces the value with the light's multiplier
    struct Light {
        u32 object = 0;
        f32 initValue = 0;
    };

    // +0x50 m_Struct_Matanim: {+0 m_Matanim_Object, +0xC m_Matanim_Layers} (0x18 bytes); a layer
    // {+0 m_Layer: the visual's .mat entry, +4 m_InitAlphaValue}, the start replacing the value with
    // the layer's colour alpha
    struct Layer {
        i32 layer = 0;
        f32 initAlpha = 0;
    };

    struct Matanim {
        u32 object = 0;
        std::vector<Layer> layers;
    };

    f32 m_Timer_Blink = 0;            // +0x30 m_Timer_Blink: the curve's length in seconds
    bool m_Timer_Loop = false;        // +0x34 m_Timer_Loop
    MathCurve* m_Curve_Blink = nullptr;  // +0x38 m_Curve_Blink (none: the update does nothing)
    std::vector<Light> lights_;     // +0x40
    std::vector<Matanim> matanims_; // +0x50
    std::vector<u32> m_Lens_Object;       // +0x60 m_Lens_Object

    f32 time_ = 0;                  // +0x70
    f32 last_ = 0;                  // +0x78: the value of the last near-0 crossing (item 1)
    bool played_ = false;           // +0x7C: item 0 played this frame
    SoundInstanceList blink_{{0}, 0};  // +0x80 (one slot, 0, as the constructor's)
    SoundKitPlayer sounds_;      // +0x94
    bool above_ = false;            // +0xD8: the value at or above 0.85 (item 2 played on the way up)
};

}  // namespace rabbids
