#pragma once

#include "abi/ai_model.h"
#include "reflx/reflection.h"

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
// MapOverwriter, OT-0736) act on that unread state. [I] Whether a data script puts an object in list 2
// (OBJ_ListSet from an SCR stream) is not scanned for.
namespace rabbids {

class AIDirector final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AIDirector";

    explicit AIDirector(const reflx::View& values);
    ~AIDirector() override;
    // vt+0x0C (0x102A05D0): the AI manager's +0x60
    void zd_Init() override;
    // vt+0x48 (0x1029F3C0), the AI manager's init runs it between the interest manager's and the
    // sound manager's: MTH_RandSeedSet(MTH_IntRand(0, 100000))
    void start();
};

}  // namespace rabbids
