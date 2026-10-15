#include "eve/tracks/script.h"

#include <algorithm>
#include <span>

#include "core/log.h"
#include "eve/event_modifier.h"
#include "obj/game_object.h"
#include "scr/environment.h"
#include "scr/evaluator.h"
#include "wor/objects.h"

namespace eve {

void ScriptTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;
    // 0x839450 dispatches the cue's compiled SCR words with the linked
    // target from 0x6FE970 as its current object, with no "me" modifier: the
    // same evaluator and natives as an .efc's.
    const EventComponent& file = event.component();
    const auto it = std::find_if(file.scripts.begin(), file.scripts.end(),
        [track](const EventScriptTrack& t) { return t.trackIndex == track; });
    obj::GameObject* target = event.targetObject(track);
    if (it == file.scripts.end() || cue >= it->cues.size() || !target || it->cues[cue].words.empty()) return;
    wor::Objects& world = event.owner()->world();
    scr::Environment env(world);
    const scr::Variables empty{};
    scr::Evaluator eval(empty, nullptr, nullptr, &env, world.scrObjectWord(target));
    const auto& words = it->cues[cue].words;
    // EVE's script runner (0x839450) seeds the current OBJ from the
    // track binding. When the compiled expression starts with a literal
    // zero followed by select-OBJ, it skips that three-word header before
    // dispatching the remaining operations; evaluating the header would
    // select a null OBJ instead of the bound one.
    const bool boundObjectHeader = words.size() >= 3 && words[0] == 0x00190000 &&
                                   words[1] == 0 && words[2] == 0x080C0000;
    const std::span<const u32> body(words.data() + (boundObjectHeader ? 3 : 0),
                                    words.size() - (boundObjectHeader ? 3 : 0));
    // 0x839450 runs the words until any status; status 3 (the bound object destroyed
    // itself, 0x6CDDC0) ends the cue's script as a return does.
    const scr::EvalResult result = eval.run(body);
    if (result.status != scr::EvalResult::Returned && result.status != scr::EvalResult::Aborted)
        LOG_WARN("EVE %08X track %zu cue %zu: SCR %08X %s", event.fileKey(), track, cue,
                 result.opcode, result.reason.c_str());
}

}  // namespace eve
