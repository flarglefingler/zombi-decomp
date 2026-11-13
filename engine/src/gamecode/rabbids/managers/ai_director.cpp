#include "rabbids/managers/ai_director.h"

#include <cstdio>
#include <cstdlib>

#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"

namespace rabbids {

AIDirector::AIDirector(const reflx::View&) {
    // 0x102A0A20 (its reflected fields aren't read: nothing here uses them)
}

AIDirector::~AIDirector() {
    if (AIManager* m = AIManager::instance(); m && m->director() == this) m->directorSet(nullptr);
}

void AIDirector::zd_Init() {
    // vt+0x0C (0x102A05D0): the AI manager's +0x60 (then the engine's settings block registered, the
    // 0xEB4ABFA0 type: nothing here reads it)
    if (AIManager* m = AIManager::instance()) m->directorSet(this);
}

void AIDirector::start() {
    // 0x1029F3C0: MTH_RandSeedSet(MTH_IntRand(0, 100000)), the low word's sign carried into the high
    const i64 seed = i64(i32(g_AIFunctionTable->MTH_IntRand(0, 100000)));
    g_AIFunctionTable->MTH_RandSeedSet(seed);
    // (ours) ZD_DIRECTOR_TRACE=1: the seed, to stdout (tools/check_ai_director.py, docs/engine.md)
    if (std::getenv("ZD_DIRECTOR_TRACE")) std::printf("ai-director start: reseed %d\n", int(seed));
}

}  // namespace rabbids
