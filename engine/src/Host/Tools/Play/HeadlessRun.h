#pragma once

#include <memory>

#include "Console/Console.h"
#include "Tools/Play/HeadlessOptions.h"

// One run of ZOMBI --headless: the options (HeadlessOptions) and the run itself, whose steps are the member functions
// of the Headless*.cpp files. execute (HeadlessRun.cpp) makes the library, the scene, the player session and the sound
// system, and runs the frames; every check below prints what its option watches, and keeps what it saw last.
namespace Host::Network {
class CoopSession;
}

namespace Host::Tools {

struct HeadlessRun : HeadlessOptions {
    // The whole run (HeadlessRun.cpp): the setup, the frame loop and the --sound-wav file. Returns the exit code.
    int execute(int argc, char** argv);

    // What a run holds: the objects execute makes (they can't be default-constructed, so they stay its locals),
    // which the steps below reach through these. sound_ and soundWorld_ point at the unique_ptrs, as the level change
    // replaces the sound world they hold. A step starts with a prologue of references to these under the names the
    // old headlessMain used (`LyN::BigFile::Library& library = *library_;`, `const f32& dt = dt_;`): dt is a
    // reference on purpose, a copy changes the compiled float code.
    LyN::BigFile::Library* library_ = nullptr;
    PlayerSession* player_ = nullptr;
    std::unique_ptr<LyN::Sound::System>* sound_ = nullptr;
    std::unique_ptr<LyN::Sound::SoundWorld>* soundWorld_ = nullptr;
    f32 dt_ = 0;  // the frame time the run's frames and rows are timed with (1 / --fps)

    // The developer console (ZD_CONSOLE, Host/Console): off unless the variable is set; --console's lines and the keys of
    // the input script (the ` key opens it) drive it
    Host::Console::Console console_;

    u32 frame = 0;  // the script's frame being run (the rows' number)
    u32 hudFrame = 0;  // the frame being run, as the --hud and --rumble lines number it (0: the start)

    // The front-end probe mode: --front-end-input and the --front-end-* probes (HeadlessFrontEnd.cpp)
    int frontEndProbeRun();

    // The game flow's text: --flow, --seq, --missions, --dialogs, --scanner, --minimap, --drops, --ressources and
    // --music (HeadlessFlowLog.cpp)
    std::string flowText(const FlowEvent& e);

    // --music: the music system's state, current and next entry and their sound instances, as last printed
    struct MusicSeen {
        i32 state = -1, current = -2, next = -2;
        LyN::Sound::System::InstanceId currSound = 0, nextSound = 0, xtraSound = 0;
    };

    MusicSeen musicSeen;
    void musicCheck(u32 frame, bool row);
    std::set<std::string> musicLines, musicLinesBefore;  // the lines printed in this frame and in the one before
    bool musicRepeat(const FlowEvent& e, const std::string& t);
    void musicFrameEnd();
    void printFlow(i32 frame);
    void printBoot(u32 frame);
    int coopStart(std::unique_ptr<Host::Network::CoopSession>& coop);

    // The GamePad applications and the inventory (HeadlessAppLogs.cpp): each keeps the line it printed last
    std::string drcLast;  // --drc
    void drcCheck(u32 frame);
    std::string scoreLast;  // --score
    void scoreCheck(u32 frame);
    std::string cctvLast;  // --cctv
    void cctvCheck(u32 frame);
    std::string macroMapLast;  // --macro-map
    void macroMapCheck(u32 frame);
    std::string workbenchLast;  // --workbench
    u32 workbenchKey = 0;
    void workbenchCheck(u32 frame);
    std::string mouseLast;  // --mouse
    void mouseCheck(u32 frame);
    std::string displaysLast;  // --displays
    void displaysCheck(u32 frame);
    u32 firePlayersLast = ~0u;  // --fire-players
    void firePlayersCheck(u32 frame);
    std::string inventoryLast;  // --inventory
    void inventoryCheck(u32 frame);

    // The per-frame row of the player's state (HeadlessRow.cpp)
    std::vector<InputStep> steps;  // --input's script
    u32 cinematicLogLast = ~0u;  // --cinematic-locks
    Gear::Vec3 lastFeet;  // (from the play's start)
    u32 lastFrame = 0;
    Gear::Vec3 feetOf();
    void dynReports(const LyN::Dynamics::Dyn& d);  // --reports
    void print(u32 frame);

    // --sound: the audio of a frame, at the mixer's rate (stereo) (HeadlessSoundLogs.cpp)
    bool soundStarts = false;  // --music alone plays the sounds without printing the gamecode's
    std::vector<std::pair<LyN::Sound::System::InstanceId, std::string>>
        soundStartLines;  // the starts waiting to be named (SA-035)
    u32 mixFrames = 0;
    std::vector<f32> mixBuffer;
    std::vector<i16> soundPcm;
    std::vector<std::pair<LyN::Sound::System::InstanceId, u32>>
        muteWatch;  // --sound-mute: the instance, its first frame
    u32 soundProbeKey = 0;
    std::vector<LyN::Sound::System::InstanceId> soundProbes;

    // --breath: the breath list's last item, instance, playing state and what the instance plays
    i32 breathItem = -1, breathInstance = 0;
    bool breathPlaying = false;
    std::string breathSet;

    // and the anxious voice's list (+0xCB0) the same way
    i32 anxiousItem = -1, anxiousInstance = 0;
    bool anxiousPlaying = false;
    std::string anxiousSet;
    std::string lastInteract = "|";  // --interact: the prompt and behaviours last seen
    size_t lastKeyedProbes = size_t(-1), lastKeyedWaiting = size_t(-1);  // --sound-keyed: the counts last printed
    LyN::K3D::RenderParamsManager::View lastRenderParams;  // --render-params: the view last printed
    size_t lastRenderVolumes =
        size_t(-1);  // --render-params: the volumes in the list at the last frame (none before the first)
    size_t lastRenderVolumeTotal = 0;  // --render-params: the level's volumes at the last frame
    std::vector<std::string> lastFields;  // --fields
    std::vector<OBJ*> bindsSaid;
    void fieldsCheck(u32 f);
    std::vector<std::string> lastSources;  // --sound-sources
    void sourcesCheck(u32 f);
    void soundFrameLogs(u32 frame, bool rows);

    // The level's objects (HeadlessWorldLogs.cpp)
    std::vector<DoorState> lastDoors;  // --doors
    std::string doorName(OBJ* o);
    void doorLine(u32 f, const DoorState& d, const char* what);
    void doorsCheck(u32 f);

    // --commodes: the doors' commodes (docs/gpe/commodes.md)
    struct CommodeSeen {
        CommodeState s;
        Gear::Vec3 pos, sight;
    };

    std::vector<CommodeSeen> lastCommodes;
    void commodesCheck(u32 f);
    std::map<OBJ*, std::string> lastLoot;  // --loot: the containers' and the looting's lines as last printed
    std::string lastLooting;
    void lootCheck(u32 f);
    std::map<OBJ*, std::string> lastLootCallbacks;  // --loot-callbacks
    void lootCallbacksCheck(u32 f);
    std::string lastGamerTag;  // --gamertag
    void gamerTagCheck(u32 f);
    std::map<OBJ*, std::string> lastPickup;  // --pickups: each pickup's line as last printed
    void pickupCheck(u32 f);
    std::vector<std::string> lastRess;  // --ressources: the manager's lists as last printed
    void ressCheck(u32 f);

    // The survivors' look (HeadlessSurvivorLogs.cpp)
    static std::pair<u32, u32> visibleMaterial(OBJ* o, u32 sub);
    static u32 visibleExtra(OBJ* o);
    std::string lastSurvivorLook;  // --survivor-look
    void survivorLookCheck(u32 f);
    std::string lastArms;  // --arms
    void armsCheck(u32 f);
    void survivorVisualsCheck(u32 f);  // --survivor-visuals

    // The zombies, their corpses and ragdolls (HeadlessZombieLog.cpp): --zombies shows the spawners as the last frame
    // left them
    std::vector<ZombieState> lastZombies;
    std::set<OBJ*> omniscientDone;  // --omniscient
    std::string objName(OBJ* o);
    bool zombieShown(const ZombieState& z);
    void zombieRow(u32 f, const ZombieState& z);
    void zombiesCheck(u32 f);
    void motionAndZombieRows(u32 frame);

    // --melee: the pafs the gamecode sent this frame (HeadlessPafLogs.cpp), and --ray: the probes
    u32 pafEvery = 0;  // --paf: a paf to the player every period (the first a period in), before the frame
    u32 pafSent = 0;
    void pafsCheck(u32 f);
    void probesCheck(u32 f);

    // --minimap-lag: the minimap's icons against the camera of the frame they were placed in (HeadlessMinimapLag.cpp)
    void minimapLagStart();
    void minimapLagCheck(u32 f);
    Gear::Vec3 minimapLagLastSight{};

    // --gore: the effects' events of this frame, and the projections (HeadlessGoreLog.cpp)
    std::unordered_map<u32, u32> effectIds;  // world object serial, not an address reused by a later effect
    u32 effectCount = 0;
    void goreCheck(u32 f);
    std::map<std::tuple<u32, u32, u32, u32>, std::pair<u32, i32>> projections;
    void projectionsCheck(u32 f);

    // The test switches that act at a frame (HeadlessScriptedActions.cpp)
    void scriptedActions();

    // After each frame: the logs of what it did (HeadlessFrame.cpp)
    void afterFrame(u32 frame, bool rows);
};

}  // namespace Host::Tools
