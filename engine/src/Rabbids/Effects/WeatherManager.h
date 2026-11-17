#pragma once

// WeatherManager (rabbids::WeatherManager, 0x102BB210): the rain. It holds the weather state (dry, light, heavy:
// stateSet; the level's Exec_*Weather natives and the MapOverwriter set it), the value 0..2 that follows it
// (managerUpdate, 0x102B9220) and the rain objects of object lists 5 and 6 that the value drives; the readers below
// (state, value, covered, the camera rain's probes) are the tools' and the gamecode's window on it.
// Was: weather_manager.h (the implementation: WeatherManager.cpp, was weather_manager.cpp).
// Docs: docs/gameplay/weather.md; docs/known-bugs.md #166, #167, #168; docs/deviations.md T106.

#include <array>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Abi/Navigation.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

// rabbids::WeatherManager, 0x102BB210 (hash B867B7CC, vtable 0x1034B648). The kit's
// Mng_Weather.obj drives weather from the map overwriter and the level's sequencers.
class WeatherManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::WeatherManager";
    explicit WeatherManager(const reflx::View& values);
    ~WeatherManager() override;
    void reset() override;  // 0x102B85C0
    void init() override;   // attach at 0x102BB1C0
    void managerUpdate(f32 dt);       // 0x102B9220, AIManager +0x84
    static void methodsRegister();
    static WeatherManager* instance();

    void stateSet(i32 target);  // 0x102B91D0 / 0x102B8700 / 0x102B8570

    // 0x102B8750 from the loading manager's 0x10284D70 once a streamed load commits: the lists
    // rebuilt and the current state applied again over them
    void areaLoaded();

    // 0x102B8A60: the DRC cone's gate, which each aim application's activation sets (0x101DB490)
    void drcGateSet(bool on);
    bool drcGate() const { return drcGate_; }  // +0x11C
    i32 state() const { return target_; }      // +0xDC
    f32 value() const { return value_; }        // +0xD4
    bool covered() const { return !outside_; }  // +0xE0 is outside/exposed (0x102B9220)
    i32 listCount(i32 list) const { return list >= 5 && list <= 6 ? i32(lists_[size_t(list - 5)].size()) : 0; }
    f32 coneValue() const { return coneValue_; }
    f32 insideValue() const { return insideValue_; }
    u32 cameraRainSerial() const;
    bool cameraRainRendered() const;
    i32 cameraRainActiveLayers() const;
    u32 cameraRainGroups() const;
    u32 onLensEmitterMask() const { return onLensEmitterMask_; }  // tool: last 0x102BA5F0 selection

    // tool: the DRC cone (+0x68) rendered, its active layers, its X axis's length (its scale)
    bool drcRainRendered() const;
    i32 drcRainActiveLayers() const;
    f32 drcRainScale() const;
    f32 coneLightAlpha() const;
    f32 coneHeavyAlpha() const;

private:
    void listsRebuild();  // 0x102B8750 (its lists' part)
    void activate();      // 0x102B8BB0
    void deactivate();    // 0x102B8F00
    void particlesSet();  // 0x102BACF0
    void particlesSelect(MDF* par);  // 0x102B8E00
    void visualMaterialSet(MDF* visual, f32 light, f32 heavy);  // 0x102BA240 per instance
    void materialSet(OBJ* object, f32 light, f32 heavy);  // ... on each visual
    void materialsUpdate();  // 0x102BA420
    void splashesUpdate();   // 0x102BAF10
    void soundParamsUpdate();  // 0x102BB140
    void shelterUpdate();     // 0x102B8330
    void insideMaterialsUpdate(f32 dt);  // 0x102B9F80
    void coneUpdate(f32 dt);    // 0x102B9BE0
    void cameraPlace();         // 0x102B96F0
    void onLensUpdate();        // 0x102BA5F0
    void broadcast();           // 0x102BAB30
    void playersExposure(bool exposed, i32 channel);  // 0x102B9220's per-player part

    f32 lightTime_ = 0, heavyTime_ = 0;  // +0x30/+0x34
    std::array<MathCurve*, 2> objectAlpha_{};  // +0x38/+0x40
    std::array<MathCurve*, 2> coneAlpha_{};    // +0x50/+0x58
    std::array<MathCurve*, 2> insideAlpha_{};  // +0x94/+0x9C
    std::array<MathCurve*, 2> splashCoeff_{}; // +0xA4/+0xAC
    f32 coneBlendIn_ = 0, coneBlendOut_ = 0, insideBlendIn_ = 0, insideBlendOut_ = 0;
    u32 cameraRainKey_ = 0, cameraRainDrcKey_ = 0, onLensKey_ = 0;
    MathCurve* cameraAngle_ = nullptr;
    f32 onLensAngle_ = 0, onLensDelay_ = 0, onLensDelayCurrent_ = 0;
    std::array<std::vector<OBJRef*>, 2> lists_;  // +0xB8 / +0xC8: LST lists 5 / 6
    i32 previous_ = 0, target_ = 0;  // +0xD8/+0xDC
    f32 value_ = 0;                   // +0xD4
    bool outside_ = false;           // +0xE0: projected onto outdoor navmesh layer 5
    bool changed_ = false;           // +0xE1
    bool active_ = false;            // +0xE2
    bool forceUpdate_ = true;        // +0xE3: first update after reset
    bool lensLatch_ = false, lensLatched_ = false;  // +0xE4, +0xE6 (0x102BA5F0; no reader traced)
    bool zeroed_ = false;            // +0xE5: the dry fade's end has deactivated the visuals
    f32 lightAlpha_ = 0, heavyAlpha_ = 0;  // +0xEC/+0xF0
    f32 insideValue_ = 0, insideGoal_ = 0;  // +0x114, +0x118
    f32 coneValue_ = 0, coneGoal_ = 0;      // +0x104, +0x108
    f32 coneLight_ = 0, coneHeavy_ = 0;     // +0xFC, +0x100: the cone curves' last alphas
    bool drcGate_ = false;                  // +0x11C
    OBJRef* cameraRain_ = nullptr;  // +0x60
    OBJRef* cameraRainDrc_ = nullptr;  // +0x68
    OBJRef* onLens_ = nullptr;  // +0x78
    u32 onLensEmitterMask_ = 0;
    navigation::Path* shelterPath_ = nullptr;  // +0x120
};

}  // namespace Rabbids
