#pragma once

#include <array>
#include <string>
#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Triggers/Trigger.h"

// rabbids::Section_LD (hash 0xC363BD6E, size 0x150, registration 0x10247710, constructor 0x10247300, vtable
// 0x10344618; the LD_Section_* objects of the Revisit worlds and of M08, M10 and M13's): a level-design section
// whose objects (the spawners, the zombies' places) the game switches on or off at the world's start, by a path
// chosen among the section's own. Its class is a rabbids::AIBasic (0x30 bytes) with the fields Choice (+0x30),
// Path_Forced_Id (+0x34), m_Path_Display_DBG (+0x38) and m_ListOfLD_Path (+0x3C: a vector, its data at +0x40,
// its count at +0x44); +0x4C is the chosen path (0 until one is) and +0x50 on a counter per path, how many
// times it was chosen (the instance's memory is zeroed when it's made).
//
// What it does: its start (vt+0x18, 0x10247250, a jump to 0x10246DE0) picks the path and applies it
// (LD_Path::apply, 0x10246F10); its update (vt+0x1C, 0x10247260) is the path display's debug. Its reset and init
// (vt+0x10, +0x14) are the default's: nothing. The start runs once each time the object applies for the first
// time after the world's (re)init, as every instance's does (ai::Modifier::apply).
//
// Was: section_ld.cpp, section_ld_methods.cpp, section_ld_path.cpp (wave 4.2); the header keeps its name.
// The dataset id the paths are chosen by is the AI director's (rabbids::AIDirector::datasetId: m_Mission_Forced2
// of the highest-priority MapOverwriter, whose init gives it to the director).
// Its one method, `Test_Section_LD_PathChosen` (0x10246BE0 -> 0x102471B0, Section_LD.cpp): the trigger's
// first int equal to +0x4C. No trigger of the data names it (tools/level_scripts.py --methods) and the registration
// gives its parameter struct no class or field name (the record's third word is 0), so the test reads the first
// field of whatever struct the trigger carries.
namespace Rabbids {

class Section_LD final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Section_LD";

    // rabbids::Section_LD::ParamRandoms (hash 0xCBBB3C07, 8 bytes, registration 0x10247660): m_NbMin +0, m_NbMax +4
    struct ParamRandoms {
        i32 nbMin = 0;
        i32 nbMax = 0;
    };

    // rabbids::Section_LD::LD_RandomObjects (hash 0x1DE4FC7B, 0x20 bytes, registration 0x10247530): m_MinMax +0
    // (two ParamRandoms, one per map type: the game manager's +0x34, m_MapType) and m_ObjectsList +0x10 (a vector
    // of object references, data +0x14, count +0x18): some of the list are switched, as many as m_MinMax says
    struct LD_RandomObjects {
        std::array<ParamRandoms, 2> minMax;  // +0x00
        std::vector<u32> objectsList;        // +0x10, the objects' keys
    };

    // rabbids::Section_LD::LD_Path (hash 0x8A6E587A, 0x48 bytes, registration 0x102473A0): archetype +0, m_Name +4,
    // m_Mission_Autorised +8 (a vector of ids: the datasets the path is for, data +0xC, count +0x10), m_Objects
    // +0x18 (references, data +0x1C, count +0x20), m_TrigExec +0x28 (ai::Trigger, 0x80 bytes each, data +0x2C,
    // count +0x30), m_RandomObjects +0x38 (data +0x3C, count +0x40)
    struct LD_Path {
        LD_Path() = default;
        explicit LD_Path(const reflx::View& values);

        std::string name;                       // +0x04 m_Name
        std::vector<i32> missionsAutorised;     // +0x08
        std::vector<u32> objects;               // +0x18, the objects' keys
        std::vector<ai::Trigger> trigExec;      // +0x28
        std::vector<LD_RandomObjects> randomObjects;  // +0x38

        // 0x10246F10(path, apply): each of m_Objects applied and rendered as `apply` says (OBJ_ControlApplySet,
        // OBJ_ControlRenderSet), each trigger with a method run, then each random list's draw applied and
        // rendered the same way. `sectionKey` is the instance's object's key, for the trace only
        // (ZD_SECTION_TRACE).
        void apply(bool on, u32 sectionKey);
    };

    explicit Section_LD(const reflx::View& values);

    // The registration's method (0x10247710, right after the class)
    static void methodsRegister();

    // The path's triggers' methods are bound once the object has its modifiers ([I], as the other classes' with
    // lists of triggers: the original binds them when it loads the object, deviations.md T70)
    void init() override;

    // vt+0x18 (0x10247250 -> 0x10246DE0): the path picked and applied
    void start() override;

    // vt+0x1C (0x10247260): with m_Path_Display_DBG, vt+0x18 of each object of the chosen path's m_Objects
    void update(f32 dt) override;

    // +0x30 Choice: 1 a path at random among those whose ids hold the dataset's, 3 Path_Forced_Id's; the others
    // (the data's 2) choose none
    i32 choice() const { return choice_; }

    // +0x4C: the path chosen last (0 until one was)
    u32 chosen() const { return chosen_; }

    // +0x50: how many times the path was chosen
    u32 chosenCount(size_t path) const { return path < kCounters ? counters_[path] : 0; }
    const std::vector<LD_Path>& paths() const { return paths_; }

private:
    // The dataset id of 0x10246DE0's first lines: the AI director's +0x418, or +0x41C when its byte +0x424 is set
    static i32 datasetId();

    // The instance's memory after the paths' vector: 0x100 bytes of counters, +0x50..+0x150
    static constexpr size_t kCounters = 64;

    i32 choice_ = 1;  // +0x30
    i32 pathForcedId_ = 0;  // +0x34
    bool pathDisplayDbg_ = false;  // +0x38
    std::vector<LD_Path> paths_;  // +0x3C
    u32 chosen_ = 0;  // +0x4C
    std::array<u32, kCounters> counters_{};  // +0x50
};

}  // namespace Rabbids
