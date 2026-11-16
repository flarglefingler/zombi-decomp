#include "Rabbids/Zombies/Spawning/Section_LD.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Zombies/Horde/AI_Horde.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Random.h"

// Section_LD (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   section_ld.cpp                     (no class of its own)
//   section_ld_methods.cpp             (no class of its own)
//   section_ld_path.cpp                (no class of its own)

namespace Rabbids {

namespace {

// Tools: ZD_SECTION_TRACE=1 prints each section's start, its path and what the path switched, to stdout
// (tools/check_section_ld.py, docs/engine.md)
bool trace() { return Gear::traceOn(Gear::Channel::Section); }

}  // namespace

Section_LD::LD_Path::LD_Path(const reflx::View& values) {
    // 0x102473A0's fields; the constructor is 0x102472E0
    name = values.stringField("m_Name").value_or("");
    for (size_t i = 0, n = values.arraySize("m_Mission_Autorised"); i < n; i++)
        missionsAutorised.push_back(i32(values.keyElement("m_Mission_Autorised", i).value_or(0)));
    for (size_t i = 0, n = values.arraySize("m_Objects"); i < n; i++)
        objects.push_back(values.keyElement("m_Objects", i).value_or(0));
    for (size_t i = 0, n = values.arraySize("m_TrigExec"); i < n; i++)
        trigExec.emplace_back(values.element("m_TrigExec", i));
    for (size_t i = 0, n = values.arraySize("m_RandomObjects"); i < n; i++) {
        const reflx::View e = values.element("m_RandomObjects", i);
        LD_RandomObjects random;
        for (size_t k = 0, m = e.arraySize("m_MinMax"); k < m && k < random.minMax.size(); k++) {
            const reflx::View p = e.element("m_MinMax", k);
            random.minMax[k].nbMin = p.i32Field("m_NbMin").value_or(0);
            random.minMax[k].nbMax = p.i32Field("m_NbMax").value_or(0);
        }

        for (size_t k = 0, m = e.arraySize("m_ObjectsList"); k < m; k++)
            random.objectsList.push_back(e.keyElement("m_ObjectsList", k).value_or(0));
        randomObjects.push_back(std::move(random));
    }
}

Section_LD::Section_LD(const reflx::View& values) {
    // 0x10247300; the values (registration 0x10247710)
    const Tuning t(values, kClassName);
    choice_ = t.i("Choice");
    pathForcedId_ = t.i("Path_Forced_Id");
    pathDisplayDbg_ = t.b("m_Path_Display_DBG");
    for (size_t i = 0, n = values.arraySize("m_ListOfLD_Path"); i < n; i++)
        paths_.emplace_back(values.element("m_ListOfLD_Path", i));
}

void Section_LD::init() {
    // [I] The triggers' methods are bound here, once the object has its modifiers (T70)
    for (LD_Path& path : paths_)
        for (ai::Trigger& trigger : path.trigExec) trigger.bind(modifier);
}

i32 Section_LD::datasetId() {
    // 0x10246DE0: the AI manager's director (+0x60), its +0x418 or, with the byte +0x424, its +0x41C. [I] The
    // original reads the director without a null check; without one, its constructor's -1
    const AIManager* manager = AIManager::instance();
    const AIDirector* director = manager ? manager->director() : nullptr;

    return director ? director->datasetId() : -1;
}

void Section_LD::start() {
    // 0x10247250 -> 0x10246DE0
    if (paths_.empty()) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const u32 key = object->saveKeyGet();
    const i32 dataset = datasetId();

    if (choice_ == 1) {
        // The paths whose id list holds the dataset's, in order
        std::vector<u32> candidates;
        for (u32 i = 0; i < paths_.size(); i++) {
            for (const i32 id : paths_[i].missionsAutorised) {
                if (id == dataset) {
                    candidates.push_back(i);
                    break;
                }
            }
        }

        if (trace())
            Gear::trace(Gear::Channel::Section,
                        "section-ld %08X start: choice %d dataset %d paths %zu candidates %zu\n", key, choice_, dataset,
                        paths_.size(), candidates.size());
        if (candidates.empty()) return;

        // MTH_IntRandSeed(0, candidates): the seeded generator's draw (the AI director's reseed), a byte of it
        // indexes the list
        const u32 draw = u32(ai.MTH_IntRandSeed(0, i64(candidates.size())));
        if (trace()) Gear::trace(Gear::Channel::Section, "section-ld %08X seeded draw %u\n", key, draw);
        const u32 pick = draw & 0xFF;
        if (pick >= candidates.size()) return;  // [I] (the original reads past its candidate list)
        chosen_ = candidates[pick];
        if (chosen_ < kCounters) counters_[chosen_]++;
        paths_[chosen_].apply(true, key);
    } else if (choice_ == 3) {
        // Path_Forced_Id, at most the last path (MTH_IntMin), a byte of it
        const u32 forced = u32(ai.MTH_IntMin(i64(pathForcedId_), i64(paths_.size()) - 1)) & 0xFF;
        if (trace())
            Gear::trace(Gear::Channel::Section, "section-ld %08X start: choice %d forced %d paths %zu\n", key, choice_,
                        pathForcedId_, paths_.size());
        chosen_ = forced;
        if (chosen_ < kCounters) counters_[chosen_]++;
        if (chosen_ >= paths_.size()) return;  // [I] (a negative id: the original reads past its paths)
        paths_[chosen_].apply(false, key);
    } else if (trace()) {
        Gear::trace(Gear::Channel::Section, "section-ld %08X start: choice %d paths %zu (none chosen)\n", key, choice_,
                    paths_.size());
    }
}

void Section_LD::update(f32) {
    // 0x10247260 (not in Ghidra's function list): the path display's debug. Each object of the chosen path's
    // m_Objects that is there gets its vt+0x18 (OBJ::posGet: the position, which nothing keeps)
    if (!pathDisplayDbg_ || chosen_ >= paths_.size()) return;
    for (const u32 objectKey : paths_[chosen_].objects) {
        OBJ* o = objectKey ? g_ai_EngineInterface->levelObjectGet(objectKey) : nullptr;
        if (o) o->posGet();
    }
}

// rabbids::Section_LD's script method (registration 0x10247710): Test_Section_LD_PathChosen.
namespace {

i32 pathChosen(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_Section_LD_PathChosen (0x10246BE0 -> 0x102471B0): the first int of the trigger's parameter struct equals
    // the path chosen last (+0x4C, 0 until one is). The registration's record names no parameter class and the DLL
    // names no field, so the first field of the struct is read, as a 32-bit integer
    const auto* section = dynamic_cast<const Section_LD*>(instance);
    const reflx::View* params = methodParams(p);
    if (!section || !params) return 0;
    const reflx::Node* root = params->rawNode();
    if (!root || root->children.empty() || root->children.front().value.size() < sizeof(i32)) return 0;
    i32 wanted = 0;
    std::memcpy(&wanted, root->children.front().value.data(), sizeof wanted);

    return wanted == i32(section->chosen()) ? 1 : 0;
}

// The registration's one record (0x10247710: {"Test_Section_LD_PathChosen", hash, 0, 0x10246BE0})
reflx::Method g_methods[] = {
    {"Test_Section_LD_PathChosen", 0, 0, &pathChosen},
};

}  // namespace

void Section_LD::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

// rabbids::Section_LD::LD_Path's application (0x10246F10): what a chosen path does to the level.
namespace {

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
