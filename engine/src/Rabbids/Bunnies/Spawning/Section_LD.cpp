#include "Rabbids/Bunnies/Spawning/Section_LD.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Bunnies/Horde/AI_Horde.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/MsvcRuntime.h"

// The code of rabbids::Section_LD (Section_LD.h): the level-design section that switches objects on or off at the
// world's start by a chosen path. Three parts, in this order:
//   - the section itself: its fields, the path's choice at the start (0x10246DE0) and the path display's debug;
//   - its one script method, Test_Section_LD_PathChosen (0x10246BE0 -> 0x102471B0), registered by methodsRegister;
//   - LD_Path::apply (0x10246F10): what a chosen path does to the level.
// ZD_SECTION_TRACE=1 prints the choice and what the path switched (the one helper shared by the parts, trace()).
// Was: section_ld.cpp, section_ld_methods.cpp, section_ld_path.cpp (wave 4.2).
// docs/levels.md, docs/engine.md (tools/check_section_ld.py), docs/known-bugs.md.

namespace Rabbids {

namespace {

// Tools: ZD_SECTION_TRACE=1 prints each section's start, its path and what the path switched, to stdout
// (tools/check_section_ld.py, docs/engine.md)
bool trace() { return Gear::traceOn(Gear::Channel::Section); }

// The section's Choice values (+0x30)
constexpr i32 kChoiceRandomPath = 1;  // a path at random among those whose ids hold the dataset's
constexpr i32 kChoiceForcedPath = 3;  // Path_Forced_Id's

// A byte of a draw or of the forced id indexes the paths (0x10246DE0)
constexpr u32 kIndexByteMask = 0xFF;

// [I] The size of the flags that mark the objects of a random list already picked (the DLL's own size isn't traced)
constexpr size_t kPickedFlagsSize = 128;

}  // namespace

Section_LD::LD_Path::LD_Path(const reflx::View& values) {
    // 0x102473A0's fields; the constructor is 0x102472E0
    name = values.stringField("m_Name").value_or("");
    for (size_t i = 0, count = values.arraySize("m_Mission_Autorised"); i < count; i++) {
        missionsAutorised.push_back(i32(values.keyElement("m_Mission_Autorised", i).value_or(0)));
    }

    for (size_t i = 0, count = values.arraySize("m_Objects"); i < count; i++) {
        objects.push_back(values.keyElement("m_Objects", i).value_or(0));
    }

    for (size_t i = 0, count = values.arraySize("m_TrigExec"); i < count; i++) {
        trigExec.emplace_back(values.element("m_TrigExec", i));
    }

    for (size_t i = 0, count = values.arraySize("m_RandomObjects"); i < count; i++) {
        const reflx::View entry = values.element("m_RandomObjects", i);
        LD_RandomObjects random;

        for (size_t pair = 0, pairCount = entry.arraySize("m_MinMax"); pair < pairCount && pair < random.minMax.size();
             pair++) {
            const reflx::View minMax = entry.element("m_MinMax", pair);
            random.minMax[pair].nbMin = minMax.i32Field("m_NbMin").value_or(0);
            random.minMax[pair].nbMax = minMax.i32Field("m_NbMax").value_or(0);
        }

        for (size_t object = 0, objectCount = entry.arraySize("m_ObjectsList"); object < objectCount; object++) {
            random.objectsList.push_back(entry.keyElement("m_ObjectsList", object).value_or(0));
        }

        randomObjects.push_back(std::move(random));
    }
}

Section_LD::Section_LD(const reflx::View& values) {
    // 0x10247300; the values (registration 0x10247710)
    const Tuning tuning(values, kClassName);
    choice_ = tuning.readInt("Choice");
    pathForcedId_ = tuning.readInt("Path_Forced_Id");
    pathDisplayDbg_ = tuning.readBool("m_Path_Display_DBG");

    for (size_t i = 0, count = values.arraySize("m_ListOfLD_Path"); i < count; i++) {
        paths_.emplace_back(values.element("m_ListOfLD_Path", i));
    }
}

void Section_LD::init() {
    // [I] The triggers' methods are bound here, once the object has its modifiers (T70)
    for (LD_Path& path : paths_) {
        for (ai::Trigger& trigger : path.trigExec) trigger.bind(modifier);
    }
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

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    const u32 key = object->saveKeyGet();
    const i32 dataset = datasetId();

    if (choice_ == kChoiceRandomPath) {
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
        const u32 draw = u32(aiTable.MTH_IntRandSeed(0, i64(candidates.size())));
        if (trace()) Gear::trace(Gear::Channel::Section, "section-ld %08X seeded draw %u\n", key, draw);

        const u32 pick = draw & kIndexByteMask;
        if (pick >= candidates.size()) return;  // [I] (the original reads past its candidate list)

        chosen_ = candidates[pick];
        if (chosen_ < kCounters) counters_[chosen_]++;
        paths_[chosen_].apply(true, key);
    } else if (choice_ == kChoiceForcedPath) {
        // Path_Forced_Id, at most the last path (MTH_IntMin), a byte of it
        const u32 forced = u32(aiTable.MTH_IntMin(i64(pathForcedId_), i64(paths_.size()) - 1)) & kIndexByteMask;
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
        OBJ* pathObject = objectKey ? g_ai_EngineInterface->levelObjectGet(objectKey) : nullptr;
        if (pathObject) pathObject->posGet();
    }
}

// rabbids::Section_LD's script method (registration 0x10247710): Test_Section_LD_PathChosen.
namespace {

i32 pathChosen(ai::Model* instance, const reflx::MethodParams* methodParameters) {
    // Test_Section_LD_PathChosen (0x10246BE0 -> 0x102471B0): the first int of the trigger's parameter struct equals
    // the path chosen last (+0x4C, 0 until one is). The registration's record names no parameter class and the DLL
    // names no field, so the first field of the struct is read, as a 32-bit integer
    const auto* section = dynamic_cast<const Section_LD*>(instance);
    const reflx::View* parameters = methodParams(methodParameters);
    if (!section || !parameters) return 0;

    const reflx::Node* root = parameters->rawNode();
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
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    const int wasApply = int(aiTable.OBJ_IsApply(object));
    const int wasRender = int(aiTable.OBJ_IsRender(object));

    aiTable.OBJ_ControlApplySet(object, on ? 1 : 0);
    aiTable.OBJ_ControlRenderSet(object, on ? 1 : 0);
    if (trace())
        Gear::trace(Gear::Channel::Section, "section-ld %08X object %08X switched %d: apply %d -> %d render %d -> %d\n",
                    sectionKey, key, on ? 1 : 0, wasApply, int(aiTable.OBJ_IsApply(object)), wasRender,
                    int(aiTable.OBJ_IsRender(object)));
}

}  // namespace

void Section_LD::LD_Path::apply(bool on, u32 sectionKey) {
    // 0x10246F10. `on` is its byte argument: 1 from the start of Choice 1, 0 from Choice 3's
    if (trace())
        Gear::trace(Gear::Channel::Section,
                    "section-ld %08X path '%s' apply %d: %zu objects, %zu triggers, %zu random lists\n", sectionKey,
                    name.c_str(), on ? 1 : 0, objects.size(), trigExec.size(), randomObjects.size());

    // m_Objects: each one that's there
    for (const u32 key : objects) {
        if (OBJ* object = resolve(key)) objectSwitch(object, on, sectionKey, key);
    }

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

        const i32 minimum = random.minMax[size_t(mapType)].nbMin;
        const i32 maximum = random.minMax[size_t(mapType)].nbMax;
        const i32 count = i32(random.objectsList.size());

        // A pair that is empty, negative or bigger than the list draws nothing
        if (!(minimum <= maximum && 0 <= minimum && 0 < maximum && maximum <= count)) continue;

        // How many: lo + a draw of the gamecode's 17-bit generator (DAT_1035C010) modulo the span
        const u32 stateBefore = g_zd_Random.state;
        const i32 pickCount = minimum + i32(g_zd_Random.step()) % (maximum - minimum + 1);

        // Which: n draws, each modulo the list's size; one already taken moves on to the next place, which wraps
        // to 0 at n, not at the list's size (the original's: a pick can fall past the list, which then switches
        // fewer objects than n; docs/known-bugs.md)
        std::array<u8, kPickedFlagsSize> picked{};
        for (i32 left = pickCount; 0 < left; left--) {
            const i32 firstPlace = i32(g_zd_Random.step()) % count;
            i32 place = firstPlace;

            while (picked[size_t(place)] == 1) {
                place++;
                if (place == pickCount) place = 0;
                if (place == firstPlace) break;
            }

            picked[size_t(place)] = 1;
        }

        if (trace()) {
            Gear::trace(Gear::Channel::Section,
                        "section-ld %08X random state %u count %d min %d max %d map-type %d n %d picks", sectionKey,
                        stateBefore, count, minimum, maximum, mapType, pickCount);
            for (i32 i = 0; i < i32(picked.size()); i++) {
                if (picked[size_t(i)]) Gear::trace(Gear::Channel::Section, " %d", i);
            }

            Gear::trace(Gear::Channel::Section, " state-after %u\n", g_zd_Random.state);
        }

        // The picked objects, in the list's order
        for (i32 i = 0; i < count; i++) {
            if (!picked[size_t(i)]) continue;

            const u32 key = random.objectsList[size_t(i)];
            if (OBJ* object = resolve(key)) objectSwitch(object, on, sectionKey, key);
        }
    }
}

}  // namespace Rabbids
