#include "Events/Tracks/script.h"

#include <algorithm>
#include <span>

#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Events {

void ScriptTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x839450 dispatches the cue's compiled SCR words with the linked
    // target from 0x6FE970 as its current object, with no "me" modifier: the
    // same evaluator and natives as an .efc's.
    const EventComponent& file = event.component();
    const auto it = std::find_if(file.scripts.begin(), file.scripts.end(),
                                 [track](const EventScriptTrack& t) { return t.trackIndex == track; });
    LyN::Objects::GameObject* target = event.targetObject(track);

    if (Gear::traceOn(Gear::Channel::Eve) && fraction < 0.02f) {  // (a cue's first frames)
        const EventTrackRef& ref = file.timeline.tracks[track];
        const LyN::Objects::Modifier* linked = event.linkedModifier(track);
        Gear::trace(Gear::Channel::Eve,
                    "EVE %08X script track %zu cue %zu: object %u flags %X modifier %08X: %s %08X\n", event.fileKey(),
                    track, cue, ref.objectIndex, ref.flags, ref.modifier, linked ? "linked" : "none",
                    linked ? linked->fileKey() : 0);
    }

    if (it == file.scripts.end() || cue >= it->cues.size() || !target || it->cues[cue].words.empty()) return;
    LyN::World::Objects& world = event.owner()->world();
    LyN::Script::Environment env(world);
    const LyN::Script::Variables empty{};
    LyN::Script::Evaluator eval(empty, nullptr, nullptr, &env, world.scrObjectWord(target));
    const auto& words = it->cues[cue].words;

    // EVE's script runner (0x839450) seeds the current OBJ from the
    // track binding. When the compiled expression starts with a literal
    // zero followed by select-OBJ, it skips that three-word header before
    // dispatching the remaining operations; evaluating the header would
    // select a null OBJ instead of the bound one.
    const bool boundObjectHeader =
        words.size() >= 3 && words[0] == 0x00190000 && words[1] == 0 && words[2] == 0x080C0000;

    // After it, more than six words starting with a null modifier literal (0x001A0000, 0) and
    // ultramdf (0x080D0000): that header skipped too, and ultramdf's selection (+0x24010) the
    // track's linked modifier (the state's +0xC, 0x6FE970), for the first native that consumes one.
    // The shelters' sleeps switch their fade so (CineEVT_RTC_BuckFG_Sleep track 16: flags 0x160,
    // the loaded worlds' class-40 block of ID 0x155, BuckFG_ShelterSleep_RTC_CINE.rdp,
    // MDF_ControlApplySet 1 at its frame 420 and 0 at 597)
    const bool linkedModifierHeader =
        boundObjectHeader && words.size() > 6 && words[3] == 0x001A0000 && words[4] == 0 && words[5] == 0x080D0000;
    const size_t header = linkedModifierHeader ? 6 : boundObjectHeader ? 3 : 0;

    if (linkedModifierHeader) eval.selectModifier(env.handle(event.linkedModifier(track)));
    const std::span<const u32> body(words.data() + header, words.size() - header);

    // 0x839450 runs the words until any status; status 3 (the bound object destroyed
    // itself, 0x6CDDC0) ends the cue's script as a return does.
    const LyN::Script::EvalResult result = eval.run(body);
    if (result.status != LyN::Script::EvalResult::kReturned && result.status != LyN::Script::EvalResult::kAborted)
        Gear::logCoded("EVE", Gear::Severity::Warning, 9002, "$k%08X track %zu cue %zu: SCR %08X %s", event.fileKey(),
                       track, cue, result.opcode, result.reason.c_str());
}

}  // namespace LyN::Events
