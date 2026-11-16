#pragma once

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::AIDirector (AIDirector.obj's AI in the kit world _kit_interne; hash 0x2E48852C, size 0x430,
// registration 0x102A0AA0, vtable 0x10349728): the horde director of the Wii U build. Its data
// (m_isActive 0, no pattern, docs/formats/census.md 2.1) leaves it dormant, but it is one of the AI
// manager's managers (the slot +0x60), and its start is the one thing of it that shows: it reseeds the
// engine's seeded generator, which the hordes' spawn points draw from.
//
// What is mirrored: the attach (vt+0x0C, 0x102A05D0: the AI manager's +0x60) and the start (vt+0x48,
// 0x1029F3C0): the reseed. Not mirrored, as nothing reads them: the start's other writes (the settings
// copy +0x314 to +0x394, the timers and counters it resets, the TIME_Get stamp), and its branch for
// objects in the engine's list 2 (it registers them and calls 0x1029C800 / 0x1029C4B0 / 0x1029C3A0): no
// object of the data has list 2's bit (m_ListFlagInit bit 2: a census of the 41,326 objects finds bits
// 0, 5, 6, 7 and 15 only), the DLL never calls OBJ_ListSet (no call site in abi_map.csv), so the branch
// and the update (0x1029FF80, which the AI manager calls every frame and which returns unless list 2
// holds an object) never run. The notices the game sends it (0x1029F730 and 0x1029F290 from the
// MapOverwriter, OT-0736) act on state those two don't read: only the dataset id below is read. [I] Whether
// a data script puts an object in list 2 (OBJ_ListSet from an SCR stream) is not scanned for.
//
// The dataset id (+0x418, +0x41C, +0x420, +0x424, +0x428): the one part of its state the campaign reads, by
// rabbids::Section_LD's start (Gameplay/Traversal/section_ld.h), which picks its paths by it. The MapOverwriter's init
// sets +0x418 (its m_Mission_Forced2: -1 unless a world says otherwise) and +0x420 (its m_priority) with 0x1029F730
// and, when its m_AIDirector_IsUsed is off, +0x428's flags with 0x1029F290; the director's own start copies +0x41C
// (the mission a script set, Exec_AIDirector_MissionSet) over +0x418 unless it is -1. Nothing in the data calls the
// two methods that write +0x41C and +0x424 (tools/level_scripts.py --methods), so the id is the MapOverwriter's.
namespace rabbids {

class AIDirector final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AIDirector";

    explicit AIDirector(const reflx::View& values);
    ~AIDirector() override;

    // vt+0x0C (0x102A05D0): the AI manager's +0x60
    void init() override;

    // vt+0x48 (0x1029F3C0), the AI manager's init runs it between the interest manager's and the
    // sound manager's: MTH_RandSeedSet(MTH_IntRand(0, 100000))
    void directorStart();

    // 0x10246DE0's id: +0x418, or +0x41C when the byte +0x424 is set (by Exec_AIDirector_MissionSet)
    i32 datasetId() const { return missionSet_ ? missionForced_ : dataset_; }

    // 0x1029F730 (the MapOverwriter's init): +0x418 the dataset id, +0x420 the priority
    void datasetSet(i32 dataset, i32 priority) {
        dataset_ = dataset;
        priority_ = priority;
    }

    // 0x1029F290 (the MapOverwriter's init without m_AIDirector_IsUsed): +0x428's bit 0 from the argument, bit 1 set
    void usedSet(bool used) { flags_ = (flags_ & ~1u) | (used ? 1u : 0u) | 2u; }

    // Exec_AIDirector_MissionSet (0x1029F360): +0x424 set, +0x41C the mission, the world reinitialised
    void missionSet(i32 mission);

    // Test_AIDirector_MissionGet (0x1029FDB0): the dataset id is the mission (or, with the inverse, isn't)
    bool missionIs(i32 mission, bool inverse) const { return dataset_ == mission ? !inverse : inverse; }

    // The two script methods' registration (after the class's, 0x102A0AA0)
    static void methodsRegister();

private:
    i32 dataset_ = -1;         // +0x418 (the constructor's -1)
    i32 missionForced_ = -1;   // +0x41C
    i32 priority_ = 0;         // +0x420
    bool missionSet_ = false;  // +0x424
    u32 flags_ = 0;            // +0x428
};

}  // namespace rabbids
