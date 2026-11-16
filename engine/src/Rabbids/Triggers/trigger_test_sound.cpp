// sharedLib::TriggerTest's sound test (docs/gameplay/ambient_animals.md 6): the animals managers'
// "Stop Animals" sequences ask whether SLib raises a sound signal.

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_test.h"

namespace sharedLib {

namespace {
constexpr size_t kTrackCount = 16;  // SLib's signal tracks, the length of m_Track
constexpr u32 kAllTracks = 0xFFFF;  // the mask when no track is ticked (0x10034320: -1 becomes 0xFFFF)
}  // namespace

i32 test::soundSignal(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002EAC0 -> 0x10034320 {m_Track (16 flags, 0x1002DBC0), m_Id}: the mask is the ticked tracks'
    // bits (none ticked: every track); the answer is slib::ai vt+0x154 (0xC32380 -> 0x5D35F0) with the
    // mask and the id. Without parameters 0 (0x10034320 returns before the call)
    const reflx::View* values = rabbids::methodParams(p);
    if (!values) return 0;
    u32 mask = 0;
    for (size_t track = 0; track < kTrackCount; ++track)
        if (values->byteElement("m_Track", track).value_or(0) != 0) mask |= 1u << track;
    if (mask == 0) mask = kAllTracks;
    const i32 id = values->i32Field("m_Id").value_or(0);

    return rabbids::g_slib_ai->soundSignalTest(mask, id) ? 1 : 0;
}

}  // namespace sharedLib
