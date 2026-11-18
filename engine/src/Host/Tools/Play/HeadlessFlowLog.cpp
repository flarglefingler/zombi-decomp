// What --flow, --seq, --missions, --dialogs, --scanner, --music, --minimap, --drops and --ressources print of the game
// flow: its events (FlowEvent, which the player session collects) as text, the music check, and the flow lines of a
// frame and of the session's boot.
//   flowText      one event as a line (empty: the option for its kind is off)
//   musicCheck    --music: a line whenever the music modifier's state, entries or sounds change
//   musicRepeat   a music line the frame before printed too is not printed again
//   printFlow     the flow lines of a play frame; printBoot those of the session's start
// Specified by docs/gameplay/scanner.md, docs/gameplay/minimap.md and docs/gameplay/loot.md 8 (the events' meaning is
// FlowEvent's, Abi/Inspection.h).
// Was: the old headlessMain's flowText, musicCheck, musicRepeat, musicFrameEnd, printFlow and printBoot.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// What a FlowEvent's number fields say, per kind (their meanings: FlowEvent in Abi/Inspection.h).

// kMission: the state in c (1 activated ... 5 completed), 0 and out of range print "?"
constexpr i32 kMissionStateFirst = 1;
constexpr i32 kMissionStateLast = 5;

// kDialog: what happened, in a
constexpr i32 kDialogVoiceOver = 0;
constexpr i32 kDialogPlays = 1;
constexpr i32 kDialogRankRefused = 2;
constexpr i32 kDialogSubtitleShown = 3;
constexpr i32 kDialogSubtitleHidden = 4;
constexpr i32 kDialogPlaysDirect = 5;
constexpr i32 kDialogRankSkippedOnce = 6;

// kHorde: what happened, in c
constexpr i32 kHordeWaveRuns = 1;
constexpr i32 kHordeEnemySpawns = 2;
constexpr i32 kHordeWaveFinished = 3;
constexpr i32 kHordeSwitchedOff = 4;
constexpr i32 kHordeWavesAgain = 5;

// kScanner: what happened, in a (--scanner-channels: 9, 10 and 11, b the enemy manager's list)
constexpr i32 kScannerOpened = 1;
constexpr i32 kScannerClosed = 2;
constexpr i32 kScannerFocus = 3;
constexpr i32 kScannerPickableState = 4;
constexpr i32 kScannerHackArmed = 5;
constexpr i32 kScannerHacked = 6;
constexpr i32 kScannerLitGreen = 7;
constexpr i32 kScannerVirucideCarrier = 8;
constexpr i32 kScannerChannelsCleared = 9;
constexpr i32 kScannerChannelsLeftLit = 10;
constexpr i32 kScannerChannelsLit = 11;
constexpr i32 kScannerTvMarker = 12;
constexpr i32 kEnemyListCadaver = 2;  // the enemy manager's lists: alive (0), dead (1), cadaver (2)

// kMinimap: what happened, in a (b the list of a 5: objectives, dangers, area texts, sonar)
constexpr i32 kMinimapFloorAdded = 1;
constexpr i32 kMinimapFloorOut = 2;
constexpr i32 kMinimapPlayerFloor = 3;
constexpr i32 kMinimapRendered = 4;
constexpr i32 kMinimapOnList = 5;
constexpr i32 kMinimapMarker = 6;
constexpr i32 kMinimapSonarCycle = 7;
constexpr i32 kMinimapSonarDot = 8;
constexpr i32 kMinimapSonarSound = 9;
constexpr i32 kMinimapFloorsIndicator = 11;
constexpr i32 kMinimapExit = 12;
constexpr i32 kMinimapVisible = 13;
constexpr i32 kMinimapLostItems = 14;
constexpr i32 kMinimapListCount = 4;  // objectives, dangers, area texts, sonar

// kDrop: what happened, in a
constexpr i32 kDropRegistered = 1;
constexpr i32 kDropNeed = 2;
constexpr i32 kDropGiven = 3;

// kRessource: what happened, in a
constexpr i32 kRessourceDealt = 1;
constexpr i32 kRessourceDealtWithoutChest = 2;
constexpr i32 kRessourceTaken = 3;
constexpr i32 kRessourceAreaScanned = 4;
constexpr i32 kRessourceWeaponGiven = 5;
constexpr i32 kRessourceItemsGiven = 6;

// kMusic: what happened, in c
constexpr i32 kMusicRefused = 0;
constexpr i32 kMusicStarted = 1;
constexpr i32 kMusicStopToSilence = 2;
constexpr i32 kMusicStopRefused = 3;
constexpr i32 kMusicPlayerStartPassed = 4;
constexpr i32 kMusicPlayerAsks = 5;
constexpr i32 kMusicPlayerStopPassed = 6;

constexpr i32 kLoadingLoaded = 2;  // kLoading's a: the loading manager took the state as loaded (no object)

constexpr double kMillisecondsToSeconds = 0.001;  // the music player's delay

}  // namespace

// --flow: the game flow's states and events as they happen; --seq: the sequencers' sequences as they
// complete (each the sequencer's object and the sequence's index; -1: all of them, rearmed with m_Reinit)
std::string HeadlessRun::flowText(const FlowEvent& e) {
    LyN::BigFile::Library& library = *library_;

    // Kept whole, as the original: cutting the arms into one function per kind, or naming the event's object ("-" when
    // it has none) in a helper function or a lambda, compiles to other instructions (cleanup_asm_compare.py), so each
    // arm that names the object spells the lookup out.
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
            static const char* const kStateWords[] = {"?",     "activated", "validated", "validated in silence",
                                                      "reset", "completed"};
            const char* stateWord = kStateWords[e.c >= kMissionStateFirst && e.c <= kMissionStateLast ? e.c : 0];

            if (e.b == 0) return Gear::format("mission %d %s", e.a, stateWord);
            return Gear::format("mission %d objective %d %s", e.a, e.b, stateWord);
        }
        case FlowEvent::kBanner:
            return missionLog ? Gear::format("banner %s", e.text) : "";
        case FlowEvent::kLoading: {
            if (!flowLog) return "";
            const std::string state = library.nameOf(u32(e.c));
            if (e.a == kLoadingLoaded) return Gear::format("loading %s loaded", state.c_str());
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");

            return Gear::format("loading %s %s %s", name.c_str(), e.a ? "asks for" : "drops", state.c_str());
        }
        case FlowEvent::kDialog: {
            if (!dialogLog) return "";
            const std::string line = library.nameOf(u32(e.c));

            switch (e.a) {
                case kDialogPlays:
                    return Gear::format("dialog %s plays (priority %d): %s", line.c_str(), e.b, e.text);
                case kDialogRankRefused:
                    return Gear::format("dialog rank %d refused (priority %d)", e.c, e.b);
                case kDialogVoiceOver:
                    return Gear::format("dialog %s over", line.c_str());
                case kDialogSubtitleShown:
                    return Gear::format("subtitle shown: %s", e.text);
                case kDialogSubtitleHidden:
                    return "subtitle hidden";
                case kDialogPlaysDirect:
                    return Gear::format("dialog %s plays direct: %s", line.c_str(), e.text);
                case kDialogRankSkippedOnce:
                    return Gear::format("dialog rank %d skipped once", e.c);
                default:
                    return "";
            }
        }
        case FlowEvent::kHorde: {
            if (!seqLog) return "";
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");

            switch (e.c) {
                case kHordeWaveRuns:
                    return Gear::format("horde %s wave %d runs", name.c_str(), e.a);
                case kHordeEnemySpawns:
                    if (!e.text[0])
                        return Gear::format("horde %s wave %d enemy %d: the spawner made none", name.c_str(), e.a, e.b);
                    return Gear::format("horde %s wave %d enemy %d spawns at %s", name.c_str(), e.a, e.b, e.text);
                case kHordeWaveFinished:
                    return Gear::format("horde %s wave %d finished", name.c_str(), e.a);
                case kHordeSwitchedOff:
                    return Gear::format("horde %s over, switched off", name.c_str());
                case kHordeWavesAgain:
                    return Gear::format("horde %s over, its waves again", name.c_str());
                default:
                    return "";
            }
        }
        case FlowEvent::kScanner: {
            if (!scannerLog) return "";
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");

            switch (e.a) {
                case kScannerOpened:
                    return "scanner opened";
                case kScannerClosed:
                    return "scanner closed";
                case kScannerFocus:
                    return Gear::format("scanner focus %s (type %#x, state %d)", name.c_str(), e.b, e.c);
                case kScannerPickableState:
                    return Gear::format("scanner %s (type %#x) state %d", name.c_str(), e.b, e.c);
                case kScannerHackArmed:
                    return Gear::format("scanner %s hack armed", name.c_str());
                case kScannerHacked:
                    return Gear::format("scanner %s hacked", name.c_str());
                case kScannerLitGreen:
                    return Gear::format("scanner %s lit green (%s)", name.c_str(), e.b ? "analysed" : "opening");
                case kScannerVirucideCarrier:
                    return Gear::format("zombie %s carries the virucide (%s)", name.c_str(),
                                        e.b ? "its policy" : "the roll");
                case kScannerTvMarker:
                    return Gear::format("scanner marker on the TV %s: %s", e.b ? "on" : "off", name.c_str());

                // --scanner-channels: the Virucide channels of a zombie from the enemy manager's alive (0), dead (1)
                // or cadaver (2) list, lit by the opening (11), cleared (9) or left lit (10) by the closing
                case kScannerChannelsCleared:
                case kScannerChannelsLeftLit:
                case kScannerChannelsLit: {
                    if (!scannerChannels) return "";
                    static const char* const kEnemyLists[] = {"alive", "dead", "cadaver"};
                    const char* what;
                    if (e.a == kScannerChannelsLit)
                        what = "lit by the opening";
                    else if (e.a == kScannerChannelsCleared)
                        what = "cleared by the close";
                    else
                        what = "left lit by the close";

                    return Gear::format("scanner virucide %s: %s (%s list)", name.c_str(), what,
                                        kEnemyLists[e.b < 0 || e.b > kEnemyListCadaver ? 0 : e.b]);
                }
                default:
                    return "";
            }
        }
        case FlowEvent::kMinimap: {
            if (!minimapLog) return "";
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            static const char* const kLists[] = {"objectives", "dangers", "area texts", "sonar"};

            switch (e.a) {
                case kMinimapFloorAdded:
                    return Gear::format("minimap floor %d added: %s", e.b, name.c_str());
                case kMinimapFloorOut:
                    return Gear::format("minimap floor %d out: %s", e.b, name.c_str());
                case kMinimapPlayerFloor:
                    return Gear::format("minimap the player's floor %d (index %d): %s", e.b, e.c, name.c_str());
                case kMinimapRendered:
                    return Gear::format("minimap %s %s", name.c_str(), e.b ? "rendered" : "hidden");
                case kMinimapOnList:
                    return Gear::format("minimap %s %s the %s", name.c_str(), e.c ? "on" : "off",
                                        e.b >= 0 && e.b < kMinimapListCount ? kLists[e.b] : "?");
                case kMinimapMarker:
                    return Gear::format("minimap marker %s kind 0x%X %s", name.c_str(), e.b, e.c ? "on" : "off");
                case kMinimapSonarCycle:
                    return Gear::format("minimap sonar %s (cycle %d)", e.c ? "start" : "end", e.b);
                case kMinimapSonarDot:
                    return Gear::format("minimap sonar dot %s frame 0x%X", name.c_str(), e.b);
                case kMinimapSonarSound:
                    return Gear::format("minimap sonar sound %d", e.b);
                case kMinimapFloorsIndicator:
                    return e.c < 0 ? Gear::format("minimap floors' indicator reset (%d IDs)", e.b)
                                   : Gear::format("minimap floors' indicator: %d IDs, the player's rank %d", e.b, e.c);
                case kMinimapExit:
                    return Gear::format("minimap exit %d: %s", e.b, name.c_str());
                case kMinimapVisible:
                    return Gear::format("minimap %s", e.b ? "visible" : "hidden");
                case kMinimapLostItems:
                    return Gear::format("minimap objective %s %s by the lost items", name.c_str(),
                                        e.b ? "hidden" : "shown again");
                default:
                    return "";
            }
        }
        case FlowEvent::kDrop: {
            if (!dropLog) return "";
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");

            switch (e.a) {
                case kDropRegistered:
                    return Gear::format("drop %s registered%s", name.c_str(), e.b ? " (special)" : "");
                case kDropNeed:
                    return Gear::format("drop need %d for %d zombies", e.b, e.c);
                case kDropGiven:
                    return Gear::format("drop %s gets %d:%d", name.c_str(), e.b, e.c);
                default:
                    return "";
            }
        }
        case FlowEvent::kRessource: {
            if (!ressLog) return "";
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");

            switch (e.a) {
                case kRessourceDealt:
                    return Gear::format("ressources dealt: %d lost weapons, %d items", e.b, e.c);
                case kRessourceDealtWithoutChest:
                    return Gear::format("ressources dealt without the chest: %d items", e.c);
                case kRessourceTaken:
                    return Gear::format("ressources %d:%d taken", e.b, e.c);
                case kRessourceAreaScanned:
                    return Gear::format("ressources area %d scanned", e.b);
                case kRessourceWeaponGiven:
                    return Gear::format("ressources %s gets weapon %d", name.c_str(), e.b);
                case kRessourceItemsGiven:
                    return Gear::format("ressources %s gets %d:%d", name.c_str(), e.b, e.c);
                default:
                    return "";
            }
        }
        case FlowEvent::kSequence: {
            if (!seqLog) return "";
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            if (e.a < 0) return Gear::format("seq %s all %s", name.c_str(), e.b ? "complete, rearmed" : "complete");

            return Gear::format("seq %s %d complete", name.c_str(), e.a);
        }
        case FlowEvent::kMusic: {
            if (!musicLog) return "";
            const std::string name =
                e.object ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key()) : std::string("-");
            switch (e.c) {
                case kMusicRefused:
                    return Gear::format("music %d priority %d refused", e.a, e.b);
                case kMusicStarted:
                    return Gear::format("music %d priority %d started", e.a, e.b);
                case kMusicStopToSilence:
                    return Gear::format("music stop: %d (priority %d) to the silence", e.a, e.b);
                case kMusicStopRefused:
                    return Gear::format("music stop refused: %d (priority %d)", e.a, e.b);
                case kMusicPlayerStartPassed:
                    return Gear::format("music player %s: start tests passed (music %d, delay %.3f s)", name.c_str(),
                                        e.a, e.b * kMillisecondsToSeconds);
                case kMusicPlayerAsks:
                    return Gear::format("music player %s asks for music %d priority %d", name.c_str(), e.a, e.b);
                case kMusicPlayerStopPassed:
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
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    const f32& dt = dt_;

    const LyN::Sound::SnlModifier* music = player.music();
    if (!music || !sound) return;
    const LyN::Sound::SnlLink* link = music->link();

    // An entry of the music's link as "id (sound + mix)": "hole" for a missing sound, "-" for no entry
    auto entryText = [&](i32 index) -> std::string {
        if (!link || index < 0 || size_t(index) >= link->entries.size()) return "-";
        const LyN::Sound::SnlLink::Entry& entry = link->entries[size_t(index)];
        return Gear::format("%u (%s%s%s)", entry.name, entry.sound ? library.nameOf(entry.sound).c_str() : "hole",
                            entry.mix ? " + " : "", entry.mix ? library.nameOf(entry.mix).c_str() : "");
    };

    const MusicSeen now{music->state(),        music->currentEntry(), music->nextEntry(),
                        music->currentSound(), music->nextSound(),    music->xtraSound()};
    if (now.state != musicSeen.state || now.current != musicSeen.current || now.next != musicSeen.next ||
        now.currSound != musicSeen.currSound || now.nextSound != musicSeen.nextSound ||
        now.xtraSound != musicSeen.xtraSound) {
        std::printf("%6u %7.3f music state %d current %s next %s clock %.3f sounds %u %u stinger %u\n", frame,
                    frame * dt, now.state, entryText(now.current).c_str(), entryText(now.next).c_str(), music->clock(),
                    now.currSound, now.nextSound, now.xtraSound);
        musicSeen = now;
    }

    if (!row) return;
    for (const auto& [what, id] : {std::pair<const char*, LyN::Sound::System::InstanceId>{"current", now.currSound},
                                   {"next", now.nextSound},
                                   {"stinger", now.xtraSound}}) {
        if (!id) continue;
        for (const auto& voice : sound->voices(id)) {
            if (voice.snapshot) {
                std::printf("%6u %7.3f music %s snapshot %s weight %.3f\n", frame, frame * dt, what,
                            library.nameOf(voice.setKey).c_str(), voice.weight);
            } else {
                std::printf("%6u %7.3f music %s voice %s bus %u level %d mB\n", frame, frame * dt, what,
                            library.nameOf(voice.setKey).c_str(), voice.bus, voice.level);
            }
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
