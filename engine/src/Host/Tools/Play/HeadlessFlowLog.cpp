// What --flow, --seq, --missions, --dialogs, --scanner, --music, --minimap, --drops and --ressources print of the game flow:
// its events as text, the music check, and the flow lines of a frame and of the session's boot.
// Was: the old headlessMain's flowText, musicCheck, musicRepeat, musicFrameEnd, printFlow and printBoot.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

// --flow: the game flow's states and events as they happen; --seq: the sequencers' sequences as they
// complete (each the sequencer's object and the sequence's index; -1: all of them, rearmed with m_Reinit)
std::string HeadlessRun::flowText(const FlowEvent& e) {
    LyN::BigFile::Library& lib = *library_;

    switch (e.kind) {
        case FlowEvent::kEnter:
            return flowLog ? Gear::format("flow enter %#x (event %#x)", e.a, e.b) : "";
        case FlowEvent::kExit:
            return flowLog ? Gear::format("flow exit %#x (event %#x)", e.a, e.b) : "";
        case FlowEvent::kEvent:
            return flowLog ? Gear::format("flow event %#x %s", e.a, e.b ? "dispatched" : "posted") : "";
        case FlowEvent::kNote:
            return flowLog ? Gear::format("flow %s", e.text) : "";
        case FlowEvent::kMission: {
            if (!missionLog) return "";
            static const char* const kWhat[] = {"?",     "activated", "validated", "validated in silence",
                                                "reset", "completed"};
            const char* what = kWhat[e.c >= 1 && e.c <= 5 ? e.c : 0];
            if (e.b == 0) return Gear::format("mission %d %s", e.a, what);
            return Gear::format("mission %d objective %d %s", e.a, e.b, what);
        }
        case FlowEvent::kBanner:
            return missionLog ? Gear::format("banner %s", e.text) : "";
        case FlowEvent::kLoading: {
            if (!flowLog) return "";
            const std::string state = lib.nameOf(u32(e.c));
            if (e.a == 2) return Gear::format("loading %s loaded", state.c_str());
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            return Gear::format("loading %s %s %s", name.c_str(), e.a ? "asks for" : "drops", state.c_str());
        }
        case FlowEvent::kDialog: {
            if (!dialogLog) return "";
            const std::string line = lib.nameOf(u32(e.c));
            switch (e.a) {
                case 1:
                    return Gear::format("dialog %s plays (priority %d): %s", line.c_str(), e.b, e.text);
                case 2:
                    return Gear::format("dialog rank %d refused (priority %d)", e.c, e.b);
                case 0:
                    return Gear::format("dialog %s over", line.c_str());
                case 3:
                    return Gear::format("subtitle shown: %s", e.text);
                case 4:
                    return "subtitle hidden";
                case 5:
                    return Gear::format("dialog %s plays direct: %s", line.c_str(), e.text);
                case 6:
                    return Gear::format("dialog rank %d skipped once", e.c);
                default:
                    return "";
            }
        }
        case FlowEvent::kHorde: {
            if (!seqLog) return "";
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            switch (e.c) {
                case 1:
                    return Gear::format("horde %s wave %d runs", name.c_str(), e.a);
                case 2:
                    if (!e.text[0])
                        return Gear::format("horde %s wave %d enemy %d: the spawner made none", name.c_str(), e.a, e.b);
                    return Gear::format("horde %s wave %d enemy %d spawns at %s", name.c_str(), e.a, e.b, e.text);
                case 3:
                    return Gear::format("horde %s wave %d finished", name.c_str(), e.a);
                case 4:
                    return Gear::format("horde %s over, switched off", name.c_str());
                case 5:
                    return Gear::format("horde %s over, its waves again", name.c_str());
                default:
                    return "";
            }
        }
        case FlowEvent::kScanner: {
            if (!scannerLog) return "";
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            switch (e.a) {
                case 1:
                    return "scanner opened";
                case 2:
                    return "scanner closed";
                case 3:
                    return Gear::format("scanner focus %s (type %#x, state %d)", name.c_str(), e.b, e.c);
                case 4:
                    return Gear::format("scanner %s (type %#x) state %d", name.c_str(), e.b, e.c);
                case 5:
                    return Gear::format("scanner %s hack armed", name.c_str());
                case 6:
                    return Gear::format("scanner %s hacked", name.c_str());
                case 7:
                    return Gear::format("scanner %s lit green (%s)", name.c_str(), e.b ? "analysed" : "opening");
                case 8:
                    return Gear::format("zombie %s carries the virucide (%s)", name.c_str(),
                                        e.b ? "its policy" : "the roll");
                case 12:
                    return Gear::format("scanner marker on the TV %s: %s", e.b ? "on" : "off", name.c_str());
                // --scanner-channels: the Virucide channels of a zombie from the enemy manager's alive (0), dead (1)
                // or cadaver (2) list, lit by the opening (11), cleared (9) or left lit (10) by the closing
                case 9:
                case 10:
                case 11: {
                    if (!scannerChannels) return "";
                    static const char* lists[] = {"alive", "dead", "cadaver"};
                    const char* what = e.a == 11  ? "lit by the opening"
                                       : e.a == 9 ? "cleared by the close"
                                                  : "left lit by the close";
                    return Gear::format("scanner virucide %s: %s (%s list)", name.c_str(), what,
                                        lists[e.b < 0 || e.b > 2 ? 0 : e.b]);
                }
                default:
                    return "";
            }
        }
        case FlowEvent::kMinimap: {
            if (!minimapLog) return "";
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            static const char* lists[] = {"objectives", "dangers", "area texts", "sonar"};
            switch (e.a) {
                case 1:
                    return Gear::format("minimap floor %d added: %s", e.b, name.c_str());
                case 2:
                    return Gear::format("minimap floor %d out: %s", e.b, name.c_str());
                case 3:
                    return Gear::format("minimap the player's floor %d (index %d): %s", e.b, e.c, name.c_str());
                case 4:
                    return Gear::format("minimap %s %s", name.c_str(), e.b ? "rendered" : "hidden");
                case 5:
                    return Gear::format("minimap %s %s the %s", name.c_str(), e.c ? "on" : "off",
                                        e.b >= 0 && e.b < 4 ? lists[e.b] : "?");
                case 6:
                    return Gear::format("minimap marker %s kind 0x%X %s", name.c_str(), e.b, e.c ? "on" : "off");
                case 7:
                    return Gear::format("minimap sonar %s (cycle %d)", e.c ? "start" : "end", e.b);
                case 8:
                    return Gear::format("minimap sonar dot %s frame 0x%X", name.c_str(), e.b);
                case 9:
                    return Gear::format("minimap sonar sound %d", e.b);
                case 11:
                    return e.c < 0 ? Gear::format("minimap floors' indicator reset (%d IDs)", e.b)
                                   : Gear::format("minimap floors' indicator: %d IDs, the player's rank %d", e.b, e.c);
                case 12:
                    return Gear::format("minimap exit %d: %s", e.b, name.c_str());
                case 13:
                    return Gear::format("minimap %s", e.b ? "visible" : "hidden");
                case 14:
                    return Gear::format("minimap objective %s %s by the lost items", name.c_str(),
                                        e.b ? "hidden" : "shown again");
                default:
                    return "";
            }
        }
        case FlowEvent::kDrop: {
            if (!dropLog) return "";
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            switch (e.a) {
                case 1:
                    return Gear::format("drop %s registered%s", name.c_str(), e.b ? " (special)" : "");
                case 2:
                    return Gear::format("drop need %d for %d zombies", e.b, e.c);
                case 3:
                    return Gear::format("drop %s gets %d:%d", name.c_str(), e.b, e.c);
                default:
                    return "";
            }
        }
        case FlowEvent::kRessource: {
            if (!ressLog) return "";
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            switch (e.a) {
                case 1:
                    return Gear::format("ressources dealt: %d lost weapons, %d items", e.b, e.c);
                case 2:
                    return Gear::format("ressources dealt without the chest: %d items", e.c);
                case 3:
                    return Gear::format("ressources %d:%d taken", e.b, e.c);
                case 4:
                    return Gear::format("ressources area %d scanned", e.b);
                case 5:
                    return Gear::format("ressources %s gets weapon %d", name.c_str(), e.b);
                case 6:
                    return Gear::format("ressources %s gets %d:%d", name.c_str(), e.b, e.c);
                default:
                    return "";
            }
        }
        case FlowEvent::kSequence: {
            if (!seqLog) return "";
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            if (e.a < 0) return Gear::format("seq %s all %s", name.c_str(), e.b ? "complete, rearmed" : "complete");
            return Gear::format("seq %s %d complete", name.c_str(), e.a);
        }
        case FlowEvent::kMusic: {
            if (!musicLog) return "";
            const std::string name =
                e.object ? lib.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            switch (e.c) {
                case 0:
                    return Gear::format("music %d priority %d refused", e.a, e.b);
                case 1:
                    return Gear::format("music %d priority %d started", e.a, e.b);
                case 2:
                    return Gear::format("music stop: %d (priority %d) to the silence", e.a, e.b);
                case 3:
                    return Gear::format("music stop refused: %d (priority %d)", e.a, e.b);
                case 4:
                    return Gear::format("music player %s: start tests passed (music %d, delay %.3f s)", name.c_str(),
                                        e.a, e.b * 0.001);
                case 5:
                    return Gear::format("music player %s asks for music %d priority %d", name.c_str(), e.a, e.b);
                case 6:
                    return Gear::format("music player %s: stop tests passed (music %d)", name.c_str(), e.a);
                default:
                    return "";
            }
        }
        default:
            return "";
    }
}

// --music: the music (Mng_Music.obj's SNL modifier) after the frame's sound update: a line when its
// state, its entries or its instances change (each entry by its name, the music id, and its set),
// and on the rows each of its sounds' voices (set, bus, level with its fade, snapshot weights)
void HeadlessRun::musicCheck(u32 frame, bool row) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    const f32& dt = dt_;

    const LyN::Sound::SnlModifier* m = player.music();
    if (!m || !sound) return;
    const LyN::Sound::SnlLink* link = m->link();
    auto entry = [&](i32 idx) -> std::string {
        if (!link || idx < 0 || size_t(idx) >= link->entries.size()) return "-";
        const LyN::Sound::SnlLink::Entry& e = link->entries[size_t(idx)];
        return Gear::format("%u (%s%s%s)", e.name, e.sound ? lib.nameOf(e.sound).c_str() : "hole", e.mix ? " + " : "",
                            e.mix ? lib.nameOf(e.mix).c_str() : "");
    };
    const MusicSeen now{m->state(),        m->currentEntry(), m->nextEntry(),
                        m->currentSound(), m->nextSound(),    m->xtraSound()};
    if (now.state != musicSeen.state || now.current != musicSeen.current || now.next != musicSeen.next ||
        now.currSound != musicSeen.currSound || now.nextSound != musicSeen.nextSound ||
        now.xtraSound != musicSeen.xtraSound) {
        std::printf("%6u %7.3f music state %d current %s next %s clock %.3f sounds %u %u stinger %u\n", frame,
                    frame * dt, now.state, entry(now.current).c_str(), entry(now.next).c_str(), m->clock(),
                    now.currSound, now.nextSound, now.xtraSound);
        musicSeen = now;
    }

    if (!row) return;
    for (const auto& [what, id] : {std::pair<const char*, LyN::Sound::System::InstanceId>{"current", now.currSound},
                                   {"next", now.nextSound},
                                   {"stinger", now.xtraSound}}) {
        if (!id) continue;
        for (const auto& v : sound->voices(id)) {
            if (v.snapshot)
                std::printf("%6u %7.3f music %s snapshot %s weight %.3f\n", frame, frame * dt, what,
                            lib.nameOf(v.setKey).c_str(), v.weight);
            else
                std::printf("%6u %7.3f music %s voice %s bus %u level %d mB\n", frame, frame * dt, what,
                            lib.nameOf(v.setKey).c_str(), v.bus, v.level);
        }
    }
}

// (the play's frames numbered from 0)
// (a music line the previous frame printed too isn't printed again: a persistent player asks for
// its music every frame)
bool HeadlessRun::musicRepeat(const FlowEvent& e, const std::string& t) {
    if (e.kind != FlowEvent::kMusic) return false;
    musicLines.insert(t);
    return musicLinesBefore.count(t) != 0;
}

void HeadlessRun::musicFrameEnd() {
    musicLinesBefore = std::move(musicLines);
    musicLines.clear();
}

void HeadlessRun::printFlow(i32 frame) {
    PlayerSession& player = *player_;

    if (!flowLog && !seqLog && !missionLog && !dialogLog && !scannerLog && !musicLog && !minimapLog && !dropLog &&
        !ressLog)
        return;
    for (const FlowEvent& e : player.flowEvents()) {
        const std::string t = flowText(e);
        if (!t.empty() && !musicRepeat(e, t)) std::printf("%6d %s\n", frame, t.c_str());
    }

    musicFrameEnd();
}

// The session: the direct start, loading, the set-up, the start, until play (the player at the
// level manager's spawn, the state's MapOverwriter_PlayerStart, or --start's)
// (the session's start's frames numbered from the boot: B0 its init, B1... its frames)
void HeadlessRun::printBoot(u32 frame) {
    PlayerSession& player = *player_;

    if (!flowLog && !seqLog && !missionLog && !dialogLog && !scannerLog && !musicLog && !minimapLog && !dropLog &&
        !ressLog)
        return;
    for (const FlowEvent& e : player.flowEvents()) {
        const std::string t = flowText(e);
        if (!t.empty() && !musicRepeat(e, t)) std::printf("    B%u %s\n", frame, t.c_str());
    }

    musicFrameEnd();
}

}  // namespace Host::Tools
