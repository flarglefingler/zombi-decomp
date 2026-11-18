// Tools only, not in the original DLL: what the tools read of the effects: the weather (docs/gameplay/weather.md) and
// the rain on the third-person puppet, the gore events the log holds (docs/gameplay/gore.md) and the three floats of
// the material animation channel that matAnimChannelSet switched (the decay's clock, threshold and opacity).
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)

#include "Rabbids/Inspection/Tools.h"

#include "Abi/Inspection.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

namespace Rabbids::Inspection {

namespace {

// The weather manager's object lists the tools count (WeatherManager::listCount takes their ids, 0x102B8750's lists).
constexpr i32 kWeatherOutsideList = 5;  // WeatherInfo::outsideObjects
constexpr i32 kWeatherInsideList = 6;   // WeatherInfo::insideObjects

// The third-person puppet's rain effect items (HumanPuppetThird::fxItemRunning, one bit each in thirdFxRunning).
constexpr i32 kThirdFxItems = 3;

// The material animation's parameters of a channel's level (MATANIM_GetFloat / MATANIM_GetInt, docs/gameplay/gore.md:
// the decay's putrefaction layer, 0x10265D90 starts it and 0x102661A0 reads it).
constexpr i32 kMatAnimClockParam = 0x1C;          // the layer's clock, set to 0 when it starts
constexpr i32 kMatAnimThresholdParam = 0x1D;      // the dissolve threshold (the decay effect is destroyed at 1)
constexpr i32 kMatAnimOpacityParam = 0x1E;        // the opacity (the outfit goes off at 1)
constexpr i64 kMatAnimLevelOnParam = 0x10000001;  // a level on or off (MATANIM_SetInt; Shape_Manager's kLevelEnable)

}  // namespace

WeatherInfo Tools::weatherGet() {
    WeatherInfo out;
    if (const WeatherManager* weather = WeatherManager::instance()) {
        out.present = true;
        out.covered = weather->covered();
        out.target = weather->state();
        out.value = weather->value();
        out.outsideObjects = weather->listCount(kWeatherOutsideList);
        out.insideObjects = weather->listCount(kWeatherInsideList);
        out.cone = weather->coneValue();
        out.inside = weather->insideValue();
        out.cameraRainSerial = weather->cameraRainSerial();
        out.cameraRainRendered = weather->cameraRainRendered();
        out.cameraRainActiveLayers = weather->cameraRainActiveLayers();
        out.cameraRainGroups = weather->cameraRainGroups();
        out.onLensEmitterMask = weather->onLensEmitterMask();
        out.coneLightAlpha = weather->coneLightAlpha();
        out.coneHeavyAlpha = weather->coneHeavyAlpha();
        out.drcGate = weather->drcGate();
        out.drcRendered = weather->drcRainRendered();
        out.drcActiveLayers = weather->drcRainActiveLayers();
        out.drcScale = weather->drcRainScale();
        const PlayerManager* playerManager = PlayerManager::instance();
        const Player* player = playerManager ? playerManager->player(0) : nullptr;
        if (const auto* third =
                player && player->actor ? dynamic_cast<const HumanPuppetThird*>(player->actor->puppet()) : nullptr) {
            out.thirdFxRunning = 0;
            for (i32 item = 0; item < kThirdFxItems; item++) {
                if (third->fxItemRunning(item)) out.thirdFxRunning |= 1 << item;
                out.thirdFxKept[item] = i32(third->fxItemEffects(item));
            }
        }
    }

    return out;
}

i32 Tools::goreEventsGet(GoreEvent* out, i32 maxCount) {
    i32 count = 0;
    for (const GoreEvent& goreEvent : goreLogTake()) {
        if (count >= maxCount) break;
        out[count++] = goreEvent;
    }

    return count;
}

bool Tools::matAnimChannelGet(f32 out[3]) {
    const ai::AIFunctionTable& functionTable = *g_AIFunctionTable;
    if (matAnimPuppet_) {
        // 0x10274290 -> 0x1027AB70: the channel's first entry whose object renders and whose level is on
        const Shape_Manager* shapeManager = instanceOf<Shape_Manager>(matAnimPuppet_->object);
        if (!shapeManager || !shapeManager->channelOn(matAnimChannel_)) return false;
        out[0] = matAnimPuppet_->channelFloatGet(matAnimChannel_, kMatAnimClockParam);
        out[1] = matAnimPuppet_->channelFloatGet(matAnimChannel_, kMatAnimThresholdParam);
        out[2] = matAnimPuppet_->channelFloatGet(matAnimChannel_, kMatAnimOpacityParam);

        return true;
    }

    // As 0x1027AB70 reads one: the first level that's on (MATANIM_GetInt 0x10000001) of an object
    // that renders (OBJ_IsRender)
    for (const MatAnimLevel& level : matAnimLevels_) {
        if (!functionTable.OBJ_IsRender(level.object) ||
            functionTable.MATANIM_GetInt(level.inst, level.level, kMatAnimLevelOnParam) != 1)
            continue;
        out[0] = functionTable.MATANIM_GetFloat(level.inst, level.level, kMatAnimClockParam);
        out[1] = functionTable.MATANIM_GetFloat(level.inst, level.level, kMatAnimThresholdParam);
        out[2] = functionTable.MATANIM_GetFloat(level.inst, level.level, kMatAnimOpacityParam);

        return true;
    }

    return false;
}

}  // namespace Rabbids::Inspection
