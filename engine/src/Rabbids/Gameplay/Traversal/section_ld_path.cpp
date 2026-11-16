// rabbids::Section_LD::LD_Path's application (0x10246F10): what a chosen path does to the level.

#include <array>
#include <cstdio>
#include <cstdlib>

#include "Rabbids/Gameplay/Traversal/Section_LD.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Random.h"
#include "Gear/Logging/Trace.h"

namespace Rabbids {

namespace {

// Tools: ZD_SECTION_TRACE=1 (section_ld.cpp)
bool trace() { return Gear::traceOn(Gear::Channel::Section); }

// An object a path names: the level's object of its key, null when the key is 0 or the state doesn't load it (the
// original's handle: its count (+8) above 0 and its object (+4))
OBJ* resolve(u32 key) { return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr; }

// OBJ_ControlApplySet, then OBJ_ControlRenderSet, with the same value (0x10246F43..0x10246F81)
void objectSwitch(OBJ* object, bool on, u32 sectionKey, u32 key) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const int wasApply = int(ai.OBJ_IsApply(object));
    const int wasRender = int(ai.OBJ_IsRender(object));

    ai.OBJ_ControlApplySet(object, on ? 1 : 0);
    ai.OBJ_ControlRenderSet(object, on ? 1 : 0);
    if (trace())
        Gear::trace(Gear::Channel::Section, "section-ld %08X object %08X switched %d: apply %d -> %d render %d -> %d\n",
                    sectionKey, key, on ? 1 : 0, wasApply, int(ai.OBJ_IsApply(object)), wasRender,
                    int(ai.OBJ_IsRender(object)));
}

}  // namespace

void Section_LD::LD_Path::apply(bool on, u32 sectionKey) {
    // 0x10246F10. `on` is its byte argument: 1 from the start of Choice 1, 0 from Choice 3's
    if (trace())
        Gear::trace(Gear::Channel::Section,
                    "section-ld %08X path '%s' apply %d: %zu objects, %zu triggers, %zu random lists\n", sectionKey,
                    name.c_str(), on ? 1 : 0, objects.size(), trigExec.size(), randomObjects.size());

    // m_Objects: each one that's there
    for (const u32 key : objects)
        if (OBJ* object = resolve(key)) objectSwitch(object, on, sectionKey, key);

    // m_TrigExec: each trigger with a method run (0x102FE8D0)
    for (const ai::Trigger& trigger : trigExec) {
        if (!trigger.hasMethod()) continue;
        const i32 result = trigger.run();
        if (trace())
            Gear::trace(Gear::Channel::Section, "section-ld %08X trigger %08X result %d\n", sectionKey,
                        trigger.operation(), result);
    }

    // m_RandomObjects: the game manager's +0x34 (m_MapType, the MapOverwriter's) picks the pair of the list's
    // m_MinMax. [I] The original reads the pair at that index whatever it is (the two pairs, then the list's
    // header); the data has map types 0 and 1 only, a bigger one leaves the lists alone here
    const GameManager* manager = GameManager::instance();
    const i32 mapType = manager ? manager->mapType() : 0;
    for (const LD_RandomObjects& random : randomObjects) {
        if (mapType < 0 || size_t(mapType) >= random.minMax.size()) continue;
        const i32 lo = random.minMax[size_t(mapType)].nbMin;
        const i32 hi = random.minMax[size_t(mapType)].nbMax;
        const i32 count = i32(random.objectsList.size());

        // A pair that is empty, negative or bigger than the list draws nothing
        if (!(lo <= hi && 0 <= lo && 0 < hi && hi <= count)) continue;

        // How many: lo + a draw of the gamecode's 17-bit generator (DAT_1035C010) modulo the span
        const u32 stateBefore = g_zd_Random.state;
        const i32 n = lo + i32(g_zd_Random.step()) % (hi - lo + 1);

        // Which: n draws, each modulo the list's size; one already taken moves on to the next place, which wraps
        // to 0 at n, not at the list's size (the original's: a pick can fall past the list, which then switches
        // fewer objects than n; docs/known-bugs.md)
        std::array<u8, 128> picked{};
        for (i32 left = n; 0 < left; left--) {
            const i32 start = i32(g_zd_Random.step()) % count;
            i32 at = start;
            while (picked[size_t(at)] == 1) {
                at++;
                if (at == n) at = 0;
                if (at == start) break;
            }

            picked[size_t(at)] = 1;
        }

        if (trace()) {
            Gear::trace(Gear::Channel::Section,
                        "section-ld %08X random state %u count %d min %d max %d map-type %d n %d picks", sectionKey,
                        stateBefore, count, lo, hi, mapType, n);
            for (i32 i = 0; i < i32(picked.size()); i++)
                if (picked[size_t(i)]) Gear::trace(Gear::Channel::Section, " %d", i);
            Gear::trace(Gear::Channel::Section, " state-after %u\n", g_zd_Random.state);
        }

        for (i32 i = 0; i < count; i++) {
            if (!picked[size_t(i)]) continue;
            const u32 key = random.objectsList[size_t(i)];
            if (OBJ* object = resolve(key)) objectSwitch(object, on, sectionKey, key);
        }
    }
}

}  // namespace Rabbids
