// ZOMBI's window (App/Main.cpp): launched plainly, the game's boot (the logos, the start screen, the
// menu); otherwise flies around ZOMBI levels, or plays one, or renders offscreen.
//
//   ZOMBI [--data <Data dir>] [--map <path part> --worlog <Wor Descriptors.txt>] [--wog <level state>
//         [--all-slots]] [world key hex...]
//         [--screenshot out.png] [--size 1600x900] [--camera x,y,z,yawDeg,pitchDeg] [--fov degrees]
//         [--play --display 1] (capture the GamePad's camera and FIRe players)
//         [--frames N] [--time seconds] [--path "x,y,z,yaw,pitch;x,y,z,yaw,pitch"] [--replay cameras.txt]
//         [--play [--play-input script] [--play-shots N] [--play-history K] [--play-start x,y,z,yawDeg]
//          [--play-give weapon[,clip,reserve]] [--play-give-item type,count] [--play-profile rebirth|new]
//          [--play-weather 0|1|2] (weather script call at play start, for captures)
//          [--play-paf type,damage,period]
//          [--play-continue slot] (load a saved survivor before this session starts)
//          [--play-opening] (a scripted or --play-start run keeps M01's opening: docs/engine.md)
//          [--play-generator] (such a run begins past M01's generator too: docs/engine.md)
//          [--play-subtitles] (the subtitles option on, as the options menu's item 7 sets it; the headless --subtitles;
//          with --front-end-play once the main menu is up)
//          [--play-drc-level N] [--play-shortcut ID] [--play-mission ACTION,M,O]
//          [--play-zpaf type,damage,weaponType,part,start,period,count]
//          [--play-zplace name,x,y,z,yawDeg] [--play-zevolved NAME] [--play-zapply NAME] [--play-omniscient NAME]
//          [--play-obj-apply name,0|1] (an object's apply control before the first frame)
//          [--play-light name,multiplier] (a level light's multiplier, MDF_Setf 1, before the first frame)
//          [--play-matanim target,channel,on,start] [--play-camera x,y,z,yawDeg,pitchDeg]]
//         [--local-second N]
//   (--play-camera: the end of the play rendered from that free camera instead of the player's,
//   with --fov's field of view when given: a close look at a zombie the play left somewhere)
//   (--play-give WPN_BaseballBat_Entity: the weapon given at the spawn, a tools' stand-in for the
//   pickup, docs/gameplay/melee.md 12; with ,clip,reserve its clip and a stand-in reserve, as
//   headless --give; --play-give-item (any number): headless --give-item at the spawn, an item
//   given as a script's Exec_InventoryAddItem would; --play-paf: a paf to the player every period seconds, as
//   headless --paf; --play-zpaf: headless --zpaf, pafs from the player to the nearest living
//   zombie (any number); --play-zplace (any number): headless --zplace, a zombie spawner moved before it
//   spawns; --play-zapply (any number): headless --zapply, a spawner started as a script would;
//   --play-omniscient: headless --omniscient, the spawners' zombies sent after the
//   player as a script's omniscience would; --play-matanim: headless --matanim, a material
//   animation channel switched on the nearest zombie or the weapon in use: test switches,
//   docs/deviations.md 7; --play-drc-level: headless --drc-level, the Prepper pad's level set at
//   play, a test switch for the scanner without the kit's script; --play-shortcut (any number):
//   headless --shortcut, a manhole's shortcut discovered at play; --play-mission (any number):
//   headless --mission at play, before the items are given: a mission or objective activated,
//   validated, silenced or reset as a script's mission exec does)
//   ZOMBI --list-wogs [text]   (every level state, or those whose name contains the text, and the
//                               worlds of one given by its exact name; docs/levels.md)
//
// Controls: drag to look, WASD to move, Q/E down/up, Shift for speed, scroll to change speed,
// P saves the next 30 frames as displayed with their cameras (out/capture/<time>/; --replay
// renders the same frames offline, to compare).
// Play mode (--play, or Enter): the player (the gamecode library, librabbids.dylib, run through
// Tools/Play/PlayerSession.h), spawned at Player_Start_LD, with the game's keys (W/A/S/D, hold Left
// Shift to run, F the torch: on at the press, a hold switches the beam, a tap while on turns it
// off) and mouse look; Esc leaves it. --local-second N: the local time's second the gamecode
// reads (the zombies' looks; the clock's in play, as the game's, 0 offscreen, -1 the clock's:
// Tools/Play/PlayerSession.h).
//
// Sound plays while flying (not with --screenshot); /nosound (or ZD_NO_SOUND=1) turns it off.
//
// What is in this file, top to bottom:
//   the helpers   worldsMatching and findByName (resource keys from names), makeFirePlayer (ZD_FIRE), the play
//                 mode's camera, displays and masks as the PC window shows them (pcPlayer*), gameDt (TIME's clamp)
//   Play          play mode's state, and startSession: the game flow's direct start with the --play-* switches
//   Viewer        the window's frame handler (Platform's AppHandler): update, render, the status line, the capture
//                 key; the offscreen --front-end-play runs call its frames too
//   viewerMain    the options, the level load, the offscreen modes (--list-wogs, --boot-time, --front-end-screen,
//                 --play, --replay, --path, --front-end-play) and the window's run

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "CollisionObject/COB.h"
#include "Camera/View.h"
#include "Motion/PhysicsWorld.h"
#include "NavigationModifier/NavModifier.h"
#include "Navigation/Implementation.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Perf.h"
#include "Console/Console.h"  // ZD_CONSOLE: the developer console (ours)
#include "DebugFeatures/DebugFeatures.h"  // the retail game's own developer features (ZD_DEBUG)
#include "Overlay/StatusOverlay.h"  // ZD_OVERLAY: build, frame rate, level and player text over the frame
#include "Dynamics/Dyn.h"
#include "FIRe/Movie.h"
#include "K3D/Material.h"
#include "Strings/StringSystem.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/FIRePlayer.h"
#include "K3D/Scene.h"
#include "K3D/SectorItems.h"
#include "K3D/WorldVisuals.h"
#include "Resource/ResourceContainer.h"
#include "World/WorldGroup.h"
#include "Platform/Platform.h"
#include "App/Bench.h"
#include "App/MouseLog.h"
#include "Render/Backend.h"
#include "Render/Renderer.h"
#include "Render/RenderThread.h"
#ifdef ZD_VR
#include "VR/Headset.h"
#endif
#include "Sound/SoundWorld.h"
#include "Sound/SLib/System/PropagationWorld.h"
#include "App/DataFolder.h"
#include "App/DisplayStart.h"
#include "App/ExeOptions.h"
#include "App/StartupError.h"
#include "App/Viewer.h"
#include "AiNative/UniverseConfig.h"
#include "Tools/Play/InputScript.h"
#include "Tools/Play/PlayerSession.h"
#include "Particles/ParticleSystem.h"
#include "SaveGame/SaveImplementation.h"
#include "BootEnvironment/BootEnvironment.h"

namespace {

constexpr f32 kDegToRad = 3.14159265f / 180.0f;

// The game's frame at 60 Hz, and the longest frame the renderer and the particles take (TIME's clamp is gameDt's).
constexpr f32 kFrameStep = 1.0f / 60.0f;
constexpr f32 kLongestFrame = 1.0f / 6.0f;

// The base of the hexadecimal keys and names the options and the resources spell (strtoul).
constexpr int kHexBase = 16;

// The Windows virtual keys the window reads (Platform::Input::vk is indexed by them).
constexpr size_t kVirtualKeyReturn = 0x0D;
constexpr size_t kVirtualKeyEscape = 0x1B;
constexpr size_t kVirtualKeyDown = 0x28;
constexpr size_t kVirtualKeyFlyToggle = 0xDC;  // VK_OEM_5: the inspector's fly toggle (not the game's Escape)

// DirectInput's wheel: lZ counts 120 a notch (up positive); IO's masks 8 and 16 read it.
constexpr f32 kWheelUnitsPerNotch = 120.0f;

// CAM_ViewFlagsSet's bits (View::flags, +0x164) that the TV's display entries test (0x63BD40).
constexpr u32 kViewFlagNoDisplayEntry = 0x80;  // a view with this flag makes no display entry
constexpr u32 kViewFlagsGamePadBuffer = 0x1800;  // 0x800 or 0x1000: the view renders to the GamePad's 16x16 buffer
constexpr int kRectangleValues = 4;  // a view's rectangle: x, y, width, height
constexpr u32 kViewCount = u32(LyN::Camera::kViewCount);  // the engine's four views (0 is the window's)

// TIME's frame time (0x469930).
constexpr f32 kFramesPerSecond = 60.0f;  // /forcedtframes:n and /maxdtframes:n count 60ths of a second
constexpr f32 kDefaultLongestFrame = 0.1666661f;  // the dt clamp, s

// The free camera's controls (the inspector's own, not the game's).
constexpr f32 kMouseLookRadiansPerPixel = 0.004f;
constexpr f32 kPitchLimit = 1.55f;  // rad, a little under straight up and down
constexpr f32 kInitialSpeed = 6.0f;  // m/s
constexpr f32 kSpeedMinimum = 0.5f;
constexpr f32 kSpeedMaximum = 200.0f;
constexpr f32 kSpeedPerWheelNotch = 1.05f;  // the speed is multiplied by this to the power of the wheel
constexpr f32 kShiftSpeedFactor = 4.0f;

// Falling this far below the spawn warns once: the loaded worlds have no ground there.
constexpr f32 kFallWarningDistance = 50.0f;

// The status line's numbers. The frame rate shown is an exponential average: this much of the old, the rest the new.
constexpr f32 kFpsKept = 0.9f;
constexpr f32 kFpsNew = 0.1f;
constexpr f32 kPercent = 100.0f;
constexpr f32 kDegreesPerTurn = 360.0f;
constexpr size_t kStatusSize = 384;  // the status line's buffer

// --front-end-screen's capture script: the keys it presses and when (a frame counts from 1, at 60 Hz). The menu's
// categories are rows below the options' page; row n is reached by n presses of Down, 15 frames apart.
constexpr u32 kEnterFrame = 30;  // the frame of the first Enter (every page but the start screen)
constexpr u32 kSlotsSecondEnterFrame = 60;  // the slots page: a second Enter
constexpr u32 kOptionsDownFrame = 50;  // the options page and the categories: the first Down
constexpr u32 kOptionsEnterFrame = 65;  // ... and an Enter after it
constexpr u32 kFirstCategoryFrame = 80;  // the frame the first category's row is reached
constexpr u32 kCategoryRowFrames = 15;  // the frames between one row's Down press and the next
constexpr u32 kStopStartFrame = 24;  // the frame each page is rendered at (a category's: after its Enter)
constexpr u32 kStopMainFrame = 120;
constexpr u32 kStopSlotsFrame = 80;
constexpr u32 kStopOptionsFrame = 90;
constexpr u32 kStopCategoryAfter = 35;  // frames after the category's Enter
constexpr u32 kStopRemapAfter = 75;  // the remap page needs its own presses first:
constexpr u32 kRemapEnterAfter = 45;  // an Enter,
constexpr u32 kRemapFirstDownAfter = 20;  // and two Downs
constexpr u32 kRemapSecondDownAfter = 35;
constexpr u32 kStopCreditsAfter = 600;  // the credits scroll for ten seconds
constexpr i32 kRowController = 0;  // the categories' rows
constexpr i32 kRowControls = 1;
constexpr i32 kRowKeyboard = 2;  // the keyboard page and the remap page
constexpr i32 kRowDisplay = 3;
constexpr i32 kRowSound = 4;
constexpr i32 kRowLanguage = 5;
constexpr i32 kRowCredits = 7;

// --front-end-play's timing (milliseconds).
constexpr i32 kFlowStateMainMenu = 0xB;  // the game flow's main menu (0x1019E270): the global save is read by then
constexpr f64 kStallMilliseconds = 250.0;  // --front-end-play-stalls: a frame whose update took longer is reported
constexpr f64 kMillisecondsPerSecond = 1000.0;

// A screenshot runs the game clocks first, at 30 frames a second.
constexpr f32 kDefaultScreenshotSeconds = 10.0f;
constexpr f32 kScreenshotStep = 1.0f / 30.0f;

// The shipped FONTS.mat's resource key (--str-test).
constexpr u32 kFontsMaterialKey = 0xDB0110E3u;

// The camera when the scene gives its focus: 8 m back, 8 m aside and 4 m up, looking down a little.
constexpr f32 kInitialCameraPitch = -0.3f;

// --play-start's degrees to radians, spelled as one literal (a float that may differ from kDegToRad by a rounding
// step).
constexpr f32 kPlayStartDegToRad = 0.017453292f;

// The paths the capture and the offscreen sequences print.
constexpr size_t kPathSize = 1024;

// viewerMain's exit code for a command line it can't use (the others are 0 and 1).
constexpr int kExitUsage = 2;

// The options' defaults and limits.
constexpr u32 kDefaultWidth = 1600;  // --size's default, px
constexpr u32 kDefaultHeight = 900;
constexpr u32 kDefaultUntilFrames = 3600;  // --front-end-play-until-frames: a minute at 60 Hz
constexpr f32 kShortestFrontEndFrame = 0.001f;  // --front-end-play-dt's least, s
constexpr size_t kWogExtensionLength = 4;  // ".wog"
constexpr size_t kPngExtensionLength = 4;  // ".png", cut off a screenshot's name for its sequence's stem

// The field counts of the options' sscanf formats (the number its call has to return).
constexpr int kPoseFieldCount = 5;  // x,y,z,yawDeg,pitchDeg: --camera, --path, --play-camera, a replay's frame
constexpr int kTeleportFieldCount = 5;  // --play-teleport T,x,y,z,yawDeg
constexpr int kPlayStartFieldCount = 4;  // --play-start x,y,z,yawDeg
constexpr int kSpawnerPlaceFieldCount = 4;  // --play-zplace's x,y,z,yawDeg after the name
constexpr int kMissionFieldCount = 3;  // --play-mission ACTION,M,O
constexpr int kMissionActionCount = 5;  // activate, validate, silence, osilence, reset
constexpr int kPafRequiredFieldCount = 3;  // --play-paf type,damage,period (the f2C and the direction are optional)
constexpr int kMatAnimFieldCount = 4;  // --play-matanim target,channel,on,start
constexpr int kReplaySizeFieldCount = 3;  // a capture's "# size WxH fov F" line
constexpr int kReplayFrameFieldCount = 7;  // a capture's x,y,z,yaw,pitch dt clock line
constexpr int kNavPathFieldCount = 6;  // ZD_NAV_PATH=x,y,z:x,y,z

// "Wor Descriptors.txt" is a leftover build log shipped with the game; it maps world
// keys to their original source paths (see docs/recon.md).
std::vector<u32> worldsMatching(const std::string& logPath, const std::string& part) {
    std::ifstream log(logPath);
    std::string line;
    std::regex pattern(R"(Binarizing wor ([0-9A-F]+) \(([^)]*)\))");
    std::vector<u32> keys;
    while (std::getline(log, line)) {
        std::smatch match;
        if (std::regex_search(line, match, pattern) && match[2].str().find(part) != std::string::npos) {
            keys.push_back(u32(std::stoul(match[1].str(), nullptr, kHexBase)));
        }
    }

    return keys;
}

// A resource key by file name: an exact match (case-insensitive, extension optional) first,
// otherwise the only name containing the text. 0 if none or ambiguous.
u32 findByName(const LyN::BigFile::Library& library, const std::string& text, const std::string& extension) {
    auto lower = [](std::string mixedCase) {
        for (char& character : mixedCase) character = char(std::tolower(u8(character)));
        return mixedCase;
    };

    const std::string wanted = lower(text);
    const std::string wantedExtension = lower(extension);
    std::vector<std::pair<u32, std::string>> partialMatches;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string name = lower(entry.name);
            if (name.size() < wantedExtension.size() ||
                name.compare(name.size() - wantedExtension.size(), wantedExtension.size(), wantedExtension) != 0)
                continue;
            if (name == wanted || name == wanted + wantedExtension) return entry.key;
            if (name.find(wanted) != std::string::npos) partialMatches.push_back({entry.key, entry.name});
        }
    }

    std::sort(partialMatches.begin(), partialMatches.end());
    partialMatches.erase(std::unique(partialMatches.begin(), partialMatches.end()), partialMatches.end());
    if (partialMatches.size() == 1) return partialMatches[0].first;
    for (const auto& [key, name] : partialMatches) LOG_INFO("  candidate %08X %s", key, name.c_str());

    return 0;
}

// ZD_FIRE=<movie>[:frame] (docs/engine.md, docs/formats/fire.md): a FIRe movie by name or key, its
// root at that frame (1-based), drawn over every frame; ZD_FIRE_SET sets movie element properties
// ("path:prop=value,...;...", FIRe/Movie.h), ZD_FIRE_SOLO=path hides everything beside the
// path's clips, ZD_FIRE_ADVANCE=seconds runs its clock first. Without ActionScript the movie shows
// its timelines' own state; ZD_FIRE_SCRIPTS=1 runs it (its classes, frame scripts, tweens), and
// ZD_FIRE_RUN="frames N;event NAME ARG,...;..." (FIRe/FIRePlayer.h, which implies the scripts) runs
// frames and sends it the gamecode's events first, on the engine's clock (getTimer included).
std::unique_ptr<LyN::FIRe::Player> makeFirePlayer(const LyN::BigFile::Library& library, const std::string& spec) {
    std::string name = spec;
    u32 frame = 1;
    if (const size_t colon = spec.rfind(':'); colon != std::string::npos) {
        name = spec.substr(0, colon);
        frame = u32(std::max(1, std::atoi(spec.c_str() + colon + 1)));
    }

    char* end = nullptr;
    u32 key = u32(std::strtoul(name.c_str(), &end, kHexBase));
    if (!(end && *end == 0 && library.find(key))) key = findByName(library, name, ".feu");
    if (!key) {
        LOG_ERROR("ZD_FIRE=%s: no such movie", spec.c_str());
        return nullptr;
    }

    try {
        auto bytes = library.read(key);
        if (!bytes) throw Gear::LoadError("not in the archives");
        std::shared_ptr<const LyN::FIRe::Movie> movie =
            LyN::FIRe::Movie::fromResource(LyN::Resource::Resource(std::move(*bytes)));
        const char* run = Gear::switchGet("ZD_FIRE_RUN");
        const bool scripts = run || Gear::switchGet("ZD_FIRE_SCRIPTS");
        auto player = std::make_unique<LyN::FIRe::Player>(movie, library, "English", scripts);

        if (run) player->useEngineClock(true);  // the steps run at once: getTimer follows the frames
        player->root().gotoFrame(frame - 1);
        if (const char* advanceText = Gear::switchGet("ZD_FIRE_ADVANCE"))  // at 60 engine frames a second
            for (f32 elapsed = 0, limit = f32(std::atof(advanceText)); elapsed + 1e-6f < limit; elapsed += kFrameStep)
                player->advance(kFrameStep);
        if (run) LyN::FIRe::runDebugSteps(*player, run);
        if (const char* path = Gear::switchGet("ZD_FIRE_SOLO")) {
            // along the path, every other child hidden
            LyN::FIRe::MovieClip* clip = &player->root();
            std::string rest = path;
            while (clip && !rest.empty()) {
                const size_t dot = rest.find('.');
                const std::string part = rest.substr(0, dot);
                rest = dot == std::string::npos ? "" : rest.substr(dot + 1);
                LyN::FIRe::DisplayObject* keep = clip->childByName(part);
                for (const auto& [depth, child] : clip->children()) child->setVisible(child.get() == keep);
                clip = keep && keep->kind() == LyN::FIRe::DisplayObject::Kind::MovieClip
                           ? static_cast<LyN::FIRe::MovieClip*>(keep)
                           : nullptr;
            }
        }

        if (const char* set = Gear::switchGet("ZD_FIRE_SET")) LyN::FIRe::applyElementSettings(player->root(), set);
        Gear::traceWrite(Gear::Channel::FireMovie, "ZD_FIRE: %s (%08X), frame %u\n", library.nameOf(key).c_str(), key,
                         frame);
        return player;
    } catch (const std::exception& error) {
        LOG_ERROR("ZD_FIRE=%s: %s", spec.c_str(), error.what());
        return nullptr;
    }
}

// The render camera for the player's view: the viewport's, which the gamecode's camera sets from
// the camera object's matrix (X right, Y the view, Z up) and its field of view. Yaw and pitch are
// kept for the title and captures.
Host::Render::Camera playerCamera(const Host::Tools::PlayerSession& player, u32 display = 0, bool submitted = false) {
    Host::Render::Camera camera;
    const LyN::Camera::View* viewport = LyN::Camera::view(display);

    // A cinematic camera can own TV view 0 even when no playable actor exists
    // (CineCAM in the outgame world). CAM_ViewMatrixSet receives that camera's
    // matrix at the views manager's frame end, 0x102E0C10/0x64A4C0. `submitted`: the view as the frame began
    // (View::submittedMatrix, T363)
    const Gear::Mat4& matrix = viewport && viewport->hasCamera
                                   ? (submitted ? LyN::Camera::displayMatrix(*viewport) : viewport->matrix)
                                   : player.viewMatrix();
    camera.position = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    camera.look = {matrix.at(0, 1), matrix.at(1, 1), matrix.at(2, 1)};
    camera.up = {matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};
    camera.yaw = std::atan2(camera.look.y, camera.look.x);
    camera.pitch = std::asin(std::fmax(-1.0f, std::fmin(1.0f, camera.look.z)));
    camera.fovY = viewport && viewport->hasCamera ? (submitted ? LyN::Camera::displayFocal(*viewport) : viewport->focal)
                                                  : player.fovY();

    return camera;
}

// The PC window shows the view the gamecode's views manager sends to the TV (cam::windowView: [I]
// the renderer's composition stands in, docs/deviations.md T82): the player's camera's, or the
// sniper application's camera put in view 0 in its place (0x101D6CF0 -> 0x102DFD80). --display N
// inspects the engine's view N as it is; one the manager gave no camera (the GamePad's on PC) shows
// the window's view instead.
u32 pcPlayerView(u32 captureDisplay) {
    if (captureDisplay == 0) return u32(LyN::Camera::windowView());
    const LyN::Camera::View* viewport = LyN::Camera::view(captureDisplay);
    if (viewport && viewport->hasCamera) return captureDisplay;
    static bool warned = false;
    if (!warned)
        LOG_WARN("--display %u: the views manager gave view %u no camera; the window's view instead", captureDisplay,
                 captureDisplay);
    warned = true;

    return u32(LyN::Camera::windowView());
}

Host::Render::Camera pcPlayerCamera(const Host::Tools::PlayerSession& player, u32 captureDisplay = 0) {
    return playerCamera(player, pcPlayerView(captureDisplay));
}

std::vector<LyN::FIRe::Player*> pcPlayerFire(Host::Tools::PlayerSession& player, u32 captureDisplay = 0) {
    return player.fireDrawn(i16(captureDisplay));
}

// The display entries the TV shows after view 0's (0x63BD40 over views 1..3: a view without flag
// 0x80 makes one, a view with 0x800 or 0x1000 renders to the GamePad's 16x16 buffer, which PC never
// shows), each in its view's rectangle with the FIRe players whose screen is its index (0x628900)
// and its STR viewport. While the GamePad's screen is on (the game player's +0x26) the views manager
// gives the minimap's camera view 2, centred at 854/1280 of the window, and view 3, the whole of it:
// HUD_COMMANDER (FIRe player 2) shows there, and the controller's pointer (STR viewport 3)
std::vector<Host::Render::Renderer::Display> pcPlayerDisplays(Host::Tools::PlayerSession& player,
                                                              u32 captureDisplay = 0) {
    std::vector<Host::Render::Renderer::Display> displays;
    if (captureDisplay != 0) return displays;
    for (u32 viewIndex = 1; viewIndex < kViewCount; viewIndex++) {
        const LyN::Camera::View* view = LyN::Camera::view(viewIndex);
        if (!view || (view->flags & kViewFlagNoDisplayEntry) || (view->flags & kViewFlagsGamePadBuffer)) continue;
        Host::Render::Renderer::Display display;
        for (int i = 0; i < kRectangleValues; i++) display.rect[i] = view->rect[i];
        display.fire = player.fireDrawn(i16(viewIndex));
        display.strViewport = viewIndex;

        // Its own view of the level with a camera and masks something passes (the views manager's mode
        // 5, the minimap's picture in picture; mode 1's −1 passes nothing): its camera, its displays and
        // its render parameters' view. [I] The camera is the one the view had as the frame began, which is what
        // the exe's render thread draws while the frame's pass places the HUD's icons through it (T363)
        if (LyN::Camera::displayHasCamera(*view) && view->displayFlags != LyN::Camera::kDisplayAll &&
            view->displayFlags2 != LyN::Camera::kDisplayAll) {
            display.scene = true;
            display.camera = playerCamera(player, viewIndex, true);
            display.required = view->displayFlags ? view->displayFlags : 1u << viewIndex;
            display.excluded = view->displayFlags2;
            display.params = player.renderParams(viewIndex);
        }

        displays.push_back(std::move(display));
    }

    return displays;
}

// The window's view's masks (its CAM view's displays +0x16C / +0x170, which its display entry takes,
// 0x614B80): 0x47D820's render-instance test requires the first and rejects any bit of the second.
// 0x102E0040 puts 0x10000 (player) and 0x20000 (NPC) in the second for cinematic views. The sniper's
// 0x101D8090 clears view 0 on the first-person puppet; 0x101D6100 enables it on the iron-sight
// model; the minimap's floors (rabbids::NavGeometryGhost) take 0x20 off for the TV's
std::pair<u32, u32> pcPlayerViewMasks(u32 captureDisplay = 0) {
    const LyN::Camera::View* view = LyN::Camera::view(pcPlayerView(captureDisplay));
    const u32 required = view && view->displayFlags ? view->displayFlags : 1u << pcPlayerView(captureDisplay);
    const u32 excluded = view ? view->displayFlags2 : 0;

    return {required, excluded};
}

// The visual items the window's view takes, as the world keeps them (the items a view's masks reject aren't made)
const std::vector<LyN::K3D::VisualItem>& pcPlayerVisuals(const Host::Tools::PlayerSession& player,
                                                         u32 captureDisplay = 0) {
    const auto [required, excluded] = pcPlayerViewMasks(captureDisplay);
    return player.visualItems(required, excluded);
}

// TIME (0x469930): the frame's dt, clamped to 0.1666661 s, and 1/60 on the first frame
// (docs/formats/physics.md, Scheduling). The exe's /forcedtframes:n makes every frame n/60 s (DAT_00D93A68)
// and /maxdtframes:n clamps to n/60 s (DAT_00D30204) instead (on the command line, or in ZD_EXE_FLAGS: Host/App/ExeOptions.h,
// docs/debug_features.md).
f32 gameDt(f32 dt, bool first) {
    static const Host::App::ExeOptions& options = Host::App::exeOptions();
    const i32 forcedFrames = options.forceDtFrames.value_or(0);
    const f32 forced = forcedFrames > 0 ? f32(forcedFrames) / kFramesPerSecond : 0.0f;
    const f32 maximum =
        options.maxDtFrames ? f32(std::max(*options.maxDtFrames, 0)) / kFramesPerSecond : kDefaultLongestFrame;

    if (first) return forced != 0.0f ? forced : kFrameStep;
    const f32 frameTime = forced != 0.0f ? forced : dt;
    return maximum - frameTime < 0.0f ? maximum : frameTime;
}

// The camera's place as the player's feet (the camera's position and yaw; the eye height isn't
// known before a player exists)
Gear::Mat4 cameraStart(const Host::Render::Camera& camera) {
    Gear::Mat4 matrix = Gear::Mat4::identity();
    const f32 cosYaw = std::cos(camera.yaw);
    const f32 sinYaw = std::sin(camera.yaw);
    const Gear::Vec3 axes[3] = {{sinYaw, -cosYaw, 0}, {cosYaw, sinYaw, 0}, {0, 0, 1}};  // right, sight, up

    for (int column = 0; column < 3; column++) {
        matrix.at(0, column) = axes[column].x;
        matrix.at(1, column) = axes[column].y;
        matrix.at(2, column) = axes[column].z;
    }

    matrix.at(0, 3) = camera.position.x;
    matrix.at(1, 3) = camera.position.y;
    matrix.at(2, 3) = camera.position.z;
    return matrix;
}

// The player with its eye where the free camera is, facing the camera's yaw: a player that's already
// in the world moved there (and its fall stopped)
void placePlayerAtCamera(Host::Tools::PlayerSession& player, const Host::Render::Camera& camera) {
    Gear::Mat4 placement = cameraStart(camera);

    // This is a viewer-only move. Measure the current eye offset before changing the puppet:
    // teleport updates the camera before the skeleton's next pose, so measuring it after a first
    // teleport reads the old head frame and turns a distant free-fly move into a second, wrong
    // displacement. Rotate the measured local offset with the requested yaw and place once.
    const Gear::Mat4& feet = player.puppetMatrix();
    const Gear::Mat4& eye = player.viewMatrix();
    const Gear::Vec3 delta{eye.at(0, 3) - feet.at(0, 3), eye.at(1, 3) - feet.at(1, 3), eye.at(2, 3) - feet.at(2, 3)};

    for (int row = 0; row < 3; ++row) {
        f32 rotated = 0;
        for (int axis = 0; axis < 3; ++axis) {
            const f32 local = feet.at(0, axis) * delta.x + feet.at(1, axis) * delta.y + feet.at(2, axis) * delta.z;
            rotated += placement.at(row, axis) * local;
        }

        placement.at(row, 3) -= rotated;
    }

    player.teleport(placement);
}

LyN::Input::Input rawInput(const Host::Platform::Input& input) {
    LyN::Input::Input raw;
    for (size_t i = 0; i < raw.vk.size(); i++) raw.vk[i] = input.vk[i];
    raw.mouseButtons = input.mouseButtons;

    // The wheel as DirectInput's lZ, 120 a notch (up positive), which IO's masks 8 and 16 read
    raw.wheel = i32(std::lround(input.scroll * kWheelUnitsPerNotch));
    raw.mouseX = input.rawMouseX;
    raw.mouseY = input.rawMouseY;
    raw.pointerX = input.pointerX;
    raw.pointerY = input.pointerY;
    for (int i = 0; i < Host::Platform::kXInputUserCount; i++) raw.pads[i] = input.pads[i];
    raw.windowActive = input.windowActive;

    return raw;
}

// Play mode's state: the gamecode library, loaded at start-up (null if it can't be), and the
// player, made on first use.
struct Play {
    const LyN::BigFile::Library* library = nullptr;
    std::vector<u32> worlds;
    std::unique_ptr<Host::Tools::PlayerSession> player;
    bool haveStart = false;  // --play-start: the feet and the sight's yaw, instead of Player_Start_LD
    Gear::Mat4 start;
    std::string give;  // --play-give: the weapon given at the first spawn
    std::vector<std::pair<i32, i32>> giveItems;  // --play-give-item: items given at the first spawn
    i32 drcLevel = -1;  // --play-drc-level: the Prepper pad's level set at play (the headless mode's --drc-level)
    std::vector<i32> shortcuts;  // --play-shortcut: shortcuts discovered at play (the headless mode's --shortcut)
    std::vector<std::array<i32, 3>> missions;  // --play-mission: {action, mission, objective} (headless --mission)
    i32 weatherState = -1;  // --play-weather: Exec_Stop/Light/HeavyWeather at play start
    std::string profile;  // --play-profile: the save's state the first spawn loads (the headless mode's --profile)
    std::optional<u32> continueSlot;  // --play-continue: the save slot read before world init
    bool torchFull = false;  // --play-torch-full: lit, full battery for torch-specific captures
    bool opening = false;  // --play-opening: a scripted or --play-start run keeps the M01 opening
    bool generator = false;  // --play-generator: such a run begins past M01's generator too
    bool subtitles = false;  // --play-subtitles: the subtitles option on (the headless mode's --subtitles)
    bool scripted = false;  // a --play-input (or ZD_PLAY_INPUT) capture: a test run
    std::vector<std::string> zplace, zevolved, zapply;  // spawner test switches, at the first spawn
    std::vector<std::string> objApply;  // world-object apply switches for script activation probes
    std::vector<std::string> lights;  // --play-light: level lights' multipliers
    std::vector<std::string> events;  // --play-event: EVE_PlayAll inspection, not campaign activation
    std::vector<std::string> activators;  // --play-activator: live gamecode state machine
};

// --play-profile: the save's player state the first spawn loads into the inventory (the headless mode's
// --profile; a tools stand-in for the save manager's, docs/deviations.md T71)
void loadProfile(Host::Tools::PlayerSession& player, const LyN::BigFile::Library& library, const std::string& name) {
    if (name.empty()) return;
    if (!player.inventoryProfile(library, name)) LOG_ERROR("--play-profile: %s isn't rebirth or new", name.c_str());
}

// --play-give: the weapon given through the inventory (a tools' stand-in, docs/deviations.md 7)
void giveWeapon(Host::Tools::PlayerSession& player, const LyN::BigFile::Library& library, const std::string& spec) {
    if (spec.empty()) return;
    if (!player.weaponGive(library, spec)) LOG_ERROR("--play-give: %s isn't a weapon entity", spec.c_str());
}

// --play-zplace name,x,y,z,yawDeg: spawners moved before the first frame; then --play-zapply
// NAME: spawners started as a script would, after the moves. Scripted and live play alike.
void applySpawners(Host::Tools::PlayerSession& player, const LyN::BigFile::Library& library,
                   const std::vector<std::string>& zplace, const std::vector<std::string>& zevolved,
                   const std::vector<std::string>& zapply) {
    for (const std::string& spec : zplace) {
        const size_t comma = spec.find(',');
        Gear::Vec3 at;
        f32 yaw = 0;

        if (comma == std::string::npos ||
            std::sscanf(spec.c_str() + comma + 1, "%f,%f,%f,%f", &at.x, &at.y, &at.z, &yaw) !=
                kSpawnerPlaceFieldCount ||
            player.spawnerPlace(library, spec.substr(0, comma), at, yaw) == 0)
            LOG_ERROR("--play-zplace %s: no such spawner, or not name,x,y,z,yawDeg", spec.c_str());
    }

    for (const std::string& name : zevolved)
        if (player.spawnerEvolved(library, name) == 0) LOG_ERROR("--play-zevolved %s: no such spawner", name.c_str());
    for (const std::string& name : zapply)
        if (player.spawnerApply(library, name) == 0) LOG_ERROR("--play-zapply %s: no such spawner", name.c_str());
}

// The game session (Tools/Play/PlayerSession.h: the game flow's direct start, until play): the player at
// --play-start's place (the test switch) or the game's spawn; with neither a --play-start nor a
// Player_Start_LD in the loaded worlds, at the camera (the test switch: a level without a start).
// --play-profile (the save's player state the spawn loads), --play-zplace, --play-zevolved and
// --play-zapply before its first frame, --play-give at play. False (logged) when it can't start.
bool startSession(Play& play, const Host::Render::Camera& camera) {
    Host::Tools::PlayerSession& player = *play.player;
    std::optional<Gear::Mat4> start;
    if (play.haveStart) {
        start = play.start;
    } else if (!Host::Tools::PlayerSession::findStart(*play.library, play.worlds, "Player_Start_LD")) {
        LOG_WARN("play: no Player_Start_LD in the loaded worlds; the player starts at the camera");
        start = cameraStart(camera);
    }

    try {
        // A test run (a --play-start, a scripted --play-input) is a direct start past the M01
        // opening, as the headless mode's runs are (--play-opening keeps it; interactive play from the
        // level's start keeps it too): docs/engine.md, Direct starts
        const bool pastOpening = (play.haveStart || play.scripted) && !play.opening && !play.continueSlot;
        if (pastOpening) player.openingDoneSet();
        if (pastOpening && play.generator) player.generatorDoneSet();
        if (play.continueSlot) player.saveContinueSet(*play.continueSlot);
        player.startSession(start ? &*start : nullptr);
        if (play.subtitles && !player.subtitlesShow(true)) LOG_ERROR("--play-subtitles: no universe");
        loadProfile(player, *play.library, play.profile);
        if (pastOpening) player.openingDone();  // again after the profile fixture's new profile
        applySpawners(player, *play.library, play.zplace, play.zevolved, play.zapply);
        for (const std::string& spec : play.objApply) {
            const size_t comma = spec.rfind(',');
            if (comma == std::string::npos || (spec.substr(comma + 1) != "0" && spec.substr(comma + 1) != "1") ||
                !player.objectApply(*play.library, spec.substr(0, comma), spec[comma + 1] == '1', true))
                LOG_ERROR("--play-obj-apply %s: no such object or invalid switch", spec.c_str());
        }

        for (const std::string& spec : play.lights) {
            const size_t comma = spec.rfind(',');
            const f32 multiplier = comma == std::string::npos ? 0.0f : std::strtof(spec.c_str() + comma + 1, nullptr);
            if (comma == std::string::npos ||
                !player.lightMultiplierSet(*play.library, spec.substr(0, comma), multiplier))
                LOG_ERROR("--play-light %s: no such object or it has no light", spec.c_str());
        }

        player.runToPlay(kFrameStep);
        for (const std::string& event : play.events)
            if (!player.eventPlay(*play.library, event))
                LOG_ERROR("--play-event %s: no placed EVE object", event.c_str());
        for (const std::string& event : play.activators)
            if (!player.eventActivate(*play.library, event))
                LOG_ERROR("--play-activator %s: no placed event object", event.c_str());
        if (play.torchFull) player.torchFull();
    } catch (const std::exception& error) {
        LOG_ERROR("play: %s", error.what());
        return false;
    }

    giveWeapon(player, *play.library, play.give);
    for (const auto& mission : play.missions)
        if (!player.missionAct(mission[0], mission[1], mission[2]))
            LOG_ERROR("--play-mission %d,%d,%d: refused", mission[0], mission[1], mission[2]);
    for (const auto& [type, count] : play.giveItems)
        if (!player.inventoryItemGive(type, count)) LOG_ERROR("--play-give-item %d,%d: refused", type, count);
    if (0 <= play.drcLevel && !player.drcLevelSet(play.drcLevel)) LOG_ERROR("--play-drc-level: no game player");
    for (i32 id : play.shortcuts)
        if (!player.shortcutDiscover(id)) LOG_ERROR("--play-shortcut %d: no game manager", id);
    if (0 <= play.weatherState && !player.weatherSet(play.weatherState))
        LOG_ERROR("--play-weather: no weather manager");

    return true;
}

// The render thread of the running viewer, for the code that changes what the draw reads from outside it (the level loader's
// callbacks): null in the sync order
Host::Render::RenderThread* gRenderThread = nullptr;

// The device lock of the render thread (0x480640 / 0x480B60) for a scope: waits out the draw in progress and keeps the next one
// from starting; nothing in the sync order
class DeviceLock {
public:
    DeviceLock() : thread_(gRenderThread) {
        if (thread_) thread_->lock();
    }

    ~DeviceLock() {
        if (thread_) thread_->unlock();
    }

    DeviceLock(const DeviceLock&) = delete;
    DeviceLock& operator=(const DeviceLock&) = delete;

private:
    Host::Render::RenderThread* thread_;
};

// The window's frame handler (Platform's AppHandler): the retail boot or the inspector over a loaded level.
// update runs the game's frame (the logos, the front end, the player, or the free camera) and hands the renderer what
// it draws; render encodes it; status is the title's text; the capture key (P) writes the next frames.
class Viewer : public Host::Platform::AppHandler {
public:
    // syncLoading: the level states load in the frame that commits them (a test run's, repeatable)
    // instead of on the loader's worker as the live window's do
    Viewer(Host::Render::Renderer& renderer, LyN::Particles::ParticleWorld& particles, Host::Render::Camera camera,
           const std::unique_ptr<LyN::Sound::SoundWorld>& sound, Play& play, bool startPlaying,
           bool syncLoading = false)
        : play_(play), freeFovY_(camera.fovY), renderer_(renderer), particles_(particles), camera_(camera),
          sound_(sound), syncLoading_(syncLoading) {
        if (startPlaying) startPlay();
    }

    ~Viewer() override { stop(); }

    // One frame: the game's (the logos, the front end, the player or the free camera), then what the renderer draws
    // of it, the capture, the clocks and the sound. It stays one function: cut into steps at its seams (the logos,
    // the front end, the inspection, the items handed to the renderer) the compiler lays out its frame and its
    // calls differently (947 assembly lines differ, also with always_inline).
    void update(f32 dt, const Host::Platform::Input& windowInput) override {
        const Host::Platform::Input& platformInput =
            consoleFiltered(dt, windowInput);  // (ZD_CONSOLE: else the window's)
        if (statusOverlay_) statusOverlay_->frame(dt);  // the real frame time, for its frame rate
        frameDt_ = dt;
        handedOver_ = false;
        playerFrameRan_ = false;

        // The inspector's fly toggle is separate from the PC game's
        // VK_ESCAPE action (slot 0, 0x100015C0 / 0x1019EFF0).
        const bool flyKey = platformInput.vk[kVirtualKeyFlyToggle];
        if (flyKey && !flyKeyHeld_ && playing_ && !retailBoot_) flyFromPlayer();
        flyKeyHeld_ = flyKey;
        const bool logos = startup_ && !startup_->done();
        feed_.logos = logos;
        if (logos) {
            // 0xBC1F10 / 0x6AF890: the EXE's boot table completes before the
            // DLL's outgame loader. Its Bink audio uses the shared mixer.
            startup_->update(dt);
            feed_.kind = Feed::Kind::Logos;
        } else if (retailBoot_) {
            // The retail boot past the logos: the front end's frame, then the camera and the displays it set
            if (!frontEndStarted_) {
                play_.player->displayModesSet(Host::Platform::displayModes());
                feed_.frontEndFirst = true;  // (the renderer's video frames and boot image start empty)
                try {
                    play_.player->startFrontEnd();
                } catch (const LyN::AiNative::UniverseInvalid&) {
                    // 0x45BBD5: the exe checks the universe at its boot, ours at the front end's first frame
                    Host::App::startupError(Host::App::kUniverseInvalidText);
                    throw;
                }

                frontEndStarted_ = true;
            }

            LyN::Input::Input gameInput = rawInput(platformInput);
            if (frontEscapeQueued_) gameInput.vk[kVirtualKeyEscape] = true;
#ifdef ZD_VR
            if (headset_) headsetSteer(gameInput, dt);
#endif
            playerFrame([&] { play_.player->frontEndFrame(gameDt(dt, !frontEndFrameSeen_), gameInput); });
            cursorHeld_ = play_.player->cursorCentredTake();
            if (Host::App::MouseLog::enabled())
                mouseLog_.frame(++mouseLogFrame_, play_.player->drc(), (platformInput.mouseButtons & 1) != 0);
            u32 displayWidth = 0;
            u32 displayHeight = 0;
            bool fullscreen = false;
            bool vsync = true;

            if (play_.player->displayPresentationTake(displayWidth, displayHeight, fullscreen, vsync)) {
                // (the exe applies a resize in the hand-over with the render thread idle, 0x4830D0: the device lock)
                const DeviceLock lock;
                Host::Platform::displayPresentationSet(displayWidth, displayHeight, fullscreen, vsync);
            }
            frontEscapeQueued_ = false;
            if (play_.player->quitRequested()) Host::Platform::quit();
            frontEndFrameSeen_ = true;
            playing_ = play_.player->spawned();
            camera_ = pcPlayerCamera(*play_.player);
            feed_.kind = Feed::Kind::FrontEnd;
        } else {
            // Enter starts the inspection session; Esc (escape()) leaves it.
            const bool enter = platformInput.vk[kVirtualKeyReturn];
            if (enter && !enterHeld_ && !playing_) startPlay();
            enterHeld_ = enter;
            if (playing_) {
                // The player's frame, and the camera that follows the player
                LyN::Input::Input gameInput = rawInput(platformInput);
                if (frontEscapeQueued_) gameInput.vk[kVirtualKeyEscape] = true;
                frontEscapeQueued_ = false;
#ifdef ZD_VR
                if (headset_) headsetSteer(gameInput, dt);
#endif
                playerFrame([&] { play_.player->frame(gameDt(dt, firstPlayFrame_), gameInput); });
                cursorHeld_ = play_.player->cursorCentredTake();
                if (Host::App::MouseLog::enabled())
                    mouseLog_.frame(++mouseLogFrame_, play_.player->drc(), (platformInput.mouseButtons & 1) != 0);

                // The display's quit (lynutils::DisplayInterface vt+0x48, 0x6D8DD0: the menu's QUIT, also
                // after a session returned to the front end) ends the window, as in the retail boot
                if (play_.player->quitRequested()) Host::Platform::quit();

                // The spawn's height, again for a new actor (a rebirth's new actor waits at its template's
                // place, 55 m under the Safe House, until the start places it: not a fall)
                const void* actor = play_.player->playerActor();

                // The loading state's 0x601CF0 -> 0x601BC0 sweep removes the old
                // actor before 0x102D93A0 makes the next one. Keep the last view
                // [I, T103: the PC loading screen's exact camera is untraced]
                // through that interval; there are no puppet feet to inspect.
                if (actor && play_.player->puppetObject()) {
                    const f32 feetZ = play_.player->puppetMatrix().at(2, 3);
                    if (firstPlayFrame_ || actor != spawnActor_) {
                        spawnZ_ = feetZ;
                        spawnActor_ = actor;
                        fallWarned_ = false;
                    }

                    // Falling far below the spawn: the loaded worlds have no ground there. The Topo groups
                    // leave out the area's Common world, which holds its ground collision (docs/levels.md)
                    if (!fallWarned_ && feetZ < spawnZ_ - kFallWarningDistance) {
                        LOG_WARN(
                            "play: fell 50 m below the spawn: these worlds have no ground collision here. Load one of "
                            "the area's mission level states (M##_..., docs/levels.md, Playing), which include its "
                            "Common world");
                        fallWarned_ = true;
                    }

                    camera_ = pcPlayerCamera(*play_.player);
                } else {
                    spawnActor_ = nullptr;
                    fallWarned_ = false;

                    // No player, but the views manager gave the window's view a camera (the front end after
                    // the pause's QUIT: the outgame's, 0x102E0C10): the window shows it, as the retail
                    // boot's does; without one the last view stays
                    if (const LyN::Camera::View* windowViewport = LyN::Camera::view(u32(LyN::Camera::windowView()));
                        windowViewport && windowViewport->hasCamera)
                        camera_ = pcPlayerCamera(*play_.player);
                }

                firstPlayFrame_ = false;

                // FIRe's players over the view (the HUD), unless ZD_FIRE draws a movie of its own
                feed_.kind = Feed::Kind::Play;
            } else {
                updateFreeFly(dt, platformInput);
                feed_.kind = Feed::Kind::Fly;  // flying is the viewer's, not the game's: no HUD
            }
        }

        // What the renderer draws of the frame (in the sync order here, at the frame's end; the render thread's order hands it
        // over at the next frame's start, from the hand-over hook)
        if (!threadedOrder()) feedRenderer(dt);

        if (platformInput.key('p') && !captureHeld_ && captureLeft_ == 0) startCapture();
        if (captureAt_ >= 0 && (runTime_ += dt) >= captureAt_) {  // ZD_CAPTURE=seconds
            captureAt_ = -1;
            startCapture();
        }

        captureHeld_ = platformInput.key('p');
        dt_ = dt;
        clock_ += std::min(dt, kLongestFrame);  // the renderer's clamp
        {
            Gear::perf::Scope scope(Gear::perf::kSound);
            if (LyN::Sound::SoundWorld* const sound = sound_.get()) {
                // SLib's clocks (0x5C1EC0): the frame time is the game's (0x469930's cap), the wall-clock time
                // between its updates the real one (1/60 s on the first update): the music's fades and the start
                // delays follow the real time of a long frame
                sound->update(gameDt(dt, !soundUpdated_), {camera_.position, camera_.forward(), {0, 0, 1}},
                              soundUpdated_ ? dt : kFrameStep);
                soundUpdated_ = true;
            }
        }

        fps_ = dt > 0 ? fps_ * kFpsKept + (1.0f / dt) * kFpsNew : fps_;
        if (hud_ && hudPlays_) hud_->advance(dt);  // ZD_FIRE_PLAY: the movie's timelines run

        // The render thread's order: a frame whose update did not run the player's frame (the logos, the free camera) has
        // no hand-over hook; its data goes over now
        if (threadedOrder() && !handedOver_ && !playerFrameRan_) {
            if (play_.player) play_.player->submitDiscard();
            feedRenderer(dt);
            handOver();
        }
    }

    // logos: the BootSequence's videos and image first (off: the front end at once, a test run's)
    void setRetailBoot(const LyN::BigFile::Library& library, LyN::Sound::Mixer* mixer, bool logos = true) {
        retailBoot_ = true;
        if (logos) startup_ = std::make_unique<LyN::BootEnvironment::BootSequence>(library, mixer);
        play_.player->bootSequenceSet(startup_.get());

        // The level states load on the loader's worker while the frames go on (the exe's loading
        // thread: a request's status stays "loading" until it's loaded, 0x101B2540, so the flow's
        // loading screens, the intro and loading cinematics started with the load at 0x1019E040 /
        // 0x1019D7B0, play meanwhile), as --play's do (T80)
        if (!syncLoading_) play_.player->enableAsyncLoading();
    }

    // The gamecode asked the display to quit (a test run's end; the window quits through platform)
    bool quitAsked() const { return play_.player && play_.player->quitRequested(); }
    void setStatusOverlay(Host::Overlay::StatusOverlay* overlay) { statusOverlay_ = overlay; }
    void setConsole(Host::Console::Console* console) { console_ = console; }

    // ZD_FIRE's player, drawn by the renderer; it advances only with ZD_FIRE_PLAY
    void setHud(LyN::FIRe::Player* player, bool plays) {
        hud_ = player;
        hudPlays_ = plays;
    }

    // ZD_RENDER_THREAD: the render thread's order of the frame (docs/after-finishing/render-thread.md 4.1): the mode `inline`
    // draws at the hand-over on the caller's thread, `threaded` on the render thread. `offscreenWidth` x `offscreenHeight`
    // (not 0): no window, the frames are drawn into offscreen targets of that size (the test runs).
    void setRenderThread(Host::Render::RenderThread::Mode mode, u32 offscreenWidth = 0, u32 offscreenHeight = 0) {
        offscreenWidth_ = offscreenWidth;
        offscreenHeight_ = offscreenHeight;
        thread_ = std::make_unique<Host::Render::RenderThread>(
            mode, [this](Host::Render::FrameSubmission& submission) { drawSubmission(submission); });
        gRenderThread = thread_.get();

        // The K3D registrations the update makes take the device lock, as the exe's mutators do (0x47E6F0, 0x480640)
        LyN::K3D::SectorItems::lockHookSet(
            [] {
                if (gRenderThread) gRenderThread->lock();
            },
            [] {
                if (gRenderThread) gRenderThread->unlock();
            });
    }

    bool threadedOrderOn() const { return threadedOrder(); }

    // An offscreen run's window changes size: the next hand-over is of this size
    void setOffscreenSize(u32 width, u32 height) {
        offscreenWidth_ = width;
        offscreenHeight_ = height;
    }

    // The next hand-over also writes its frame to this PNG (the offscreen runs' shots)
    void requestPng(const std::string& path) { pngNext_ = path; }

    // The last frame's "render now" (0x6208B0): the pending submission drawn with `camera` and written to `png`, waited for
    void drawNow(const Host::Render::Camera& camera, const std::string& png) {
        if (!thread_) return;
        camera_ = camera;
        pngNext_ = png;
        if (play_.player && (feed_.kind == Feed::Kind::Play || feed_.kind == Feed::Kind::FrontEnd))
            play_.player->submitNow();
        feedRenderer(0);
        handOver();
        waitFinished();
        renderer_.finishOffscreenFrames();
    }

    bool drawsOnThread() const override { return thread_ != nullptr && !offscreenWidth_; }
#ifdef ZD_VR
    // The headset's frames are drawn at the hand-over: the render thread's order is needed (ZD_RENDER_THREAD=0 has none)
    void setHeadset(std::unique_ptr<Host::VR::Headset> headset) { headset_ = std::move(headset); }
    bool drawsWithoutWindow() const override { return headset_ != nullptr; }
#endif
    void stop() override {
        LyN::K3D::SectorItems::lockHookSet(nullptr, nullptr);
        gRenderThread = nullptr;
        thread_.reset();
#ifdef ZD_VR
        headset_.reset();
#endif
    }

    // The render thread's times since the last call (the stopwatch)
    Host::Render::RenderThread::Times renderTimes() {
        return thread_ ? thread_->takeTimes() : Host::Render::RenderThread::Times{};
    }

    void render(const Host::Platform::FrameTarget& target) override {
        renderer_.setDisplayGamma(play_.player ? play_.player->displayGamma() : 1.0f);
        publish(renderer_.encode(target, camera_));
        if (captureLeft_ > 0) captureFrame(target);
    }

    const char* status() override {
        if (playing_ && play_.player->puppetObject()) {
            const Host::Tools::PlayerSession& session = *play_.player;
            const Gear::Vec3 velocity = session.puppetDyn().speed();
            const Gear::Mat4& puppetMatrix = session.puppetMatrix();
            const Gear::Vec3 feet{puppetMatrix.at(0, 3), puppetMatrix.at(1, 3), puppetMatrix.at(2, 3)};
            const PlayerState state = session.state();

            // (the interactions' prompts are the HUD's, which FIRe draws)
            std::snprintf(
                status_, sizeof(status_),
                "%.0f fps · play · %.2f m/s · stamina %.0f%% · feet %.2f,%.2f,%.2f · pitch %.0f deg · fov %.1f deg",
                fps_, std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y), state.stamina * kPercent, feet.x,
                feet.y, feet.z, state.pitch / kDegToRad, camera_.fovY / kDegToRad);

            return status_;
        }

        if (playing_) {
            std::snprintf(status_, sizeof(status_), "%.0f fps · play · loading", fps_);
            return status_;
        }

        // The camera as --camera takes it, so a view can be reproduced exactly.
        f32 yaw = std::fmod(camera_.yaw / kDegToRad, kDegreesPerTurn);
        if (yaw < 0) yaw += kDegreesPerTurn;
        const std::string sound = sound_ ? sound_->status() : "";
        Host::Render::FrameStats stats;
        std::string sectors;  // "sector SCT_Parc (3) · sees 4 of 21"
        {
            std::lock_guard<std::mutex> lock(resultsMutex_);
            stats = stats_;
            sectors = sectors_;
        }

        std::snprintf(status_, sizeof(status_),
                      "%.0f fps · %u draws · camera %.1f,%.1f,%.1f,%.0f,%.0f · speed %.1f%s%s%s%s", fps_,
                      stats.drawCalls, camera_.position.x, camera_.position.y, camera_.position.z, yaw,
                      camera_.pitch / kDegToRad, speed_, sectors.empty() ? "" : " · ", sectors.c_str(),
                      sound.empty() ? "" : " · ", sound.c_str());

        return status_;
    }

    bool escape() override {
        if (console_ && console_->escape()) return true;  // (the developer console is open: Esc closes it)
        if (retailBoot_) {
            // SDL reserves Esc for the app handler; the PC menu reads VK_ESCAPE
            // through IO_KeyboardKeyJustPressed (0x10007D40).
            frontEscapeQueued_ = true;
            return true;
        }

        if (!playing_) return false;

        // SDL reserves Escape for the app handler; forward it to the game's
        // keyboard slot rather than changing the inspector camera mode.
        frontEscapeQueued_ = true;
        return true;
    }

    // ZD_NO_MOUSE_CAPTURE=1 leaves the cursor alone (the look then needs the mouse held down)
    bool wantsMouseCapture() override {
        // The exe hides its pointer over the window (0x45BDB0) and reads DirectInput's movement; the
        // DLL holds the system cursor at the window's centre in the frames its player controller
        // asks for it (0x10004500, while the keyboard input's +0x428 is set: not while a GamePad
        // application such as the backpack is open, nor while the world is paused). [I] The host
        // holds the mouse (SDL's relative mode) for those frames (docs/deviations.md T126, T155)
        return playing_ && play_.player && cursorHeld_ && !Gear::switchGet("ZD_NO_MOUSE_CAPTURE") &&
               !(console_ && console_->open());
    }

    // The developer console (ZD_CONSOLE) asks for the typed characters while it is open
    bool wantsTextInput() override { return console_ && console_->wantsText(); }

    // The developer console (ZD_CONSOLE) reads the frame's keys first; while it holds the keyboard the game gets an
    // input with nothing pressed (the window's focus and the pointer kept). Off, the input is the window's own.
    const Host::Platform::Input& consoleFiltered(f32 dt, const Host::Platform::Input& input) {
        if (!console_ || !console_->enabled()) return input;
        if (!console_->frame(dt, {input.vk, input.text, input.textGiven})) return input;

        consoleHeld_ = Host::Platform::Input{};
        consoleHeld_.windowActive = input.windowActive;
        consoleHeld_.pointerX = input.pointerX;
        consoleHeld_.pointerY = input.pointerY;
        return consoleHeld_;
    }

    // The view the frame renders, and whether it's the player's (the status overlay reads them)
    Host::Render::Camera& camera() { return camera_; }
    bool playing() const { return playing_; }

private:
    // What the renderer draws of the frame, handed to its pending submission: FIRe's players and the later displays of the
    // frame's kind, the run-time objects' lights (the player's torch) as the last frame left them (while flying they stay
    // where the player is), the first-person body, the view's masks, the effects, the projected textures, the render
    // parameters and the doors, the scene's particles' preparation and the clocks' step. The sync order calls it at the
    // frame's end; the render thread's order from the hand-over hook, at the start of the next frame (render-thread.md 2.1).
    void feedRenderer(f32 dt) {
        // The feed changes what the draw reads (the scene's particles, the renderer's pending submission): the draw before it
        // is over (0x480BE0)
        waitFinished();
        switch (feed_.kind) {
            case Feed::Kind::Logos:
                // 0xBC1F10 / 0x6AF890: the EXE's boot table completes before the DLL's outgame loader. Its Bink audio uses
                // the shared mixer.
                if (startup_ && startup_->frame())
                    renderer_.setEventVideoFrames({{0, 0, true, startup_->frame()}});
                else
                    renderer_.setEventVideoFrames({});
                if (startup_) renderer_.setBootImage(startup_->imageKey(), startup_->imageAlpha());
                break;
            case Feed::Kind::FrontEnd:
            case Feed::Kind::Play:
                if (feed_.frontEndFirst) {
                    renderer_.setEventVideoFrames({});
                    renderer_.setBootImage(0, 0);
                    feed_.frontEndFirst = false;
                }

                if (!hud_) renderer_.setFire(pcPlayerFire(*play_.player));
#ifdef ZD_VR
                if (headset_ && playing_ && play_.player->handState().pad != ::io::HandPad::None) {
                    padScreenSet();
                    break;
                }

                if (headset_ && playing_ && (scannerInHand() || play_.player->handState().scope)) {
                    handScreenSet(pcPlayerDisplays(*play_.player));
                    break;
                }
#endif
                renderer_.setDisplays(pcPlayerDisplays(*play_.player));
                break;
            case Feed::Kind::Fly:
                if (!hud_) renderer_.setFire({});
                renderer_.setDisplays({});
                break;
            case Feed::Kind::None:
                break;
        }

        // The run-time objects' lights (the player's torch) as the last frame left them; while
        // flying they stay where the player is
        if (play_.player && !feed_.logos) {
            Gear::perf::Scope scope(Gear::perf::kViewerSets);
            renderer_.setLightItems(play_.player->lightItems());
            renderer_.setVisualItems(pcPlayerVisuals(*play_.player));
            {
                const auto [required, excluded] = pcPlayerViewMasks();
                renderer_.setViewMasks(required, excluded);  // the level's draws' (0x47D820)
            }

            renderer_.setRuntimeParticles(play_.player->particleItems());  // the effects
            renderer_.setTrailItems(play_.player->trailItems());
            renderer_.setEffectItems(play_.player->effectItems());
            renderer_.setSpritePacks(play_.player->spritePacks());  // the rain splashes
            renderer_.setEventVideoFrames(play_.player->eventVideoFrames());
            renderer_.setTextureProjectors(play_.player->textureProjectors());  // their marks
            renderer_.setRenderParams(play_.player->renderParams());  // the settings' sources and fades
            const auto& placements = play_.player->placements();
            particles_.placeObjects(placements);

            // the object pass's preparation (0x63B9C0), before the render
            particles_.prepare(play_.player->sectorGate());
            renderer_.setObjectPlacements(placements);  // the doors and their children
        }

        {
            Gear::perf::Scope scope(Gear::perf::kSceneUpdate);
            renderer_.advance(dt);
        }

        // TIME's clamp
        {
            Gear::perf::Scope scope(Gear::perf::kParticles);
            particles_.update(std::min(dt, kLongestFrame));
        }
    }

    // The player's frame: in the render thread's order its hooks hand the last frame over after TIME's step and wait for the
    // draw before its tail (PlayerSession::frameHooksSet)
    template <class Body>
    void playerFrame(Body&& body) {
        if (threadedOrder() && !hooksSet_) {
            Host::Tools::PlayerSession::FrameHooks hooks;
            hooks.handOver = [this](f32) {
                feedRenderer(frameDt_);
                handOver();
                handedOver_ = true;
            };

            hooks.waitFinished = [this] { waitFinished(); };
            play_.player->frameHooksSet(std::move(hooks));
            hooksSet_ = true;
        }

        playerFrameRan_ = true;
        body();
    }

    // The render thread's order (not the sync one) is on
    bool threadedOrder() const { return thread_ != nullptr; }

    // 0x63BC00 + 0x480690: the frame's pending submission, with its camera and the window's size, goes to the render thread
    void handOver() {
        if (!thread_) return;
        thread_->waitFinished();
        u32 width = offscreenWidth_, height = offscreenHeight_;
        if (!offscreenWidth_) Host::Platform::surfaceSize(width, height);
        renderer_.setDisplayGamma(play_.player ? play_.player->displayGamma() : 1.0f);
        Host::Render::FrameSubmission submission = renderer_.takeSubmission(camera_, width, height);
#ifdef ZD_VR
        // The retail boot stays the front end's frame in play too; its menu has a view once the outgame gave it a camera
        const LyN::Camera::View* view = LyN::Camera::view(u32(LyN::Camera::windowView()));
        const bool viewed = feed_.kind == Feed::Kind::FrontEnd ? playing_ || (view && view->hasCamera)
                                                               : playing_ && feed_.kind == Feed::Kind::Play;
        // A video on the whole window has no 3D view; one on a surface of the level (a monitor) is part of it
        const auto wholeWindow = [](const auto& video) { return video.fullScreen && video.display == 0; };
        headsetScene_ = viewed && std::ranges::none_of(play_.player->eventVideoFrames(), wholeWindow);
        if (headset_) headsetHeading_ = headset_->heading();
#endif
        submission.capturePath = std::move(pngNext_);
        pngNext_.clear();
        if (captureLeft_ > 0) captureRequest(submission);
        thread_->handOver(std::move(submission));
    }

    // 0x480BE0: the wait for the draw, and what it made (the frame's draw calls, the sectors' text)
    void waitFinished() {
        if (!thread_) return;
        thread_->waitFinished();
    }

    // The render thread's draw: the window's frame (the drawable, the pass, present) or an offscreen one
    void drawSubmission(Host::Render::FrameSubmission& submission) {
        if (offscreenWidth_) {
            renderer_.drawOffscreen(submission);
            publish(Host::Render::FrameStats{});
            return;
        }

        Host::Render::FrameStats stats;
#ifdef ZD_VR
        if (headset_ && headset_->draw(renderer_, submission, headsetScene_, headsetHeading_, stats)) {
            publish(stats);
            return;
        }
#endif
        const bool drawn = Host::Platform::drawFrame(
            submission.width, submission.height,
            [&](const Host::Platform::FrameTarget& target) { stats = renderer_.draw(submission, target); },
            renderer_.outputRead(submission));
        if (drawn) publish(stats);
    }

    // What the draw reports: its draw calls and the camera's sectors, read by status()
    void publish(const Host::Render::FrameStats& stats) {
        std::lock_guard<std::mutex> lock(resultsMutex_);
        stats_ = stats;
        sectors_ = renderer_.sectorStatus();
    }


    // What the frame's kind asks the renderer to draw (feedRenderer), set by update()'s branches
    struct Feed {
        enum class Kind { None, Logos, FrontEnd, Play, Fly };
        Kind kind = Kind::None;
        bool logos = false;  // the boot's logos were running at the frame's start
        bool frontEndFirst =
            false;  // the front end's first frame: the renderer's video frames and boot image start empty
    } feed_;

    f32 frameDt_ = 0;  // the window frame's own dt (the player's is the game's: gameDt)
    bool handedOver_ = false;  // the frame's hand-over hook ran
    bool playerFrameRan_ = false;  // the frame ran the player's frame (the first frame hands nothing over)
    bool hooksSet_ = false;
    u32 offscreenWidth_ = 0, offscreenHeight_ = 0;  // no window: the offscreen size of the draws
    std::string pngNext_;  // the next hand-over's PNG
    std::mutex resultsMutex_;  // stats_ and sectors_ (written by the draw)
    std::string sectors_;
#ifdef ZD_VR
    std::unique_ptr<Host::VR::Headset> headset_;  // ZD_VR
    bool headsetScene_ = false;  // the frame handed over has a 3D view to show in it
    Host::VR::ViewHeading headsetHeading_;  // and its heading

    static constexpr u32 kGamePadPlayer = 4;  // FIRe's: HUD.feu

    bool scannerInHand() const { return playing_ && play_.player->handState().use == ::io::HandUse::Scanning; }

    // The camera's view of the scanner or the scope in the hand on its own screen, and with it the scanner's movie (FIRe's
    // player 4, the GamePad's)
    void handScreenSet(std::vector<Host::Render::Renderer::Display> displays) {
        std::vector<LyN::FIRe::Player*> window = pcPlayerFire(*play_.player);
        const auto movie = std::find(window.begin(), window.end(), play_.player->firePlayer(kGamePadPlayer));
        const ::io::HandScreen& shown = play_.player->handScreen();
        const Gear::Mat4& view = shown.view;
        Host::Render::Renderer::Display screen;
        screen.scene = true;
        screen.handScreen = {shown.screen, shown.width, shown.height};
        screen.camera.position = {view.m[12], view.m[13], view.m[14]};
        screen.camera.look = {view.m[4], view.m[5], view.m[6]};
        screen.camera.up = {view.m[8], view.m[9], view.m[10]};
        screen.camera.fovY = shown.fovY;
        screen.camera.aspect = shown.width / shown.height;
        screen.handScreen->round = !scannerInHand();
        if (scannerInHand() && movie != window.end()) {
            screen.fire = {*movie};
            screen.handScreen->clipPlayer = *movie;
            screen.handScreen->clip = "mc_scanner";
        }

        displays.push_back(std::move(screen));
        if (!hud_) renderer_.setFire(std::move(window));
        renderer_.setDisplays(std::move(displays));
    }

    // The minimap off the window's 2D layers while the player has the pad: on its screen when it is in the hand, and the
    // health bar with it
    void padScreenSet() {
        constexpr u32 kMinimapView = 1;
        constexpr f32 kMovieAspect = 854.0f / 480.0f;
        std::vector<Host::Render::Renderer::Display> displays = pcPlayerDisplays(*play_.player);
        Host::Render::Renderer::Display screen;
        const auto minimap = std::ranges::find_if(displays, [](const Host::Render::Renderer::Display& display) {
            return display.strViewport == kMinimapView && display.scene;
        });
        const ::io::HandState& state = play_.player->handState();
        if (state.padMenu) {
            // The backpack and the other applications: every entry over the window's own is the GamePad's
            for (Host::Render::Renderer::Display& display : displays) {
                std::vector<LyN::FIRe::Player*> movies = std::move(screen.fire);
                movies.insert(movies.end(), display.fire.begin(), display.fire.end());
                if (display.scene) screen = display;
                screen.fire = std::move(movies);
            }

            displays.clear();
        } else if (minimap != displays.end()) {
            screen = std::move(*minimap);
            displays.erase(minimap);
        }

        if (!state.padMenu) std::ranges::copy(std::array{0.0f, 0.0f, 1.0f, 1.0f}, screen.rect);
        if (state.scope) {
            handScreenSet(std::move(displays));
            return;
        }

        std::vector<LyN::FIRe::Player*> window = pcPlayerFire(*play_.player);
        if (state.pad == ::io::HandPad::Held) {
            const ::io::HandScreen& shown = play_.player->handScreen();
            screen.handScreen = {shown.screen, shown.width, shown.height};
            screen.handScreen->map = true;
            screen.handScreen->slide = shown.slide;
            screen.handScreen->tab = shown.tab;
            screen.handScreen->tabBack = shown.tabBack;
            screen.handScreen->tabPlayer = play_.player->firePlayer(kGamePadPlayer);
            if (!screen.handScreen->tabPlayer) screen.handScreen->tab.reset();
            screen.handScreen->menu = state.padMenu;
            if (!state.padMenu) screen.camera.aspect = kMovieAspect;
            const auto hud = std::find(window.begin(), window.end(), play_.player->firePlayer(kGamePadPlayer));
            if (!state.padMenu && hud != window.end()) {
                screen.fire.push_back(*hud);
                screen.handScreen->clipPlayer = *hud;
                screen.handScreen->clip = "mc_healthBar";
            }

            displays.push_back(std::move(screen));
        }

        if (!hud_) renderer_.setFire(std::move(window));
        renderer_.setDisplays(std::move(displays));
    }

    // The headset's controllers and the head's aim into the frame's input, from where the game looks now
    void headsetSteer(LyN::Input::Input& input, f32 dt) {
        Host::VR::GameLook look;
        look.cameraYaw = camera_.yaw;
        look.cameraPitch = camera_.pitch;
        look.menu = true;  // the front end's

        // The controller's states that turn the player themselves (docs/player.md, The controller)
        constexpr i32 kLeafLadder = 7, kLeafLocked = 8, kLeafForcedMove = 9;
        look.player = playing_ && play_.player->puppetObject() != nullptr;
        if (look.player) {
            const Gear::Mat4& body = play_.player->puppetMatrix();
            look.yaw = std::atan2(body.at(1, 1), body.at(0, 1));
            const auto state = play_.player->state();
            look.pitch = state.pitch;
            look.hands = play_.player->handState();
            // On the pad in the hand it is no menu of the window's
            look.menu =
                !cursorHeld_ && !look.hands.padMenu;  // the gamecode centres the cursor in play and frees it for a menu
            look.cinematic = state.cinematicLocksInputs || state.thirdPerson;
            look.looks = !look.menu && !look.cinematic && !look.hands.padMenu && state.behaviour != kLeafLadder &&
                         state.behaviour != kLeafLocked && state.behaviour != kLeafForcedMove;
        }

        headset_->steer(input, look, dt);
    }
#endif
    std::unique_ptr<Host::Render::RenderThread>
        thread_;  // the render thread's order of the frame, null: the sync order

    std::unique_ptr<LyN::BootEnvironment::BootSequence> startup_;
    bool retailBoot_ = false;
    bool frontEndStarted_ = false;
    bool frontEndFrameSeen_ = false;
    bool syncLoading_ = false;
    bool frontEscapeQueued_ = false;
    bool cursorHeld_ = false;  // the gamecode put the cursor at the window's centre in the last frame
    Host::App::MouseLog mouseLog_;  // ZD_MOUSE_LOG: the touch's state, and a line when it looks stuck
    u32 mouseLogFrame_ = 0;
    bool flyKeyHeld_ = false;
    LyN::FIRe::Player* hud_ = nullptr;
    bool hudPlays_ = false;
    Host::Overlay::StatusOverlay* statusOverlay_ = nullptr;
    Host::Console::Console* console_ = nullptr;  // ZD_CONSOLE
    Host::Platform::Input consoleHeld_;  // the input the game gets while the console holds the keyboard

    void flyFromPlayer() {
        playing_ = false;
        camera_.look = camera_.up = {};
        camera_.fovY = freeFovY_;
    }

    void updateFreeFly(f32 dt, const Host::Platform::Input& platformInput) {
        if (platformInput.mouseDown) {
            camera_.yaw -= platformInput.mouseDX * kMouseLookRadiansPerPixel;
            camera_.pitch -= platformInput.mouseDY * kMouseLookRadiansPerPixel;
            camera_.pitch = std::fmax(-kPitchLimit, std::fmin(kPitchLimit, camera_.pitch));
        }

        if (platformInput.scroll != 0)
            speed_ = std::fmax(kSpeedMinimum,
                               std::fmin(kSpeedMaximum, speed_ * std::pow(kSpeedPerWheelNotch, platformInput.scroll)));
        f32 step = speed_ * dt * (platformInput.shift ? kShiftSpeedFactor : 1.0f);
        Gear::Vec3 move;
        if (platformInput.key('w')) move += camera_.forward();
        if (platformInput.key('s')) move += camera_.forward() * -1.0f;
        if (platformInput.key('d')) move += camera_.right();
        if (platformInput.key('a')) move += camera_.right() * -1.0f;
        if (platformInput.key('e')) move += Gear::Vec3{0, 0, 1};
        if (platformInput.key('q')) move += Gear::Vec3{0, 0, -1};
        if (Gear::length(move) > 0) camera_.position += Gear::normalize(move) * step;
    }

    void startPlay() {
        if (!play_.player) {
            LOG_ERROR("play: the gamecode library isn't loaded");
            return;
        }

        play_.player->setPadRumbleOutput(Host::Platform::rumble);
        if (!syncLoading_) play_.player->enableAsyncLoading();

        // The first time: the session (the level's start, or the camera); after that, Enter drops the
        // player where the free camera is (to get past closed doors until they open; Esc then Enter
        // without moving puts it back where it was)
        const bool firstStart = !play_.player->sessionStarted();
        if (firstStart) {
            if (!startSession(play_, camera_)) return;
        } else if (play_.player->puppetObject()) {
            placePlayerAtCamera(*play_.player, camera_);
        }

        playing_ = true;
        firstPlayFrame_ = true;
        if (play_.player->puppetObject()) camera_ = playerCamera(*play_.player);

        // The session has finished its initial load, but the renderer otherwise decodes the
        // run-time visuals' meshes and materials on the first presented frame (hundreds of ms).
        // Collect once here to populate only the renderer caches; encode collects again after
        // the first update with that frame's current transforms, SH and animations.
        if (firstStart) {
            const DeviceLock lock;
            renderer_.setVisualItems(pcPlayerVisuals(*play_.player));
            renderer_.prepareVisualItems();
        }
    }

    Play& play_;
    bool playing_ = false;
    bool firstPlayFrame_ = false;
    bool enterHeld_ = false;
    f32 freeFovY_;

    // The capture key: the next kCaptureFrames frames as displayed (live_NNN.png) and, per frame,
    // the camera at full precision with the frame's dt and the clock after it (cameras.txt, which
    // --replay reads).
    static constexpr u32 kCaptureFrames = 30;
    static constexpr size_t kStampSize = 32;  // "%Y%m%d-%H%M%S" and its end
    static constexpr size_t kFrameNameSize = 64;  // "/live_NNN.png"
    static constexpr size_t kFrameLineSize = 256;  // one line of cameras.txt

    void startCapture() {
        char stamp[kStampSize];
        const std::time_t now = std::time(nullptr);
        std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", std::localtime(&now));
        captureDir_ = std::filesystem::absolute(std::filesystem::path("out/capture") / stamp).string();
        std::error_code ec;
        std::filesystem::create_directories(captureDir_, ec);
        captureLog_.open(captureDir_ + "/cameras.txt");
        if (ec || !captureLog_) {
            LOG_ERROR("capture: can't write to %s", captureDir_.c_str());
            return;
        }

        captureLeft_ = kCaptureFrames;
        LOG_INFO("capture: %u frames to %s", kCaptureFrames, captureDir_.c_str());
    }

    // The render thread's order: the capture's frame as a request of the submission (the draw copies its output into the file)
    void captureRequest(Host::Render::FrameSubmission& submission) {
        const u32 i = kCaptureFrames - captureLeft_;
        char path[kFrameNameSize];
        std::snprintf(path, sizeof(path), "/live_%03u.png", i);
        submission.capturePath = captureDir_ + path;
        captureLine(submission.width, submission.height);
    }

    // The frame's line of cameras.txt (the first also has the size's header) and the count down
    void captureLine(u32 width, u32 height) {
        const u32 i = kCaptureFrames - captureLeft_;
        char line[kFrameLineSize];
        if (i == 0) {
            std::snprintf(line, sizeof(line), "# size %ux%u fov %.9g\n", width, height, camera_.fovY / kDegToRad);
            captureLog_ << line;
        }

        std::snprintf(line, sizeof(line), "%.9g,%.9g,%.9g,%.9g,%.9g %.9g %.9g\n", camera_.position.x,
                      camera_.position.y, camera_.position.z, camera_.yaw / kDegToRad, camera_.pitch / kDegToRad, dt_,
                      clock_);
        captureLog_ << line;
        if (--captureLeft_ == 0) {
            captureLog_.close();
            LOG_INFO("capture: done (%s)", captureDir_.c_str());
        }
    }

    void captureFrame(const Host::Platform::FrameTarget& target) {
        const u32 i = kCaptureFrames - captureLeft_;
        char path[kFrameNameSize];
        std::snprintf(path, sizeof(path), "/live_%03u.png", i);
        renderer_.captureOutput(target, captureDir_ + path);
        char line[kFrameLineSize];
        if (i == 0) {
            std::snprintf(line, sizeof(line), "# size %ux%u fov %.9g\n", target.width, target.height,
                          camera_.fovY / kDegToRad);
            captureLog_ << line;
        }

        std::snprintf(line, sizeof(line), "%.9g,%.9g,%.9g,%.9g,%.9g %.9g %.9g\n", camera_.position.x,
                      camera_.position.y, camera_.position.z, camera_.yaw / kDegToRad, camera_.pitch / kDegToRad, dt_,
                      clock_);
        captureLog_ << line;
        if (--captureLeft_ == 0) {
            captureLog_.close();
            LOG_INFO("capture: done (%s)", captureDir_.c_str());
        }
    }

    f32 captureAt_ = Gear::switchGet("ZD_CAPTURE") ? f32(std::atof(Gear::switchGet("ZD_CAPTURE"))) : -1.0f;
    f32 runTime_ = 0;
    u32 captureLeft_ = 0;
    bool captureHeld_ = false;
    std::string captureDir_;
    std::ofstream captureLog_;
    f32 dt_ = 0;
    f32 clock_ = 0;

    f32 spawnZ_ = 0;
    const void* spawnActor_ = nullptr;  // the actor spawnZ_ was taken for
    bool fallWarned_ = false;

    Host::Render::Renderer& renderer_;
    LyN::Particles::ParticleWorld& particles_;
    Host::Render::Camera camera_;
    Host::Render::FrameStats stats_;

    // The sound world heard: the owner's, read each time, as an area change replaces it (the level state's commit
    // can come inside the constructor's startPlay, before the owner has the viewer to tell)
    const std::unique_ptr<LyN::Sound::SoundWorld>& sound_;
    bool soundUpdated_ = false;  // SLib has had its first update
    f32 speed_ = kInitialSpeed;
    f32 fps_ = 0;
    char status_[kStatusSize] = {};
};

// ZD_RENDER_THREAD: unset takes the mode of the run: the window (the plain boot, a level's inspection window) draws on the render
// thread, as the exe does; `--front-end-play` (offscreen) takes the sync order, as every headless run and regress case does.
// `0` is the sync order (the draw at the frame's end: a frame less of input latency, no overlap), `inline` the exe's order with
// the render thread on, on one thread (the oracle), `1` the render thread (docs/after-finishing/render-thread.md 4.1, 10.4).
// `offscreen`: a --front-end-play run.
std::optional<Host::Render::RenderThread::Mode> renderThreadModeOf(bool offscreen) {
    const char* text = Gear::switchGet("ZD_RENDER_THREAD");
    if (!text || !*text) {
        if (offscreen) return std::nullopt;

        return Host::Render::RenderThread::Mode::Threaded;
    }

    if (std::strcmp(text, "inline") == 0) return Host::Render::RenderThread::Mode::Inline;
    if (std::strcmp(text, "1") == 0) return Host::Render::RenderThread::Mode::Threaded;
    if (std::strcmp(text, "0") != 0) LOG_WARN("ZD_RENDER_THREAD=%s: 0, inline or 1; the sync order is used", text);

    return std::nullopt;
}

}  // namespace

// The window's main: the options, the level's load, the offscreen modes and the window's run, in that order.
//   options        the command line into the locals below (every --play-* switch has its own, with its option's
//                  comment); the data folder, the world keys, --replay's frames
//   --list-wogs    prints the level states and returns
//   --boot-time    renders the BootSequence at a time and returns
//   the load       the worlds (--wog, --map, world keys), the scene, the renderer, the particles, the collision, the
//                  navigation debug display, the ZD_FIRE movie, the camera, the play state and its player
//   --screenshot   --front-end-screen, --play (also --play-shots, --play-history), --replay, --path, or one frame
//   the sound      the level's ambience and the audio output
//   --front-end-play   the window's frames offscreen, with the script's input, and what it prints
//   the window     Platform::run
// It stays one function (about 1,500 lines): the steps share some seventy locals (the options, the library, the
// renderer, the scene, the player and the lambdas that capture them), and cutting even the self-contained --list-wogs
// step out into a function changes the compiled code (the lambdas are numbered again and the frame is laid out
// anew: some 19,000 assembly lines differ), so every step is marked by a comment instead.
int viewerMain(int argc, char** argv, const char* windowTitle) {
    // The benchmark runs' memory attribution (Host/App/Bench.h): the large blocks that stay, by call stack
    if (Gear::switchGet("ZD_BENCH_LARGE")) Host::App::Bench::startLargeTracking();
    Host::Overlay::StatusOverlay statusOverlay;  // ZD_OVERLAY: text over the frame, off without it
    Host::DebugFeatures::DebugFeatures debugFeatures;  // ZD_DEBUG: prints which features are on
    Host::Console::Console console;  // ZD_CONSOLE: the developer console, off without it

    // The plain boot (no options, as the Finder launches the app): the only run that may ask for
    // the Data folder with a picker (App/DataFolder.h)
    const bool plainBoot = argc == 1;
    std::string dataArg;  // --data
    std::string dataDir;
    std::string worLog;
    bool worLogProvided = false;
    std::string mapPart, wogArg, screenshot, cameraArg, pathArg, replayArg, strTest;
    std::string frontEndScreen;  // --front-end-screen start|main|slots|options|controller with --screenshot

    // --front-end-play <script> with --screenshot: the live window's retail boot (the Viewer's own
    // update) offscreen, with a scripted input (Tools/Play/InputScript.h) one step a frame from the boot
    // (past the logos), the view rendered at the end; --front-end-play-shots N every Nth frame too
    std::string frontEndPlay;
    u32 frontEndPlayShots = 0;
    f32 frontEndPlayDt = kFrameStep;  // --front-end-play-dt: the frames' time (the live loop's varies)
    bool frontEndPlayLogos = false;  // --front-end-play-logos: the BootSequence first, as the window's
    bool frontEndPlayStalls = false;  // --front-end-play-stalls: the frames whose update took over 250 ms

    // --bench N (with --front-end-play): the benchmark run (tools/perf_bench.py): every frame also encoded and
    // committed offscreen like the window's, the first N not measured, then CPU, memory, draws and allocations
    // printed as ZD_BENCH lines (docs/performance_report.md)
    i32 benchWarmup = -1;
    bool benchAllocSites = false;  // --bench-alloc-sites: the main thread's allocations grouped by call stack
    bool frontEndPlayAsync = false;  // --front-end-play-async: the live window's worker loads (timing varies)
    bool frontEndPlaySounds = false;  // --front-end-play-sounds: the sounds the gamecode starts
    std::vector<LyN::Sound::System::InstanceId> frontEndPlayUnnamed;  // those whose start has not come yet
    bool frontEndPlayFire = false;  // --front-end-play-fire: the FIRe events the gamecode sends

    // --front-end-play-wall-dt: each frame's time from the wall clock, as the window's
    bool frontEndPlayWallDt = false;

    // --front-end-play-flow: the sequences and the missions (headless --seq, --missions)
    bool frontEndPlayFlow = false;
    bool frontEndPlayPuppet = false;  // --front-end-play-puppet: the player's puppet's kind and views as they change
    bool frontEndPlayLive = false;  // --front-end-play-live-sounds: the sound instances alive at each state change

    // --front-end-play-until <text>: after the script, its last step's input again until a line the run
    // prints (a state, a level, the videos) contains the text, at most --front-end-play-until-frames
    // more: a check of the worker's loads waits for them, not for a frame count the wall clock decides
    std::string frontEndPlayUntil;
    u32 frontEndPlayUntilFrames = kDefaultUntilFrames;
    Gear::Vec3 frontEndPointer{0.5f, 0.5f, 0};  // normalized pointer for the menu capture fixture
    bool allSlots = false;
    bool listWogs = false;
    std::string listFilter;
    u32 frames = 1;
    f32 startTime = -1;  // --time: seconds of game time to run before the screenshot
    f32 bootTime = -1;  // --boot-time: inspect the EXE BootSequence at a fixed time
    f32 fovDeg = 0;  // --fov: the vertical field of view (default Camera::fovY)
    u32 width = kDefaultWidth;
    u32 height = kDefaultHeight;
    bool sizeGiven = false;  // --size: the window's size was asked for
    u32 captureDisplay = 0;  // --display: PC composite 0, or the raw GamePad 1/2
    std::vector<u32> worlds;
    bool play = false;  // --play: start as the player
    std::string playInput;  // --play-input (or ZD_PLAY_INPUT): a scripted input for --screenshot
    u32 playShots = 0;  // --play-shots N: with --screenshot, every Nth frame of the script
    u32 playHistory =
        0;  // --play-history K: the last K frames of the script are rendered (the first K-1 thrown away), the

    // last one the screenshot: the effects that keep the frames before (the remanence) have them
    std::string playStart;  // --play-start x,y,z,yawDeg: the player's feet and sight (the headless mode's --start)
    struct PlayTeleport {
        f32 time, x, y, z, yaw;
        bool camera = false;
    };

    struct PlayLoad {
        f32 time;
        std::string state;
    };

    // --play-load T,state: a level state loaded at T s (the loops of the memory checks)
    std::vector<PlayLoad> playLoads;

    // --front-end-play-area-change FRAME,STATE,MAP: the headless mode's --area-change in the window's frames: the
    // snapshot and the game flow's level change an airlock or the macro map makes (testAreaChange), at that frame
    // of the script; --front-end-play-bed FRAME,OBJECT: a bed's use (--bed-use), the save it makes included
    struct PlayAreaChange {
        u32 frame;
        std::string state;
        i32 map;
    };

    struct PlayBed {
        u32 frame;
        std::string object;
    };

    std::vector<PlayAreaChange> playAreaChanges;

    // --front-end-play-resize FRAME,WxH: the offscreen window's size changes at that frame of the script (the render thread's
    // order only: the frames are drawn at the new size from the next hand-over; a window's resize between a frame's hand-over and
    // its draw is what the live window's does)
    struct PlayResize {
        u32 frame;
        u32 width, height;
    };

    std::vector<PlayResize> playResizes;
    std::vector<PlayBed> playBeds;
    std::vector<PlayTeleport> playTeleports;  // --play-teleport T,x,y,z,yawDeg (the headless mode's --teleport)
    std::string playGive;  // --play-give weapon (the headless mode's --give)
    std::vector<std::pair<i32, i32>> playGiveItems;  // --play-give-item type,count (the headless mode's --give-item)
    i32 playDrcLevel = -1;  // --play-drc-level N (the headless mode's --drc-level)
    std::vector<i32> playShortcuts;  // --play-shortcut ID (the headless mode's --shortcut)
    std::vector<std::array<i32, 3>> playMissions;  // --play-mission ACTION,M,O (headless --mission)
    i32 playWeather = -1;  // --play-weather 0|1|2: weather script call at play start
    std::string playProfile;  // --play-profile rebirth|new (the headless mode's --profile)
    std::optional<u32> playContinue;  // --play-continue slot
    bool playTorchFull = false;  // --play-torch-full: test fixture for torch captures
    bool playOpening = false;  // --play-opening: keep the M01 opening with a --play-start
    bool playGenerator = false;  // --play-generator: a direct start past M01's generator
    bool playSubtitles = false;  // --play-subtitles: the subtitles option on (the headless mode's --subtitles)
    std::string playOmniscient;  // --play-omniscient NAME (the headless mode's --omniscient)

    std::string playCameraArg;  // --play-camera x,y,z,yawDeg,pitchDeg: the play's end from a free camera
    std::vector<std::string> playZpaf;  // --play-zpaf (the headless mode's --zpaf; any number)
    std::vector<std::string> playZplace;  // --play-zplace (the headless mode's --zplace)
    std::vector<std::string> playZevolved;  // --play-zevolved (the headless mode's --zevolved)
    std::vector<std::string> playZapply;  // --play-zapply (the headless mode's --zapply)
    std::vector<std::string> playObjApply;
    std::vector<std::string> playLights;  // --play-light
    std::vector<std::string> playMatAnim;  // --play-matanim (the headless mode's --matanim; any number)
    std::vector<std::string> playEvents;
    std::vector<std::string> playActivators;
    u32 pafType = 0;  // --play-paf type,damage,period (the headless mode's --paf)
    f32 pafDamage = 0;
    f32 pafPeriod = 0;
    i32 pafF2C = 0;  // --play-paf's optional 4th: the paf's +0x2C (the vomit screen)
    f32 pafFrom = NAN;  // --play-paf's optional 5th: where it comes from, degrees (0 front, 90 right, 180 behind)
    u32 pafCount = 0;  // --play-paf-count N (the headless mode's --paf-count; 0: unlimited)

    // --local-second N (the headless mode's); without it, the clock's second in play, as the game reads it
    // (the characters manager's reseed, 0x102BD840), and 0 offscreen (--screenshot, --replay), so a
    // render is reproducible
    i32 localSecond = 0;
    bool localSecondGiven = false;

    // The options: the command line into the locals above
    for (int i = 1; i < argc; i++) {
        std::string option = argv[i];
        auto nextValue = [&]() -> std::string {
            if (i + 1 >= argc) {
                LOG_ERROR("%s needs a value", option.c_str());
                std::exit(kExitUsage);
            }
            return argv[++i];
        };
        if (option == "--data")
            dataArg = nextValue();
        else if (option == "--worlog") {
            worLog = nextValue();
            worLogProvided = true;
        } else if (option == "--map")
            mapPart = nextValue();
        else if (option == "--wog")
            wogArg = nextValue();
        else if (option == "--all-slots")
            allSlots = true;  // the state's later slots too (docs/levels.md, Streaming)
        else if (option == "--list-wogs") {  // optional filter text
            listWogs = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') listFilter = argv[++i];
        } else if (option == "--screenshot")
            screenshot = nextValue();
        else if (option == "--front-end-screen")
            frontEndScreen = nextValue();
        else if (option == "--front-end-play")
            frontEndPlay = nextValue();
        else if (option == "--front-end-play-shots")
            frontEndPlayShots = u32(std::max(1, std::atoi(nextValue().c_str())));
        else if (option == "--front-end-play-dt")
            frontEndPlayDt = std::max(kShortestFrontEndFrame, f32(std::atof(nextValue().c_str())));
        else if (option == "--front-end-play-logos")
            frontEndPlayLogos = true;
        else if (option == "--front-end-play-stalls")
            frontEndPlayStalls = true;
        else if (option == "--bench")
            benchWarmup = std::max(0, std::atoi(nextValue().c_str()));
        else if (option == "--bench-alloc-sites")
            benchAllocSites = true;
        else if (option == "--front-end-play-async")
            frontEndPlayAsync = true;
        else if (option == "--front-end-play-sounds")
            frontEndPlaySounds = true;
        else if (option == "--front-end-play-fire")
            frontEndPlayFire = true;
        else if (option == "--front-end-play-wall-dt")
            frontEndPlayWallDt = true;
        else if (option == "--front-end-play-flow")
            frontEndPlayFlow = true;
        else if (option == "--front-end-play-puppet")
            frontEndPlayPuppet = true;
        else if (option == "--front-end-play-live-sounds")
            frontEndPlayLive = true;
        else if (option == "--front-end-play-until")
            frontEndPlayUntil = nextValue();
        else if (option == "--front-end-play-until-frames")
            frontEndPlayUntilFrames = u32(std::max(0, std::atoi(nextValue().c_str())));
        else if (option == "--front-end-pointer") {
            if (std::sscanf(nextValue().c_str(), "%f,%f", &frontEndPointer.x, &frontEndPointer.y) != 2 ||
                !(frontEndPointer.x >= 0 && frontEndPointer.x <= 1 && frontEndPointer.y >= 0 &&
                  frontEndPointer.y <= 1)) {
                LOG_ERROR("--front-end-pointer needs normalized x,y in [0,1]");
                return kExitUsage;
            }
        } else if (option == "--str-test")
            strTest = nextValue();  // renderer fixture: text through FONTS.mat/FOD
        else if (option == "--display") {
            const std::string displayText = nextValue();
            if (displayText != "0" && displayText != "1" && displayText != "2") {
                LOG_ERROR("--display wants 0, 1 or 2");
                return kExitUsage;
            }

            captureDisplay = u32(displayText[0] - '0');
        } else if (option == "--camera")
            cameraArg = nextValue();
        else if (option == "--path")
            pathArg = nextValue();  // "x,y,z,yaw,pitch;x,y,z,yaw,pitch": a camera move over --frames
        else if (option == "--replay")
            replayArg = nextValue();  // a capture's cameras.txt (the P key)
        else if (option == "--fov")
            fovDeg = f32(std::atof(nextValue().c_str()));  // vertical, to match a capture
        else if (option == "--frames")
            frames = u32(std::max(1, std::atoi(nextValue().c_str())));
        else if (option == "--time")
            startTime = f32(std::atof(nextValue().c_str()));
        else if (option == "--boot-time")
            bootTime = f32(std::atof(nextValue().c_str()));
        else if (option == "--size") {
            std::sscanf(nextValue().c_str(), "%ux%u", &width, &height);
            sizeGiven = true;
        } else if (option == "--play")
            play = true;
        else if (option == "--play-input")
            playInput = nextValue();
        else if (option == "--play-shots")
            playShots = u32(std::max(1, std::atoi(nextValue().c_str())));
        else if (option == "--play-history")
            playHistory = u32(std::max(1, std::atoi(nextValue().c_str())));
        else if (option == "--play-start")
            playStart = nextValue();
        else if (option == "--play-teleport" || option == "--play-fly-to") {
            PlayTeleport teleport{};
            if (std::sscanf(nextValue().c_str(), "%f,%f,%f,%f,%f", &teleport.time, &teleport.x, &teleport.y,
                            &teleport.z, &teleport.yaw) != kTeleportFieldCount) {
                LOG_ERROR("--play-teleport needs T,x,y,z,yawDeg");
                return kExitUsage;
            }

            teleport.camera = option == "--play-fly-to";
            playTeleports.push_back(teleport);
        } else if (option == "--play-load") {
            PlayLoad load{};
            const std::string loadText = nextValue();
            const size_t comma = loadText.find(',');

            if (comma == std::string::npos) {
                LOG_ERROR("--play-load needs T,level state");
                return kExitUsage;
            }

            load.time = std::strtof(loadText.c_str(), nullptr);
            load.state = loadText.substr(comma + 1);
            playLoads.push_back(load);
        } else if (option == "--front-end-play-area-change") {
            PlayAreaChange areaChange{};
            const std::string changeText = nextValue();
            const size_t first = changeText.find(',');
            const size_t second = changeText.rfind(',');

            if (first == std::string::npos || second == first) {
                LOG_ERROR("--front-end-play-area-change needs FRAME,STATE,MAP");
                return kExitUsage;
            }

            areaChange.frame = u32(std::strtoul(changeText.c_str(), nullptr, 10));
            areaChange.state = changeText.substr(first + 1, second - first - 1);
            areaChange.map = i32(std::strtol(changeText.c_str() + second + 1, nullptr, 10));
            playAreaChanges.push_back(areaChange);
        } else if (option == "--front-end-play-resize") {
            PlayResize resize{};
            const std::string resizeText = nextValue();
            unsigned frameNumber = 0, newWidth = 0, newHeight = 0;
            if (std::sscanf(resizeText.c_str(), "%u,%ux%u", &frameNumber, &newWidth, &newHeight) != 3 || !newWidth ||
                !newHeight) {
                LOG_ERROR("--front-end-play-resize needs FRAME,WxH");
                return kExitUsage;
            }

            resize.frame = frameNumber;
            resize.width = newWidth;
            resize.height = newHeight;
            playResizes.push_back(resize);
        } else if (option == "--front-end-play-bed") {
            PlayBed bed{};
            const std::string bedText = nextValue();
            const size_t comma = bedText.find(',');

            if (comma == std::string::npos) {
                LOG_ERROR("--front-end-play-bed needs FRAME,OBJECT");
                return kExitUsage;
            }

            bed.frame = u32(std::strtoul(bedText.c_str(), nullptr, 10));
            bed.object = bedText.substr(comma + 1);
            playBeds.push_back(bed);
        } else if (option == "--play-give")
            playGive = nextValue();
        else if (option == "--play-weather") {
            playWeather = std::atoi(nextValue().c_str());
            if (playWeather < 0 || playWeather > 2) LOG_ERROR("--play-weather needs 0, 1 or 2");
        } else if (option == "--play-give-item") {
            i32 type = 0, count = 1;
            if (std::sscanf(nextValue().c_str(), "%d,%d", &type, &count) < 1)
                LOG_ERROR("--play-give-item needs type,count");
            playGiveItems.emplace_back(type, count);
        } else if (option == "--play-drc-level")
            playDrcLevel = std::atoi(nextValue().c_str());
        else if (option == "--play-shortcut")
            playShortcuts.push_back(std::atoi(nextValue().c_str()));
        else if (option == "--play-mission") {
            static const char* const kActions[] = {"activate", "validate", "silence", "osilence", "reset"};
            char action[16] = {};
            std::array<i32, 3> mission{-1, 0, 0};

            if (std::sscanf(nextValue().c_str(), "%15[a-z],%d,%d", action, &mission[1], &mission[2]) ==
                kMissionFieldCount)
                for (i32 k = 0; k < kMissionActionCount; k++)
                    if (std::string(action) == kActions[k]) mission[0] = k;
            if (mission[0] < 0)
                LOG_ERROR("--play-mission needs ACTION,M,O (activate, validate, silence, osilence or reset)");
            else
                playMissions.push_back(mission);
        } else if (option == "--play-profile")
            playProfile = nextValue();
        else if (option == "--play-continue")
            playContinue = u32(std::max(0, std::atoi(nextValue().c_str())));
        else if (option == "--play-torch-full")
            playTorchFull = true;
        else if (option == "--play-opening")
            playOpening = true;
        else if (option == "--play-generator")
            playGenerator = true;
        else if (option == "--play-subtitles")
            playSubtitles = true;
        else if (option == "--play-omniscient")
            playOmniscient = nextValue();
        else if (option == "--play-camera")
            playCameraArg = nextValue();
        else if (option == "--play-zpaf")
            playZpaf.push_back(nextValue());
        else if (option == "--play-zplace")
            playZplace.push_back(nextValue());
        else if (option == "--play-zevolved")
            playZevolved.push_back(nextValue());
        else if (option == "--play-zapply")
            playZapply.push_back(nextValue());
        else if (option == "--play-obj-apply")
            playObjApply.push_back(nextValue());
        else if (option == "--play-light")
            playLights.push_back(nextValue());
        else if (option == "--play-event")
            playEvents.push_back(nextValue());
        else if (option == "--play-activator")
            playActivators.push_back(nextValue());
        else if (option == "--play-matanim")
            playMatAnim.push_back(nextValue());
        else if (option == "--play-paf") {
            if (std::sscanf(nextValue().c_str(), "%i,%f,%f,%i,%f", reinterpret_cast<int*>(&pafType), &pafDamage,
                            &pafPeriod, &pafF2C, &pafFrom) < kPafRequiredFieldCount ||
                !(0.0f < pafPeriod)) {
                LOG_ERROR("--play-paf wants type,damage,period[,f2C[,fromDegrees]]");
                return kExitUsage;
            }
        } else if (option == "--play-paf-count") {
            pafCount = u32(std::strtoul(nextValue().c_str(), nullptr, 0));
        } else if (option == "--local-second") {
            localSecond = std::atoi(nextValue().c_str());
            localSecondGiven = true;
        } else if (option.rfind("--", 0) == 0) {
            LOG_ERROR("unknown option %s", option.c_str());
            return kExitUsage;
        } else {
            char* end = nullptr;
            u32 key = u32(std::strtoul(option.c_str(), &end, kHexBase));
            if (option.empty() || *end != 0) {
                LOG_ERROR("not a world key: %s", option.c_str());
                return kExitUsage;
            }

            worlds.push_back(key);
        }
    }

    if (captureDisplay && (!play || screenshot.empty())) {
        LOG_ERROR("--display 1/2 requires --play and --screenshot");
        return kExitUsage;
    }

    // --replay: a live capture's frames (the P key's cameras.txt), rendered offscreen at its size
    // and field of view with its frame times, into replay_NNN.png next to it (or --screenshot's stem)
    struct ReplayFrame {
        f32 pose[kPoseFieldCount];
        f32 dt, clock;
    };

    std::vector<ReplayFrame> replay;
    if (!replayArg.empty()) {
        std::ifstream cameras(replayArg);
        std::string line;
        while (std::getline(cameras, line)) {
            ReplayFrame frame{};
            if (std::sscanf(line.c_str(), "# size %ux%u fov %f", &width, &height, &fovDeg) == kReplaySizeFieldCount)
                continue;
            if (std::sscanf(line.c_str(), "%f,%f,%f,%f,%f %f %f", &frame.pose[0], &frame.pose[1], &frame.pose[2],
                            &frame.pose[3], &frame.pose[4], &frame.dt, &frame.clock) == kReplayFrameFieldCount)
                replay.push_back(frame);
        }

        if (replay.empty()) {
            LOG_ERROR("--replay: no frames in %s", replayArg.c_str());
            return kExitUsage;
        }

        if (screenshot.empty()) screenshot = (std::filesystem::path(replayArg).parent_path() / "replay.png").string();
        if (startTime < 0) startTime = replay[0].clock;  // the clocks as the first frame saw them
    }

    const Host::App::DataPrompt dataPrompt = plainBoot ? Host::App::DataPrompt::picker : Host::App::DataPrompt::never;
    dataDir = Host::App::findDataFolder(dataArg, dataPrompt);
    if (dataDir.empty()) {
        // 0x45B988: the window's boot ends here with the exe's box; offline runs go on to the return
#ifdef __APPLE__
        Host::App::startupError(Host::App::kNoBigFileText);
#else
        // (the exe's text, then the folders that were searched: a first run without the game's files says where to put them)
        Host::App::startupError("%s\n\n%s", Host::App::kNoBigFileText, Host::App::dataSearchReport().c_str());
#endif
        return 1;
    }

    Host::App::verifyInstallFiles(dataDir);

    // 0x45B9FB: the archives can't be opened (a Data folder that is not there; one with no archive follows below)
    if (std::error_code notFound; !std::filesystem::is_directory(dataDir, notFound))
        Host::App::startupError(Host::App::kBigFileOpenFailedText, dataDir.c_str());

    // --map needs the descriptors beside the selected Data tree. Worktrees pass --data from the
    // main checkout, where the old cwd-relative default is absent; --worlog still overrides it.
    if (!worLogProvided)
        worLog = (std::filesystem::path(dataDir).parent_path().parent_path().parent_path() / "ZOMBI-Manager-main" /
                  "Wor Descriptors.txt")
                     .lexically_normal()
                     .string();
    if (!localSecondGiven && screenshot.empty()) localSecond = -1;  // in play: the clock's (0x103019D0)
    if (!mapPart.empty()) {
        auto found = worldsMatching(worLog, mapPart);
        LOG_INFO("--map \"%s\": %zu worlds", mapPart.c_str(), found.size());
        worlds.insert(worlds.end(), found.begin(), found.end());
    }

    // The data: the archives, then --list-wogs prints the level states and ends
    LyN::BigFile::Library library(dataDir);
    LOG_INFO("%zu archives, %zu keys", library.archiveCount(), library.keyCount());
    // 0x45B9FB again: a Data folder with no archive
    if (library.archiveCount() == 0) Host::App::startupError(Host::App::kBigFileOpenFailedText, dataDir.c_str());
    if (listWogs) {
        // Every level state (.wog), with how many worlds it loads (docs/levels.md explains the names)
        auto lower = [](std::string mixedCase) {
            for (char& character : mixedCase) character = char(std::tolower(u8(character)));
            return mixedCase;
        };

        std::vector<std::pair<std::string, u32>> wogs;
        for (const auto& archive : library.archives())
            for (const LyN::BigFile::Entry& entry : archive->entries()) {
                const std::string name = lower(entry.name);
                if (name.size() > kWogExtensionLength &&
                    name.compare(name.size() - kWogExtensionLength, kWogExtensionLength, ".wog") == 0 &&
                    (listFilter.empty() || name.find(lower(listFilter)) != std::string::npos))
                    wogs.push_back({entry.name.substr(0, entry.name.size() - kWogExtensionLength), entry.key});
            }
        std::sort(wogs.begin(), wogs.end());
        wogs.erase(std::unique(wogs.begin(), wogs.end()), wogs.end());
        for (const auto& [name, key] : wogs) {
            const std::vector<u32> keys = LyN::World::worldsToLoad(library, key);
            std::printf("%-55s %3zu worlds\n", name.c_str(), keys.size());
            if (lower(name) == lower(listFilter))  // an exact name: its worlds too
                for (u32 world : keys) std::printf("    %08X %s\n", world, library.nameOf(world).c_str());
        }

        return 0;
    }

    // Every run from here on draws: the backend ZD_RENDER_BACKEND names must be one this build has (Render/Backend.h)
    {
        std::string backendError;
        if (!Host::Render::chosenBackend(backendError)) {
            LOG_ERROR("%s", backendError.c_str());
            return kExitUsage;
        }
    }

    // --boot-time: the BootSequence rendered at that time, and the end
    if (bootTime >= 0) {
        if (screenshot.empty() || !worlds.empty() || !wogArg.empty() || !mapPart.empty()) {
            LOG_ERROR("--boot-time needs --screenshot and no world selection");
            return kExitUsage;
        }

        LyN::K3D::Assets bootAssets(library);
        LyN::K3D::Scene bootScene;
        const Host::Render::DeviceHandle bootDevice = Host::Platform::createGraphicsDevice();
        Host::Render::Renderer bootRenderer(bootDevice, (Host::Platform::resourcesDir() / "shaders").string());

        bootRenderer.setScene(bootScene, bootAssets);
        LyN::BootEnvironment::BootSequence startup(library);
        constexpr f32 tick = kFrameStep;
        for (f32 bootElapsed = 0; bootElapsed < bootTime && !startup.done(); bootElapsed += tick)
            startup.update(std::min(tick, bootTime - bootElapsed));
        if (const LyN::Bink::Frame* frame = startup.frame()) bootRenderer.setEventVideoFrames({{0, 0, true, frame}});
        bootRenderer.setBootImage(startup.imageKey(), startup.imageAlpha());
        Host::Render::Camera bootCamera;
        const bool ok = bootRenderer.renderToPng(bootCamera, width, height, screenshot);
        LOG_INFO("BootSequence entry %zu, %.2f seconds: %s", startup.entry(), bootTime,
                 ok ? screenshot.c_str() : "render failed");

        return ok ? 0 : 1;
    }

    // The level to load: --wog's state (and its worlds), --map's worlds, the world keys; none is the retail boot
    u32 bootState = 0;  // the level state the boot loaded (the loader's current state)
    std::vector<u32> stateWorlds;  // its slot-0 worlds
    if (!wogArg.empty()) {
        // A level state (.wog world group), by key or name: the worlds the game loads for it.
        u32 key = 0;
        char* end = nullptr;
        u32 asKey = u32(std::strtoul(wogArg.c_str(), &end, kHexBase));

        if (end && *end == 0 && library.find(asKey)) key = asKey;
        if (!key) key = findByName(library, wogArg, ".wog");
        if (!key) {
            LOG_ERROR("--wog \"%s\": no such world group", wogArg.c_str());
            return kExitUsage;
        }

        auto found = LyN::World::worldsToLoad(library, key, allSlots);
        LOG_INFO("--wog %s: %zu worlds%s", library.nameOf(key).c_str(), found.size(), allSlots ? " (every slot)" : "");
        worlds.insert(worlds.end(), found.begin(), found.end());
        bootState = key;
        stateWorlds = LyN::World::worldsToLoad(library, key);  // (slot 0: the session's, whatever --all-slots shows)
    }

    const bool retailBoot = worlds.empty() && wogArg.empty() && mapPart.empty() &&
                            (screenshot.empty() || !frontEndScreen.empty() || !frontEndPlay.empty());
    if (worlds.empty() && !retailBoot) {
        LOG_ERROR("no worlds given (pass world keys, or --map <path part>)");
        return kExitUsage;
    }

    // The scene, the renderer and what the debug switches show over it
    LyN::K3D::Assets assets(library);

    // A play session's loads are the game's (the init walk places each object before a player has raised a sector,
    // k3d::BuildActivity); the views without a player show every object prepared
    LyN::K3D::Scene scene = LyN::K3D::buildScene(
        assets, worlds, play ? LyN::K3D::BuildActivity::AsLoaded : LyN::K3D::BuildActivity::Everywhere);
    if (bootState) scene.kitVisuals = LyN::K3D::stateVisuals(library, bootState);
    LOG_INFO("%zu objects, %zu drawn, %zu without a mesh, %zu failed; %zu from %zu prefab groups, %zu hierarchy "
             "children, %zu helper meshes skipped",
             scene.objectCount, scene.instances.size(), scene.objectsWithoutMesh, scene.objectsFailed,
             scene.groupMembers, scene.groups, scene.hierarchyChildren, scene.helperMeshes);

#ifdef ZD_VR
    Host::VR::Headset::prepare();
#endif
    const Host::Render::DeviceHandle device = Host::Platform::createGraphicsDevice();
    // 0x45B9B9 [I]: no graphics device plays the part of ViD's creation failing
    if (!device) Host::App::startupError(Host::App::kNoEngineText);
    Host::Render::Renderer renderer(device, (Host::Platform::resourcesDir() / "shaders").string());
    renderer.setScene(scene, assets);
    if (!strTest.empty()) {
        const auto fontBytes = library.read(kFontsMaterialKey);  // shipped FONTS.mat
        if (!fontBytes) throw Gear::LoadError("STR test: FONTS.mat missing");
        const std::vector<u32> submaterials = LyN::K3D::parseMaterialList(LyN::Resource::Resource(*fontBytes));
        static const int fontIdentity = 0;
        LyN::Strings::system().selectMaterial(&fontIdentity, LyN::Strings::materialSources(library, submaterials));
        std::u16string wide;
        for (unsigned char character : strTest) wide.push_back(char16_t(character));
        LyN::Strings::system().display(wide, {0.5f, 0.5f, 0}, 0, std::bit_cast<u32>(-1.0f));  // (a negative time stays)
    }

    LyN::Particles::ParticleWorld particles(scene, assets);
    renderer.setParticles(&particles, assets);

    // The collision objects: what the player walks on (play mode), and with ZD_SHOW_COLLISION drawn
    // over the frame (debug.mm)
    LyN::CollisionObject::World collision = LyN::CollisionObject::buildWorld(library, scene.collisionObjects);
    if (Gear::switchGet("ZD_SHOW_COLLISION")) renderer.setCollision(&collision);

    // ZD_SHOW_NAVMESH=<layer>: the level state's navigation (its worlds' .nav world modifiers, as
    // the world load registers them: NavigationModifier/NavModifier.h) drawn over the frame, and with
    // ZD_NAV_PATH=x,y,z:x,y,z a path asked of navigation::Interface as the zombies ask it (the
    // behaviour's retry: radius 0.5, partial) (debug.mm)
    LyN::Navigation::Implementation navigation;
    LyN::Navigation::EditorImplementation navEditor(navigation);
    std::vector<std::unique_ptr<LyN::NavigationModifier::Modifier>> navModifiers;

    if (const char* layerText = Gear::switchGet("ZD_SHOW_NAVMESH")) {
        for (u32 world : worlds)
            for (auto& modifier : LyN::NavigationModifier::Modifier::loadWorld(library, world, navEditor))
                navModifiers.push_back(std::move(modifier));
        std::vector<Gear::Vec3> pathPoints;
        if (const char* spec = Gear::switchGet("ZD_NAV_PATH")) {
            navigation::PathRequest request;
            if (std::sscanf(spec, "%f,%f,%f:%f,%f,%f", &request.start.x, &request.start.y, &request.start.z,
                            &request.dest.x, &request.dest.y, &request.dest.z) == kNavPathFieldCount) {
                request.radius = 0.5f;
                request.layer = u8(std::max(0, std::atoi(layerText)));
                navigation::Path* path = navigation.pathNew();
                const i32 code = path->compute(&request);
                navigation::PathPoint point;

                for (bool ok = path->pointFirst(&point); ok; ok = path->pointNext(&point))
                    pathPoints.push_back(point.pos);
                Gear::traceWrite(Gear::Channel::NavPath, "ZD_NAV_PATH: code %d, %zu points, %.3f m\n", code,
                                 pathPoints.size(), path->lengthGet());
                path->release();
            } else {
                LOG_WARN("ZD_NAV_PATH: x,y,z:x,y,z");
            }
        }

        renderer.setNavMesh(&navigation.meshes(), pathPoints);
    }

    std::unique_ptr<LyN::FIRe::Player> hud;
    if (const char* spec = Gear::switchGet("ZD_FIRE")) hud = makeFirePlayer(library, spec);
    if (hud) renderer.setFire({hud.get()});

    Host::Render::Camera camera;
    camera.position = scene.focus + Gear::Vec3{-8, -8, 4};  // 8 m back and aside, 4 m up
    camera.yaw = std::atan2(scene.focus.y - camera.position.y, scene.focus.x - camera.position.x);
    camera.pitch = kInitialCameraPitch;
    if (!cameraArg.empty()) {
        f32 yawDeg = 0, pitchDeg = 0;
        std::sscanf(cameraArg.c_str(), "%f,%f,%f,%f,%f", &camera.position.x, &camera.position.y, &camera.position.z,
                    &yawDeg, &pitchDeg);
        camera.yaw = yawDeg * kDegToRad;
        camera.pitch = pitchDeg * kDegToRad;
    }

    if (fovDeg > 0) camera.fovY = fovDeg * kDegToRad;

    // Play mode: the gamecode library, loaded now like the exe loads the DLL at start-up, and
    // the player, made when play starts (Tools/Play/PlayerSession.h). Its DYN walks on the collision
    // objects.
    Play playState;
    playState.library = &library;
    playState.worlds = worlds;
    playState.give = playGive;
    playState.giveItems = playGiveItems;
    playState.drcLevel = playDrcLevel;
    playState.shortcuts = playShortcuts;
    playState.missions = playMissions;
    playState.weatherState = playWeather;
    playState.profile = playProfile;
    playState.torchFull = playTorchFull;
    playState.opening = playOpening;
    playState.generator = playGenerator;
    playState.subtitles = playSubtitles;
    playState.zplace = playZplace;
    playState.continueSlot = playContinue;

    playState.zevolved = playZevolved;
    playState.zapply = playZapply;
    playState.objApply = playObjApply;
    playState.lights = playLights;
    playState.events = playEvents;
    playState.activators = playActivators;
    if (!playStart.empty()) {
        f32 x = 0, y = 0, z = 0, yaw = 0;
        if (std::sscanf(playStart.c_str(), "%f,%f,%f,%f", &x, &y, &z, &yaw) == kPlayStartFieldCount) {
            // The feet at the point, the sight (Y) at the yaw, Z up
            const f32 cosYaw = std::cos(yaw * kPlayStartDegToRad);
            const f32 sinYaw = std::sin(yaw * kPlayStartDegToRad);
            const Gear::Vec3 axes[3] = {{sinYaw, -cosYaw, 0}, {cosYaw, sinYaw, 0}, {0, 0, 1}};

            for (int column = 0; column < 3; column++) {
                playState.start.at(0, column) = axes[column].x;
                playState.start.at(1, column) = axes[column].y;
                playState.start.at(2, column) = axes[column].z;
            }

            playState.start.at(0, 3) = x;
            playState.start.at(1, 3) = y;
            playState.start.at(2, 3) = z;
            playState.haveStart = true;
        } else {
            LOG_ERROR("--play-start needs x,y,z,yawDeg");
        }
    }

    try {
        playState.player = std::make_unique<Host::Tools::PlayerSession>(library, &collision,
                                                                        !screenshot.empty() && !frontEndPlayAsync);
        playState.player->setLocalSecond(localSecond);

        // The offscreen runs (--screenshot, --front-end-play) are deterministic like the headless
        // mode: each save-file job finishes before the frame that polls it (so the frame a job's
        // result reaches the menu's flow doesn't ride on when the OS schedules the worker), and the
        // NMOB's delays read the game clock (docs/engine.md, Headless determinism). The window, and
        // --front-end-play-async (its check), keep the worker's pace and the wall clock.
        if (!screenshot.empty() && !frontEndPlayAsync) playState.player->setDeterministicRun(true);
        playState.player->setSectors(&scene.sectors);
        playState.player->setLevelRenderParams(scene.renderParams);
        playState.player->setLevelObjects(&scene.aiObjects, &scene.placedObjects, &scene.zoneObjects,
                                          &scene.autoEventObjects);

        // The level state the boot loaded: --wog's, or [I] a world list's first world
        if (!retailBoot)
            playState.player->setLevelState(bootState ? bootState : worlds.front(), bootState ? stateWorlds : worlds);
        playState.player->loadNavigation(worlds);
        playState.player->setLevelMotion(library, scene.motionObjects);
        playState.player->setLevelWorlds(worlds);

        // An area change's level (docs/gameplay/flow/streaming.md 4): the renderer's scene and the
        // self-starting particles built again (the sound world's below)
        playState.player->setLevelChanged([&](const LyN::K3D::Scene& levelScene, LyN::CollisionObject::World&) {
            const DeviceLock lock;
            renderer.setScene(levelScene, assets);
            particles = LyN::Particles::ParticleWorld(levelScene, assets);
            renderer.setParticles(&particles, assets);
        });

        if (!Gear::switchGet("ZD_NO_SCENE_PREWARM") &&
            (screenshot.empty() || Gear::switchGet("ZD_ASYNC_LOADING") || frontEndPlayAsync))
            playState.player->setLevelPrepared([&](const LyN::K3D::Scene& levelScene, u64 generation) {
                const DeviceLock lock;
                return renderer.prepareSceneResources(levelScene, assets, generation);
            });
    } catch (const std::exception& error) {
        LOG_ERROR("play mode unavailable: %s", error.what());
    }

    if (playInput.empty())
        if (const char* scriptPath = Gear::switchGet("ZD_PLAY_INPUT")) playInput = scriptPath;
    playState.scripted = !playInput.empty();
    debugFeatures.attach(&renderer, [&playState] { return playState.player.get(); });
    console.attach({[&playState] { return playState.player.get(); }, &library});
    console.setMirror([](const std::string& line) { LOG_INFO("console: %s", line.c_str()); });
    console.attachRenderer(renderer);

    // ZD_SHOW_COLLISION also draws MOTION's live bodies (debug.mm), the play session's world
    if (playState.player) renderer.setDynamicCollision(&playState.player->motion().world(0).library());

    // The status overlay's source, now the level is loaded
    statusOverlay.attach(renderer,
                         {&library,
                          playState.player.get(),
                          [&camera]() -> Host::Render::Camera& { return camera; },
                          [play] { return play; },
                          {}},
                         !wogArg.empty()    ? wogArg
                         : !mapPart.empty() ? mapPart
                                            : std::to_string(worlds.size()) + " worlds");

    // The offscreen modes of --screenshot: --front-end-screen, or the game clocks first and then --play, --replay,
    // --path, or the one frame (--front-end-play is the one after the sound)
    if (!screenshot.empty() && frontEndPlay.empty()) {
        if (!frontEndScreen.empty()) {
            if (!playState.player ||
                (frontEndScreen != "start" && frontEndScreen != "main" && frontEndScreen != "slots" &&
                 frontEndScreen != "options" && frontEndScreen != "controller" && frontEndScreen != "controls" &&
                 frontEndScreen != "keyboard" && frontEndScreen != "remap" && frontEndScreen != "display" &&
                 frontEndScreen != "sound" && frontEndScreen != "language" && frontEndScreen != "credits")) {
                LOG_ERROR("--front-end-screen needs a menu page and the gamecode");
                return kExitUsage;
            }

            Host::Tools::PlayerSession& player = *playState.player;
            player.fireUseEngineClock(true);
            player.startFrontEnd();
            const bool category = frontEndScreen != "start" && frontEndScreen != "main" && frontEndScreen != "slots" &&
                                  frontEndScreen != "options";
            i32 categoryRow = kRowCredits;

            if (frontEndScreen == "controller")
                categoryRow = kRowController;
            else if (frontEndScreen == "controls")
                categoryRow = kRowControls;
            else if (frontEndScreen == "keyboard" || frontEndScreen == "remap")
                categoryRow = kRowKeyboard;
            else if (frontEndScreen == "display")
                categoryRow = kRowDisplay;
            else if (frontEndScreen == "sound")
                categoryRow = kRowSound;
            else if (frontEndScreen == "language")
                categoryRow = kRowLanguage;

            const u32 enterCategory = kFirstCategoryFrame + kCategoryRowFrames * u32(categoryRow);

            // (the chain of ?: for the stop frame stays: as an if / else chain the compiler lays out other
            // instructions)
            const u32 stop = frontEndScreen == "start"     ? kStopStartFrame
                             : frontEndScreen == "main"    ? kStopMainFrame
                             : frontEndScreen == "slots"   ? kStopSlotsFrame
                             : frontEndScreen == "options" ? kStopOptionsFrame
                             : frontEndScreen == "remap"   ? enterCategory + kStopRemapAfter
                             : frontEndScreen == "credits" ? enterCategory + kStopCreditsAfter
                                                           : enterCategory + kStopCategoryAfter;

            for (u32 frame = 1; frame <= stop; ++frame) {
                LyN::Input::Input input;
                input.pointerX = frontEndPointer.x;
                input.pointerY = frontEndPointer.y;
                if (frontEndScreen != "start") input.vk[kVirtualKeyReturn] = frame == kEnterFrame;
                if (frontEndScreen == "slots")
                    input.vk[kVirtualKeyReturn] = frame == kSlotsSecondEnterFrame || frame == kEnterFrame;
                if (frontEndScreen == "options" || category) {
                    input.vk[kVirtualKeyDown] = frame == kOptionsDownFrame;
                    for (i32 row = 0; row < categoryRow && category; ++row)
                        if (frame == kFirstCategoryFrame + kCategoryRowFrames * u32(row))
                            input.vk[kVirtualKeyDown] = true;
                    input.vk[kVirtualKeyReturn] =
                        frame == kEnterFrame || frame == kOptionsEnterFrame || (category && frame == enterCategory) ||
                        (frontEndScreen == "remap" && frame == enterCategory + kRemapEnterAfter);
                    if (frontEndScreen == "remap")
                        input.vk[kVirtualKeyDown] = input.vk[kVirtualKeyDown] ||
                                                    frame == enterCategory + kRemapFirstDownAfter ||
                                                    frame == enterCategory + kRemapSecondDownAfter;
                }

                player.frontEndFrame(kFrameStep, input);
                renderer.advance(kFrameStep);
                particles.update(kFrameStep);
            }

            renderer.setFire(pcPlayerFire(player));
            renderer.setDisplays(pcPlayerDisplays(player));
            renderer.setDisplayGamma(player.displayGamma());
            renderer.setObjectPlacements(player.placements());
            renderer.setRenderParams(player.renderParams());
            camera = pcPlayerCamera(player);
            const bool ok = renderer.renderToPng(camera, width, height, screenshot);
            LOG_INFO("front end %s: %s", frontEndScreen.c_str(), ok ? screenshot.c_str() : "render failed");

            return ok ? 0 : 1;
        }

        // Screenshots run the game clocks for a while first (default 10 s), at 30 frames per
        // second, so animated materials and effects are deterministic and running.
        const f32 runFor = startTime >= 0 ? startTime : kDefaultScreenshotSeconds;
        for (f32 elapsed = 0; elapsed + 1e-4f < runFor; elapsed += kScreenshotStep) {
            renderer.advance(std::min(kScreenshotStep, runFor - elapsed));
            particles.update(std::min(kScreenshotStep, runFor - elapsed));
        }

        LOG_INFO("ran %.1f s of game time: %zu particles", runFor, particles.particleCount());
        if (Gear::switchGet("ZD_LIST_PARTICLES")) {  // every running system and its emitters
            for (const LyN::Particles::ParticleSystem& system : particles.systems()) {
                LOG_INFO("%s (%s) at %.1f %.1f %.1f", library.nameOf(system.objectKey).c_str(),
                         library.nameOf(system.parKey).c_str(), system.position.x, system.position.y,
                         system.position.z);
                for (const LyN::Particles::Emitter& emitter : system.emitters) {
                    // how far the particles are from the object: median and farthest
                    std::vector<f32> distances;
                    for (const LyN::Particles::Particle& particle : emitter.particles)
                        distances.push_back(Gear::length(particle.pos - emitter.objectPos));
                    std::sort(distances.begin(), distances.end());
                    LOG_INFO(
                        "  %-40s %4zu/%-4u particles, state %d, %.1f/s, life %.1f-%.1f s, shape %d.%d, speed type %u, "
                        "orientation %u, material %s, %.2f / %.2f m out",
                        library.nameOf(emitter.element.pamKey).c_str(), emitter.particles.size(), emitter.capacity,
                        emitter.state, emitter.def->nbPerSec * emitter.element.freqFactor,
                        emitter.def->phases[0].timeMin, emitter.def->phases[0].timeMax, emitter.def->shape,
                        emitter.def->shapeMode, emitter.def->speedType, emitter.def->orientation,
                        library.nameOf(emitter.materialKey).c_str(),
                        distances.empty() ? 0.0f : distances[distances.size() / 2],
                        distances.empty() ? 0.0f : distances.back());
                }
            }
        }

        if (play) {
            // --play: the player spawns, plays the scripted input (--play-input or ZD_PLAY_INPUT,
            // Tools/Play/InputScript.h) at 60 frames per second with the game clocks running, and
            // the view at the end is rendered; --play-shots N writes every Nth frame instead
            // (out_000.png: the spawn). ZD_PLAY_LOG=1 logs the player every frame.
            std::vector<Host::Tools::InputStep> steps;
            try {
                if (!playState.player) throw Gear::LoadError("the gamecode library isn't loaded");
                if (!playInput.empty()) steps = Host::Tools::loadInputScript(playInput);
            } catch (const std::exception& error) {
                LOG_ERROR("play: %s", error.what());
                return 1;
            }

            Host::Tools::PlayerSession& player = *playState.player;

            // getTimer from the engine's clock, so the HUD's tweens repeat (docs/deviations.md T33)
            player.fireUseEngineClock(true);

            // The session until play (--play-zplace / --play-zapply before its first frame, --play-give at play)
            if (!startSession(playState, camera)) return 1;
            const f32 dt = kFrameStep;
            const bool log = Gear::switchGet("ZD_PLAY_LOG") != nullptr;

            // The input frame by frame
            std::vector<const LyN::Input::Input*> inputs;
            for (const Host::Tools::InputStep& step : steps)
                for (u32 i = 0; i < step.frames; i++) inputs.push_back(&step.input);
            size_t played = 0;
            std::vector<LyN::K3D::ObjectPlacement> placementsNow = player.placements();
            std::set<OBJ*> omniscientDone;

            // --play-paf: a paf every period (the first a period in), before the frame
            const size_t pafEvery = pafPeriod > 0.0f ? std::max<size_t>(1, size_t(std::lround(pafPeriod / dt))) : 0;
            u32 pafSent = 0;  // --play-paf-count

            // --play-zpaf type,damage,weaponType,part,start,period,count: before the frame
            struct ZPaf {
                u32 type = 0;
                f32 damage = 0, start = 0, period = 0;
                i32 weapon = -1, part = -1, count = 0;
            };

            std::vector<ZPaf> zpafs;
            for (const std::string& zpafText : playZpaf) {
                ZPaf zpaf;
                std::sscanf(zpafText.c_str(), "%i,%f,%i,%i,%f,%f,%i", reinterpret_cast<int*>(&zpaf.type), &zpaf.damage,
                            &zpaf.weapon, &zpaf.part, &zpaf.start, &zpaf.period, &zpaf.count);
                zpafs.push_back(zpaf);
            }

            // --play-matanim target,channel,on,start (target zombie, weapon or arms; any number): before the frame
            struct MatAnimSwitch {
                i32 target = -1, channel = 0, on = 0;
                f32 start = 0;
            };

            std::vector<MatAnimSwitch> matSwitches;
            for (const std::string& matAnimText : playMatAnim) {
                char targetName[16] = {};  // (the format's %15 and the end)
                MatAnimSwitch matSwitch;
                if (std::sscanf(matAnimText.c_str(), "%15[a-z],%i,%i,%f", targetName, &matSwitch.channel, &matSwitch.on,
                                &matSwitch.start) == kMatAnimFieldCount) {
                    const std::string targetText = targetName;
                    if (targetText == "zombie")
                        matSwitch.target = 0;
                    else if (targetText == "weapon")
                        matSwitch.target = 1;
                    else if (targetText == "arms")
                        matSwitch.target = 2;
                    else
                        matSwitch.target = -1;
                }

                if (matSwitch.target < 0) {
                    LOG_ERROR("--play-matanim wants target,channel,on,start (target zombie, weapon or arms)");
                    continue;
                }

                matSwitches.push_back(matSwitch);
            }

            // One frame of the player, the renderer's clocks keeping pace
            auto playFrame = [&]() {
                for (const PlayTeleport& teleport : playTeleports)
                    if (played == size_t(std::lround(teleport.time / dt))) {
                        const f32 cosYaw = std::cos(teleport.yaw * kDegToRad);
                        const f32 sinYaw = std::sin(teleport.yaw * kDegToRad);
                        Gear::Mat4 placement = Gear::Mat4::identity();
                        const Gear::Vec3 axes[3] = {{sinYaw, -cosYaw, 0}, {cosYaw, sinYaw, 0}, {0, 0, 1}};

                        for (int column = 0; column < 3; column++) {
                            placement.at(0, column) = axes[column].x;
                            placement.at(1, column) = axes[column].y;
                            placement.at(2, column) = axes[column].z;
                        }

                        placement.at(0, 3) = teleport.x;
                        placement.at(1, 3) = teleport.y;
                        placement.at(2, 3) = teleport.z;
                        if (teleport.camera) {
                            Host::Render::Camera target;
                            target.position = {teleport.x, teleport.y, teleport.z};
                            target.yaw = teleport.yaw * kDegToRad;
                            placePlayerAtCamera(player, target);
                            const Gear::Mat4& feet = player.puppetMatrix();
                            LOG_INFO("play: fly-to camera %.3f,%.3f,%.3f feet %.3f,%.3f,%.3f", teleport.x, teleport.y,
                                     teleport.z, feet.at(0, 3), feet.at(1, 3), feet.at(2, 3));
                        } else {
                            player.teleport(placement);
                        }
                    }
                if (pafEvery && played > 0 && played % pafEvery == 0 && (!pafCount || pafSent < pafCount)) {
                    player.playerPaf(pafType, pafDamage, pafF2C, pafFrom);
                    pafSent++;
                }

                for (const ZPaf& zpaf : zpafs)
                    for (i32 k = 0; k < zpaf.count; k++)
                        if (played == size_t(std::lround((zpaf.start + f32(k) * zpaf.period) / dt)))
                            player.zombiePaf(zpaf.type, zpaf.damage, zpaf.weapon, zpaf.part);
                for (const MatAnimSwitch& matSwitch : matSwitches)
                    if (played == size_t(std::lround(matSwitch.start / dt))) {
                        const i32 levels =
                            player.matAnimChannelSet(matSwitch.target, matSwitch.channel, matSwitch.on != 0);
                        const char* targetLabel = "arms";

                        if (matSwitch.target == 0)
                            targetLabel = "zombie";
                        else if (matSwitch.target == 1)
                            targetLabel = "weapon";
                        LOG_INFO("matanim %s channel 0x%X %s: %d levels", targetLabel, matSwitch.channel,
                                 matSwitch.on ? "on" : "off", levels);
                    }
                player.frame(dt, *inputs[played++]);

                // --play-omniscient: each matching spawner's zombie made omniscient once it lives
                if (!playOmniscient.empty())
                    for (const ZombieState& zombie : player.zombies()) {
                        if (!zombie.actor || omniscientDone.count(zombie.spawner)) continue;
                        if (library.nameOf(LyN::Objects::GameObject::from(zombie.spawner)->key())
                                .find(playOmniscient) == std::string::npos)
                            continue;
                        if (player.zombieOmniscient(zombie.spawner)) omniscientDone.insert(zombie.spawner);
                    }
                renderer.advance(dt);
                if (particles.hasAttachedObjects()) {
                    placementsNow = player.placements();
                    particles.placeObjects(placementsNow);
                }

                particles.prepare(player.sectorGate());  // the object pass's preparation (0x63B9C0), before the render
                particles.update(dt);
                if (log && player.puppetObject()) {
                    const Gear::Vec3 velocity = player.puppetDyn().speed();
                    const Gear::Mat4& puppetMatrix = player.puppetMatrix();
                    const Gear::Vec3 feet{puppetMatrix.at(0, 3), puppetMatrix.at(1, 3), puppetMatrix.at(2, 3)};
                    const Host::Render::Camera eyeCamera = playerCamera(player);

                    LOG_INFO(
                        "play %4zu: speed %.4f feet %.4f,%.4f,%.4f eye %.4f,%.4f,%.4f yaw %.3f pitch %.4f fov %.3f",
                        played, std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y), feet.x, feet.y, feet.z,
                        eyeCamera.position.x, eyeCamera.position.y, eyeCamera.position.z, eyeCamera.yaw / kDegToRad,
                        player.state().pitch, eyeCamera.fovY / kDegToRad);
                } else if (log) {
                    LOG_INFO("play %4zu: no player puppet (loading)", played);
                }
            };

            // What the renderer draws of it: the run-time objects' lights (the torch), the
            // first-person body, the effects' particles and projected textures, the doors and
            // FIRe's players (the HUD, unless ZD_FIRE draws a movie of its own)
            auto showPlayer = [&]() {
                placementsNow = player.placements();
                particles.placeObjects(placementsNow);
                particles.prepare(player.sectorGate());
                renderer.setLightItems(player.lightItems());
                renderer.setVisualItems(pcPlayerVisuals(player, captureDisplay));
                {
                    const auto [required, excluded] = pcPlayerViewMasks(captureDisplay);
                    renderer.setViewMasks(required, excluded);  // the level's draws' (0x47D820)
                }

                renderer.setRuntimeParticles(player.particleItems());
                renderer.setTrailItems(player.trailItems());
                renderer.setEffectItems(player.effectItems());
                renderer.setSpritePacks(player.spritePacks());
                renderer.setEventVideoFrames(player.eventVideoFrames());
                renderer.setTextureProjectors(player.textureProjectors());
                renderer.setRenderParams(player.renderParams());
                renderer.setObjectPlacements(placementsNow);
                if (Gear::switchGet("ZD_HIDE_GAME_HUD")) {
                    renderer.setFire({});  // inspect the third-person puppet and corpse
                    renderer.setDisplays({});
                } else if (!hud) {
                    renderer.setFire(pcPlayerFire(player, captureDisplay));
                    renderer.setDisplays(pcPlayerDisplays(player, captureDisplay));
                }
            };

            if (playShots > 0) {
                // Every Nth frame rendered as it's played (out_000.png: the spawn)
                const std::string stem = screenshot.size() > kPngExtensionLength
                                             ? screenshot.substr(0, screenshot.size() - kPngExtensionLength)
                                             : screenshot;
                std::vector<Host::Render::Camera> shots;
                std::vector<std::string> paths;

                for (size_t i = 0; i <= inputs.size(); i += playShots) {
                    shots.push_back(pcPlayerCamera(player, captureDisplay == 2 ? 0 : captureDisplay));
                    char path[kPathSize];
                    std::snprintf(path, sizeof(path), "%s_%03zu.png", stem.c_str(), paths.size());
                    paths.push_back(path);
                }

                showPlayer();
                auto tick = [&](size_t i) {
                    if (i == 0) return;
                    for (u32 k = 0; k < playShots && played < inputs.size(); k++) playFrame();
                    showPlayer();
                    shots[i] = pcPlayerCamera(player, captureDisplay == 2 ? 0 : captureDisplay);
                };

                if (!renderer.renderSequenceToPngs(shots, width, height, paths, tick)) return 1;
                LOG_INFO("wrote %zu frames to %s_NNN.png", paths.size(), stem.c_str());
                return 0;
            }

            if (playHistory > 1 && inputs.size() >= playHistory) {
                // The last K frames rendered, as the window would: the first K-1 are drawn and let go (no paths), so
                // the post chain's history (the remanence's accumulation buffer) is what K frames of the run make
                // it
                while (played + (playHistory - 1) < inputs.size()) playFrame();
                std::vector<Host::Render::Camera> history(
                    playHistory - 1, pcPlayerCamera(player, captureDisplay == 2 ? 0 : captureDisplay));
                showPlayer();
                auto tick = [&](size_t i) {
                    if (i == 0) return;
                    playFrame();
                    showPlayer();
                    history[i] = pcPlayerCamera(player, captureDisplay == 2 ? 0 : captureDisplay);
                };

                if (!renderer.renderSequenceToPngs(history, width, height, {}, tick)) return 1;
            }
            while (played < inputs.size()) playFrame();
            camera = pcPlayerCamera(player, captureDisplay == 2 ? 0 : captureDisplay);
            if (!playCameraArg.empty()) {  // --play-camera: a free camera instead
                f32 yawDeg = 0, pitchDeg = 0;
                std::sscanf(playCameraArg.c_str(), "%f,%f,%f,%f,%f", &camera.position.x, &camera.position.y,
                            &camera.position.z, &yawDeg, &pitchDeg);
                camera.yaw = yawDeg * kDegToRad;
                camera.pitch = pitchDeg * kDegToRad;
                camera.look = camera.up = {};
                if (fovDeg > 0) camera.fovY = fovDeg * kDegToRad;
            }

            showPlayer();
        }

        // --replay and --path after --play: free cameras over the state the play left (the player's
        // camera has an explicit look and up, which would override their yaw and pitch, and its own
        // field of view, which --fov or the capture's replaces)
        if (play && (!replay.empty() || !pathArg.empty())) {
            camera.look = camera.up = {};
            if (fovDeg > 0) camera.fovY = fovDeg * kDegToRad;
        }

        if (!replay.empty()) {
            const std::string stem = screenshot.size() > kPngExtensionLength
                                         ? screenshot.substr(0, screenshot.size() - kPngExtensionLength)
                                         : screenshot;
            std::vector<Host::Render::Camera> cams;
            std::vector<std::string> paths;

            for (size_t i = 0; i < replay.size(); i++) {
                const ReplayFrame& replayFrame = replay[i];
                camera.position = {replayFrame.pose[0], replayFrame.pose[1], replayFrame.pose[2]};
                camera.yaw = replayFrame.pose[3] * kDegToRad;
                camera.pitch = replayFrame.pose[4] * kDegToRad;
                cams.push_back(camera);
                char path[kPathSize];
                std::snprintf(path, sizeof(path), "%s_%03zu.png", stem.c_str(), i);
                paths.push_back(path);
            }

            auto tick = [&](size_t i) {
                if (i == 0) return;
                renderer.advance(replay[i].dt);
                particles.update(std::min(replay[i].dt, kLongestFrame));
            };

            if (!renderer.renderSequenceToPngs(cams, width, height, paths, tick)) return 1;
            LOG_INFO("wrote %zu frames to %s_NNN.png", replay.size(), stem.c_str());
            return 0;
        }

        if (!pathArg.empty()) {
            // --path: the camera moves from the first pose to the second over the frames, one
            // frame each, and every frame is written (out.png -> out_000.png, ...), for problems
            // that only show while the camera moves (the renderer keeps its state between frames)
            f32 poses[2][kPoseFieldCount] = {};
            const size_t semicolon = pathArg.find(';');
            if (semicolon == std::string::npos ||
                std::sscanf(pathArg.c_str(), "%f,%f,%f,%f,%f", &poses[0][0], &poses[0][1], &poses[0][2], &poses[0][3],
                            &poses[0][4]) != kPoseFieldCount ||
                std::sscanf(pathArg.c_str() + semicolon + 1, "%f,%f,%f,%f,%f", &poses[1][0], &poses[1][1], &poses[1][2],
                            &poses[1][3], &poses[1][4]) != kPoseFieldCount) {
                LOG_ERROR("--path wants \"x,y,z,yaw,pitch;x,y,z,yaw,pitch\"");
                return kExitUsage;
            }

            const std::string stem = screenshot.size() > kPngExtensionLength
                                         ? screenshot.substr(0, screenshot.size() - kPngExtensionLength)
                                         : screenshot;
            std::vector<Host::Render::Camera> cams;
            std::vector<std::string> paths;

            for (u32 i = 0; i < frames; i++) {
                const f32 t = frames > 1 ? f32(i) / f32(frames - 1) : 0.0f;
                auto mix = [&](int k) { return poses[0][k] + (poses[1][k] - poses[0][k]) * t; };
                camera.position = {mix(0), mix(1), mix(2)};
                camera.yaw = mix(3) * kDegToRad;
                camera.pitch = mix(4) * kDegToRad;
                cams.push_back(camera);
                char path[kPathSize];
                std::snprintf(path, sizeof(path), "%s_%03u.png", stem.c_str(), i);
                paths.push_back(path);
            }

            // ZD_PATH_SYNC=1 waits for each frame instead, to compare
            if (Gear::switchGet("ZD_PATH_SYNC")) {
                for (size_t i = 0; i < cams.size(); i++)
                    if (!renderer.renderToPng(cams[i], width, height, paths[i], 1)) return 1;
            } else {
                // the game clocks run at 60 frames per second between frames, like the live window
                // (ZD_PATH_FROZEN=1 keeps them still)
                const bool frozen = Gear::switchGet("ZD_PATH_FROZEN") != nullptr;
                auto tick = [&](size_t i) {
                    if (frozen || i == 0) return;
                    renderer.advance(kFrameStep);
                    particles.update(kFrameStep);
                };

                if (!renderer.renderSequenceToPngs(cams, width, height, paths, tick)) return 1;
            }

            LOG_INFO("wrote %u frames to %s_NNN.png", frames, stem.c_str());
            return 0;
        }

        bool ok = renderer.renderToPng(camera, width, height, screenshot, frames);
        LOG_INFO("%s %s", ok ? "wrote" : "failed to write", screenshot.c_str());
        return ok ? 0 : 1;
    }

    // Sound: the level's ambience, heard from the camera. Declared in this order so the output
    // stops before the sound world and engine go away.
    std::unique_ptr<LyN::Sound::PropagationWorld> soundGeometry;
    std::unique_ptr<LyN::Sound::System> soundSystem;
    std::unique_ptr<LyN::Sound::SoundWorld> soundWorld;
    std::unique_ptr<Host::Platform::AudioOutput> audio;

    if (!Host::App::exeOptions().soundOff()) {  // /nosound, or ZD_NO_SOUND
        // --front-end-play pulls the audio itself (below): its waves load on the frame's own thread
        // (render() flushes the streamer) as the headless mode's do, not on the streaming thread, whose
        // pace decides when a voice's wave is ready, so when it ends (docs/engine.md, Headless
        // determinism). --front-end-play-async, like the window, keeps the thread.
        soundSystem = std::make_unique<LyN::Sound::System>(library, dataDir, frontEndPlay.empty() || frontEndPlayAsync);
        if (playState.player) {
            soundSystem->setPropagationInterfaces(&playState.player->physics(), &playState.player->navigation());
        } else {
            soundGeometry = std::make_unique<LyN::Sound::PropagationWorld>(library, scene, worlds);
            soundSystem->setPropagationInterfaces(&soundGeometry->physics(), &soundGeometry->navigation());
        }

        soundWorld = std::make_unique<LyN::Sound::SoundWorld>(*soundSystem, scene);
        if (Gear::switchGet("ZD_SND_LIST")) soundWorld->list();
        LyN::Sound::System* system = soundSystem.get();
        if (frontEndPlay.empty()) {  // (--front-end-play pulls the audio itself, below)
            // The mixer's calls from the game thread queue, and its blocks on the audio thread take the queue
            // (Sound/SLib/Mixer/SLibMixer.h); a run with no device keeps the mixer's own-thread calls
            system->mixer().setRenderOnAudioThread(true);
            i32 audioFailure = 0;
            audio = Host::Platform::AudioOutput::open(
                system->outputRate(), [system](f32* output, u32 frameCount) { system->render(output, frameCount); },
                &audioFailure);
            if (!audio) {
                // 0x45BCB6: the window's boot ends here with the audio box (text language 0, the exe's start value)
                Host::App::audioStartupError(audioFailure, Host::App::kBootTextLanguage);
                LOG_WARN("no audio output: sound is off");
                system->mixer().setRenderOnAudioThread(false);
                system->setOutputPresent(false);  // nothing pulls the mixer: no playback clock for the events to follow
            }
        }

        // The player's sounds (the torch's On / Off) play in the same system, heard from the camera,
        // and its doors open and close the fields' binds (snf::Interface)
        if (playState.player) {
            playState.player->setSound(system);
            playState.player->setSoundWorld(soundWorld.get());
        }
    }

    // The player's objects outlive the sound system (playState is declared first) and the music's
    // SNL modifier destroys its instances when its object goes (Sound/SnlModifier.h): they forget
    // the system before it's destroyed
    struct SoundDetach {
        Play& play;
        ~SoundDetach() {
            if (play.player) play.player->setSound(nullptr);
        }
    } soundDetach{playState};

    // A loader commit retains sound components in kept worlds and stops those
    // whose objects unload (0x610FD0 -> 0x60EC90 -> 0x6311A0).
    if (playState.player)
        playState.player->setLevelChanged([&](const LyN::K3D::Scene& levelScene, LyN::CollisionObject::World& world) {
            const DeviceLock lock;
            renderer.setScene(levelScene, assets);
            particles = LyN::Particles::ParticleWorld(levelScene, assets);
            renderer.setParticles(&particles, assets);
            statusOverlay.setLevel(library.nameOf(playState.player->levelState()));

            // The debug displays keep what they were made of: point them at the committed world
            if (Gear::switchGet("ZD_SHOW_COLLISION")) renderer.setCollision(&world);
            if (Gear::switchGet("ZD_SHOW_NAVMESH")) {
                renderer.setNavMesh(nullptr, {});
                renderer.setNavMesh(&playState.player->navigation().meshes(), {});
            }

            if (soundSystem) {
                auto next = std::make_unique<LyN::Sound::SoundWorld>(*soundSystem, levelScene);
                next->takeRetainedFrom(*soundWorld);
                soundWorld = std::move(next);  // stops only the old world's dropped sources
                soundWorld->activate();  // old destructor cleared the field callback
                playState.player->setSoundWorld(soundWorld.get());
            }
        });
    Viewer viewer(renderer, particles, camera, soundWorld, playState, play,
                  !frontEndPlay.empty() && !frontEndPlayAsync);
    viewer.setConsole(&console);  // ZD_CONSOLE (the window's and --front-end-play's frames)
    if (retailBoot && playState.player)
        viewer.setRetailBoot(library, soundSystem ? &soundSystem->mixer() : nullptr,
                             frontEndPlay.empty() || frontEndPlayLogos);

    // ZD_RENDER_THREAD (docs/debug_switches.md): the render thread's order of the frame, for the window and for
    // --front-end-play (offscreen); unset or 0 is the sync order, which every other run takes
    const std::optional<Host::Render::RenderThread::Mode> renderThreadMode = renderThreadModeOf(!frontEndPlay.empty());
    if (renderThreadMode) {
        if (!frontEndPlay.empty())
            viewer.setRenderThread(*renderThreadMode, width, height);
        else
            viewer.setRenderThread(*renderThreadMode);
    }

#ifdef ZD_VR
    if (frontEndPlay.empty() && renderThreadMode) viewer.setHeadset(Host::VR::Headset::create());
#endif

    if (!frontEndPlay.empty()) {
        // --front-end-play: the live loop's frames (Viewer::update) at 60 Hz with the script's input,
        // the audio pulled and dropped; the flow's states and the window's view printed as they change
        std::vector<LyN::Input::Input> inputs;
        try {
            if (!playState.player) throw Gear::LoadError("the gamecode library isn't loaded");
            for (const Host::Tools::InputStep& step : Host::Tools::loadInputScript(frontEndPlay))
                for (u32 i = 0; i < step.frames; ++i) inputs.push_back(step.input);
            if (inputs.empty()) throw Gear::LoadError("the script has no frames");
        } catch (const std::exception& error) {
            LOG_ERROR("--front-end-play: %s", error.what());
            return kExitUsage;
        }

        // The run's lines; with --front-end-play-until, whether one has had the text yet
        bool untilSeen = frontEndPlayUntil.empty();
        auto say = [&](const std::string& line) {
            std::printf("%s\n", line.c_str());
            if (!untilSeen && line.find(frontEndPlayUntil) != std::string::npos) untilSeen = true;
        };

        const size_t endFrame = inputs.size() + (frontEndPlayUntil.empty() ? 0 : frontEndPlayUntilFrames);
        f32 dt = frontEndPlayDt;
        auto lastFrame = std::chrono::steady_clock::now();

        // FIRe's getTimer from the engine's clock, as the other offscreen runs, so the movies' tweens
        // repeat (T33); with the worker's loads (--front-end-play-async) the wall clock's, as the window
        if (!frontEndPlayAsync) playState.player->fireUseEngineClock(true);
        i32 previous = -1;
        u32 previousPuppet = 0;
        size_t previousVideos = 0;
        u32 previousLevel = playState.player->levelState();

        std::setvbuf(stdout, nullptr, _IOLBF, 0);  // (its lines in order with the logs')
        const std::filesystem::path shot(screenshot);
        u32 frame = 0;
        if (frontEndPlayFire)
            playState.player->setFireEventLog(
                [&frame](u32 player, const std::string& name, const std::vector<std::string>& args, bool sent) {
                    std::printf("front-end-play frame %u fire %u %s%s", frame, player, name.c_str(),
                                sent ? "" : " (no movie)");
                    for (const std::string& argument : args) std::printf(" |%s", argument.c_str());
                    std::printf("\n");
                });
        std::unique_ptr<Host::App::Bench::Run> bench;
        if (benchWarmup >= 0) {
            if (!Gear::perf::enabled()) LOG_WARN("--bench: set ZD_CPU_PROFILE=1 for the CPU phases");
            bench = std::make_unique<Host::App::Bench::Run>(renderer, u32(benchWarmup), benchAllocSites);
        }

        for (frame = 1; frame <= endFrame; ++frame) {
            if (frame > inputs.size() && untilSeen) break;  // the script's over and the line came
            Gear::perf::frameBegin();
            const auto benchFrameStart = std::chrono::steady_clock::now();
            if (bench) bench->beginFrame(frame);
            const LyN::Input::Input& scriptInput = inputs[std::min<size_t>(frame, inputs.size()) - 1];
            Host::Platform::Input input;
            for (size_t key = 0; key < scriptInput.vk.size(); ++key) input.vk[key] = scriptInput.vk[key];
            input.mouseButtons = scriptInput.mouseButtons;
            input.rawMouseX = scriptInput.mouseX;
            input.rawMouseY = scriptInput.mouseY;
            input.pointerX = scriptInput.pointerX;
            input.pointerY = scriptInput.pointerY;
            input.scroll = f32(scriptInput.wheel) / kWheelUnitsPerNotch;
            for (int pad = 0; pad < Host::Platform::kXInputUserCount; ++pad) input.pads[pad] = scriptInput.pads[pad];
            input.windowActive = scriptInput.windowActive;
            const auto updateStart = std::chrono::steady_clock::now();
            if (frontEndPlayWallDt) {  // (the window's: the time since the last frame, 0 on the first)
                const auto now = std::chrono::steady_clock::now();
                dt = frame == 1 ? 0.0f : f32(std::chrono::duration<double>(now - lastFrame).count());
                lastFrame = now;
            }

            for (const PlayTeleport& teleport : playTeleports)
                if (frame == u32(std::lround(teleport.time / frontEndPlayDt))) {
                    Host::Render::Camera target;
                    target.position = {teleport.x, teleport.y, teleport.z};
                    target.yaw = teleport.yaw * kDegToRad;
                    playState.player->teleport(cameraStart(target));
                }
            for (const PlayResize& resize : playResizes)
                if (frame == resize.frame) viewer.setOffscreenSize(resize.width, resize.height);
            for (const PlayAreaChange& areaChange : playAreaChanges)
                if (frame == areaChange.frame) {
                    const u32 key = findByName(library, areaChange.state, ".wog");
                    const bool done = key && playState.player->testAreaChange(key, areaChange.map);
                    say(Gear::format("front-end-play frame %u area change %s map %d: %s", frame,
                                     areaChange.state.c_str(), areaChange.map, done ? "done" : "not in play"));
                }
            for (const PlayBed& bed : playBeds)
                if (frame == bed.frame) {
                    const u32 key = findByName(library, bed.object, ".obj");
                    const bool done = key && playState.player->bedUse(key);
                    say(Gear::format("front-end-play frame %u bed use %s: %s", frame, bed.object.c_str(),
                                     done ? "done" : "refused"));
                }

            // (the window's frame is an autorelease pool around its update and its render, Platform/MacOS/App.mm:
            // what a load's uploads autorelease goes at the end of the frame, not at the end of the run)
            Host::Platform::inFramePool([&] {
                for (const PlayLoad& load : playLoads)
                    if (frame == u32(std::lround(load.time / frontEndPlayDt))) {
                        u32 key = findByName(library, load.state, ".wog");
                        if (!key || !playState.player->levelRequest(key))
                            LOG_ERROR("--play-load %s: not loaded", load.state.c_str());
                    }
                {
                    Gear::perf::Scope scope(Gear::perf::kUpdate);
                    viewer.update(dt, input);
                }
            });

            // --bench: the frame the window would draw, committed offscreen with three in flight (the render thread's order
            // draws its own frames at the hand-over)
            if (bench && !viewer.threadedOrderOn())
                bench->gpuWait(renderer.submitOffscreenFrame(
                    width, height, [&](const Host::Platform::FrameTarget& target) { viewer.render(target); }));
            const double updateMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - updateStart).count();

            // The event videos (the loading screens' Bink) as they appear and go, and the frames whose
            // update held the loop (a synchronous load): what the live window shows as a stall
            const size_t videos = playState.player->eventVideoFrames().size();
            if (videos != previousVideos) {
                say(Gear::format("front-end-play frame %u videos %zu", frame, videos));
                previousVideos = videos;
            }

            if (frontEndPlayStalls && updateMs > kStallMilliseconds)
                std::printf("front-end-play frame %u held %.0f ms\n", frame, updateMs);
            for (LyN::Sound::System::InstanceId id : playState.player->takeStartedSounds())
                if (frontEndPlaySounds && soundSystem) frontEndPlayUnnamed.push_back(id);

            // (a deferred play, SA-035, is named once its start came)
            for (auto it = frontEndPlayUnnamed.begin(); it != frontEndPlayUnnamed.end();) {
                if (soundSystem->pending(*it)) {
                    ++it;
                    continue;
                }

                const std::string what = soundSystem->describe(*it);
                if (!what.empty() || soundSystem->playing(*it))
                    std::printf("front-end-play frame %u sound %s\n", frame, what.c_str());
                it = frontEndPlayUnnamed.erase(it);
            }

            // With the worker's loads the frames keep the wall clock's pace, as the window's do
            // (paced at --front-end-play-dt's time, which the wall clock's frame times then follow)
            if (frontEndPlayAsync && updateMs < f64(frontEndPlayDt) * kMillisecondsPerSecond)
                std::this_thread::sleep_for(
                    std::chrono::duration<double, std::milli>(f64(frontEndPlayDt) * kMillisecondsPerSecond - updateMs));
            if (soundSystem) {
                const auto mixStart = std::chrono::steady_clock::now();
                std::vector<f32> pcm(u32(std::lround(f32(soundSystem->outputRate()) * dt)) * 2);
                soundSystem->render(pcm.data(), u32(pcm.size() / 2));
                const f64 mixMs =
                    std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - mixStart).count();
                if (bench) {
                    bench->audioRendered(mixMs);
                    if (Gear::perf::enabled()) Gear::perf::current[Gear::perf::kAudioMixer] += mixMs;
                }
            }

            if (bench) {
                const f64 frameMs =
                    std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - benchFrameStart).count();
                Gear::perf::frameEnd(frameMs);
                bench->endFrame(frameMs);
            }

            const i32 state = playState.player->flowState();

            // --play-subtitles: the option on once the main menu is up (the global save is read by then; a fresh
            // one's defaults would take it back), as the options menu's item 7 sets it
            if (playState.subtitles && state == kFlowStateMainMenu) {
                if (!playState.player->subtitlesShow(true)) LOG_ERROR("--play-subtitles: no universe");
                playState.subtitles = false;
            }

            if (state != previous) {
                if (soundSystem)
                    say(Gear::format("front-end-play frame %u state %#x (sounds %zu, held by the world's pause %zu)",
                                     frame, state, soundSystem->instanceCount(), soundSystem->heldCount()));
                else
                    say(Gear::format("front-end-play frame %u state %#x", frame, state));

                // The sound instances alive as the state changes (a radio's static left playing into
                // the menu, docs/formats/sound.md, The world's pause)
                if (frontEndPlayLive && soundSystem)
                    for (LyN::Sound::System::InstanceId id : soundSystem->liveInstances())
                        say(Gear::format("front-end-play frame %u live %s", frame, soundSystem->describe(id).c_str()));
                previous = state;
            }

            // The player's puppet: its kind (1 first person, 2 third person) and its views (a bit per
            // view, 1 the TV's) as they change (docs/player.md, The survivor's puppets)
            if (frontEndPlayPuppet) {
                const PlayerState puppetState = playState.player->state();
                const u32 puppet = u32(puppetState.puppetKind) << 8 | puppetState.puppetViews;
                if (puppet != previousPuppet) {
                    say(Gear::format("front-end-play frame %u puppet %d views %X", frame, puppetState.puppetKind,
                                     puppetState.puppetViews));
                    previousPuppet = puppet;
                }
            }

            // A level state committed (the loader's swap)
            if (const u32 level = playState.player->levelState(); level != previousLevel) {
                say(Gear::format("front-end-play frame %u level %s", frame, library.nameOf(level).c_str()));
                previousLevel = level;
            }

            // The sequences as they complete and the missions' changes (the headless mode's --seq and --missions)
            if (frontEndPlayFlow)
                for (const FlowEvent& flowEvent : playState.player->flowEvents()) {
                    if (flowEvent.kind == FlowEvent::kSequence) {
                        const std::string name =
                            flowEvent.object ? library.nameOf(LyN::Objects::GameObject::from(flowEvent.object)->key())
                                             : std::string("-");

                        if (flowEvent.a < 0)
                            say(Gear::format("front-end-play frame %u seq %s all complete", frame, name.c_str()));
                        else
                            say(Gear::format("front-end-play frame %u seq %s %d complete", frame, name.c_str(),
                                             flowEvent.a));
                    } else if (flowEvent.kind == FlowEvent::kMission) {
                        static const char* const kWhat[] = {"?",     "activated", "validated", "validated in silence",
                                                            "reset", "completed"};
                        const char* what = kWhat[flowEvent.c >= 1 && flowEvent.c <= 5 ? flowEvent.c : 0];

                        if (flowEvent.b == 0)
                            say(Gear::format("front-end-play frame %u mission %d %s", frame, flowEvent.a, what));
                        else
                            say(Gear::format("front-end-play frame %u mission %d objective %d %s", frame, flowEvent.a,
                                             flowEvent.b, what));
                    } else if (flowEvent.kind == FlowEvent::kNote) {
                        // (the gamecode's notes: the menu's idle movie begins and ends, the loading's skip button...)
                        say(Gear::format("front-end-play frame %u flow %s", frame, flowEvent.text));
                    }
                }
            if (frontEndPlayShots && frame % frontEndPlayShots == 0) {
                const Host::Render::Camera& viewCamera = viewer.camera();
                std::printf("front-end-play frame %u camera %.3f %.3f %.3f look %.3f %.3f %.3f\n", frame,
                            viewCamera.position.x, viewCamera.position.y, viewCamera.position.z, viewCamera.look.x,
                            viewCamera.look.y, viewCamera.look.z);
                const std::string path = (shot.parent_path() / (shot.stem().string() + "_" + std::to_string(frame) +
                                                                shot.extension().string()))
                                             .string();

                if (viewer.threadedOrderOn())
                    viewer.requestPng(path);  // the next hand-over writes this frame
                else if (!renderer.renderToPng(viewCamera, width, height, path))
                    return 1;
            }

            if (viewer.quitAsked()) {
                std::printf("front-end-play frame %u quit\n", frame);
                break;
            }
        }

        if (bench) bench->finish(width, height);
        if (!untilSeen)
            std::printf("front-end-play: no line with \"%s\" in %u frames after the script\n",
                        frontEndPlayUntil.c_str(), frontEndPlayUntilFrames);
        Host::Render::Camera probeCamera = viewer.camera();
        if (!playCameraArg.empty()) {
            f32 yaw = 0, pitch = 0;
            std::sscanf(playCameraArg.c_str(), "%f,%f,%f,%f,%f", &probeCamera.position.x, &probeCamera.position.y,
                        &probeCamera.position.z, &yaw, &pitch);
            probeCamera.look = {};
            probeCamera.up = {};
            probeCamera.yaw = yaw * kDegToRad;
            probeCamera.pitch = pitch * kDegToRad;
        }

        if (viewer.threadedOrderOn()) {  // the last frame's "render now" (0x6208B0)
            viewer.drawNow(probeCamera, screenshot);
            const Host::Render::RenderThread::Times times = viewer.renderTimes();
            LOG_INFO(
                "front-end-play: render thread: %llu frames, the main thread waited %.1f ms, the draws took %.1f ms",
                static_cast<unsigned long long>(times.frames), times.waitMilliseconds, times.drawMilliseconds);
            return 0;
        }

        const bool ok = renderer.renderToPng(probeCamera, width, height, screenshot);
        LOG_INFO("front-end-play: %s", ok ? screenshot.c_str() : "render failed");
        return ok ? 0 : 1;
    }

    // The window
    viewer.setHud(hud.get(), Gear::switchGet("ZD_FIRE_PLAY") != nullptr);
    viewer.setStatusOverlay(&statusOverlay);
    statusOverlay.setStatus([&viewer] { return viewer.status(); });

    // The window opens as the exe's does (0x45B830: the profile first, 0x6D81B0, then the window, 0x45B590): the saved
    // window mode decides from the first frame, the logos included. Only the plain boot (no size asked for, no
    // inspection session) follows it; the other windows are windowed at their own size (Host/App/DisplayStart.h)
    const bool plainLaunch = retailBoot && !play && !sizeGiven;
    Host::App::DisplayStart displayStart;
    if (plainLaunch) {
        LyN::SaveGame::SaveImplementation saves;
        std::vector<u8> profile;
        const bool read = saves.globalProfileRead(profile);
        displayStart = Host::App::displayStartFromProfile(read ? &profile : nullptr);
        Host::App::displayStartOptionsApply(displayStart, Host::App::exeOptions());  // 0x5FEA10, after 0x6D81B0
    }

    const Host::App::WindowStart opening = Host::App::windowStart(displayStart, plainLaunch, width, height);
    const int windowStatus = Host::Platform::run(windowTitle, opening.width, opening.height, opening.fullscreen,
                                                 opening.vsync, device, viewer);
    // 0x45BA8D [I]: no window or Metal view plays the part of K3D's display failing
    if (windowStatus != 0) Host::App::startupError(Host::App::kNoDisplaySurfaceText);
    return windowStatus;
}
