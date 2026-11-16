#include "Rabbids/Managers/ai_director.h"

#include <cstdio>
#include <cstdlib>

#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Rabbids {

AIDirector::AIDirector(const reflx::View&) {
    // 0x102A0A20 (its reflected fields aren't read: nothing here uses them)
}

AIDirector::~AIDirector() {
    if (AIManager* m = AIManager::instance(); m && m->director() == this) m->directorSet(nullptr);
}

void AIDirector::init() {
    // vt+0x0C (0x102A05D0): the AI manager's +0x60 (then the engine's settings block registered, the
    // 0xEB4ABFA0 type: nothing here reads it)
    if (AIManager* m = AIManager::instance()) m->directorSet(this);
}

void AIDirector::directorStart() {
    // 0x1029F3C0: first the settings' copy (+0x314 to +0x394: not mirrored) and the mission a script set (+0x41C)
    // over the dataset id unless it is -1, then MTH_RandSeedSet(MTH_IntRand(0, 100000)), the low word's sign
    // carried into the high
    if (missionForced_ != -1) dataset_ = missionForced_;
    const i64 seed = i64(i32(g_AIFunctionTable->MTH_IntRand(0, 100000)));
    g_AIFunctionTable->MTH_RandSeedSet(seed);

    // (ours) ZD_DIRECTOR_TRACE=1: the seed, to stdout (tools/check_ai_director.py, docs/engine.md)
    if (Gear::switchGet("ZD_DIRECTOR_TRACE")) std::printf("ai-director start: reseed %d\n", int(seed));
}

void AIDirector::missionSet(i32 mission) {
    // 0x1029F360 (Exec_AIDirector_MissionSet's body)
    missionSet_ = true;
    missionForced_ = mission;
    g_AIFunctionTable->WOR_Reinit();
}

namespace {

// A parameter's Param_Mission: [I] the registration's field type (0x1029A710) isn't traced to a plain int or a
// data::EnumRef struct, so either is read (no trigger of the data calls the methods)
i32 missionOf(const reflx::View& v) {
    if (const std::optional<i32> plain = v.i32Field("Param_Mission")) return *plain;
    return enumValue(v, "Param_Mission");
}

// Exec_AIDirector_MissionSet (0x1029ABF0 -> 0x1029F360): the parameters are rabbids::AIDirector::OneParam (hash
// 0xCD98175D, registration 0x102A1B10): Param_Mission at +0, an enumeration's value; the SCR stock's first word in
// its place (the method's second path, which reads the stock's first word)
i32 execMissionSet(ai::Model* m, const reflx::MethodParams* p) {
    auto* director = dynamic_cast<AIDirector*>(m);
    if (!director) return 0;
    i32 mission = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        mission = i32(stockWord(stock, 0));
    } else if (const reflx::View* v = methodParams(p)) {
        mission = missionOf(*v);
    } else {
        return 0;  // (the original returns 0 when the parameters hold nothing)
    }

    director->missionSet(mission);
    return 1;
}

// Test_AIDirector_MissionGet (0x1029AC20 -> 0x1029FDB0): rabbids::AIDirector::TwoParam (hash 0xF9A86FFF, registration
// 0x102A1B90): Param_Mission at +0 and Param_Inverse at +4 (the SCR stock's words 0 and 1)
i32 testMissionGet(ai::Model* m, const reflx::MethodParams* p) {
    const auto* director = dynamic_cast<const AIDirector*>(m);
    if (!director) return 0;
    i32 mission = 0;
    bool inverse = false;
    if (const auto stock = methodStock(p); !stock.empty()) {
        mission = i32(stockWord(stock, 0));
        inverse = stockWord(stock, 4) != 0;
    } else if (const reflx::View* v = methodParams(p)) {
        mission = missionOf(*v);
        inverse = v->boolField("Param_Inverse").value_or(false);
    } else {
        return 0;
    }

    return director->missionIs(mission, inverse) ? 1 : 0;
}

reflx::Method g_methods[] = {
    {"Test_AIDirector_MissionGet", 0, 0, &testMissionGet},
    {"Exec_AIDirector_MissionSet", 0, 0, &execMissionSet},
};

}  // namespace

void AIDirector::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace Rabbids
