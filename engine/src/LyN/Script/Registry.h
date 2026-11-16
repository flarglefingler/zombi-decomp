#pragma once

#include <functional>
#include <string>
#include <unordered_map>

#include "Gear/Core/Types.h"

// The SCR interpreter's natives: the handlers 0x63A5F0 calls for the words that aren't its own
// keywords (the base types of 0x618F30 and the SCR_eval_KEYWORD_* of 0x657520, evaluator.cpp).
// The exe fills one table (zd_g_AIRegistry) module by module: 0x657520 the SCR's, TIME's, STR's,
// MTH's, COLOR's, CAM's and DBG's natives beside the keywords; 0xB7E6E0 each AI native's script
// wrapper (the ...FFFF words: OBJ_*, MDF_*, WOR_*); the visual component's interface 3 (VIS_*,
// MATANIM_*, 0x7D7630), the particles' interface 10 (PAR_*, 0x7EEA90) and the sound kits'
// component 22 (SND_Play, 0x80CDC0). Here each module registers its own in its natives file
// (scrRegister), and natives() is the engine's table.
namespace LyN::Script {

class Evaluator;

// What a native leaves: done (the stream goes on after its word), status 3 (Aborted: the frame's
// own object destroyed, 0x6CDDC0), or the host's explicit stop with its reason
struct NativeResult {
    enum Status { kDone, kAborted, kUnsupported } status = kDone;
    std::string reason;
    static NativeResult stop(std::string reason) { return {kUnsupported, std::move(reason)}; }
};

using Native = std::function<NativeResult(Evaluator&)>;

class Registry {
public:
    void add(u32 word, Native native);
    const Native* find(u32 word) const;

private:
    std::unordered_map<u32, Native> natives_;
};

// The engine's table, filled at its first use by each module's registration
const Registry& natives();

}  // namespace LyN::Script
