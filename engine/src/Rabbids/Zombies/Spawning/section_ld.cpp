#include "Rabbids/Zombies/Spawning/Section_LD.h"

#include <cstdio>
#include <cstdlib>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Zombies/Horde/ai_director.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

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

}  // namespace Rabbids
