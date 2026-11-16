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
// Sound plays while flying (not with --screenshot); ZD_NO_SOUND=1 turns it off.

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <thread>
#include <cctype>
#include <cstdlib>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "CollisionObject/COB.h"
#include "Camera/display_interface.h"
#include "Camera/View.h"
#include "Motion/physics_world.h"
#include "NavigationModifier/NavModifier.h"
#include "Navigation/EditorImplementation.h"
#include "Navigation/Implementation.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Core/Perf.h"
#include "DebugFeatures/DebugFeatures.h"  // the retail game's own developer features (ZD_DEBUG)
#include "Overlay/StatusOverlay.h"  // ZD_OVERLAY: build, frame rate, level and player text over the frame
#include "Dynamics/Dyn.h"
#include "FIRe/Movie.h"
#include "K3D/Material.h"
#include "Strings/FontData.h"
#include "Strings/StringSystem.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/DebugRun.h"
#include "FIRe/MovieElement.h"
#include "FIRe/FIRePlayer.h"
#include "K3D/Scene.h"
#include "K3D/world_visuals.h"
#include "Resource/ResourceContainer.h"
#include "World/WorldGroup.h"
#include "Platform/App.h"
#include "App/bench_run.h"
#include "App/bench_stats.h"
#include "App/MouseLog.h"
#include "Platform/Audio.h"
#include "Render/FramePool.h"
#include "Render/Renderer.h"
#include "Sound/SoundWorld.h"
#include "Sound/PropagationWorld.h"
#include "App/bundle.h"
#include "App/data_folder.h"
#include "App/Viewer.h"
#include "Tools/Play/InputScript.h"
#include "Tools/Play/PlayerSession.h"
#include "Particles/ParticleSystem.h"
#include "BootEnvironment/boot_sequence.h"

namespace {

constexpr f32 kDegToRad = 3.14159265f / 180.0f;

// "Wor Descriptors.txt" is a leftover build log shipped with the game; it maps world
// keys to their original source paths (see docs/recon.md).
std::vector<u32> worldsMatching(const std::string& logPath, const std::string& part) {
    std::ifstream in(logPath);
    std::string line;
    std::regex re(R"(Binarizing wor ([0-9A-F]+) \(([^)]*)\))");
    std::vector<u32> keys;
    while (std::getline(in, line)) {
        std::smatch m;
        if (std::regex_search(line, m, re) && m[2].str().find(part) != std::string::npos) {
            keys.push_back(u32(std::stoul(m[1].str(), nullptr, 16)));
        }
    }

    return keys;
}

// A resource key by file name: an exact match (case-insensitive, extension optional) first,
// otherwise the only name containing the text. 0 if none or ambiguous.
u32 findByName(const LyN::BigFile::Library& lib, const std::string& text, const std::string& ext) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };

    const std::string want = lower(text), wantExt = lower(ext);
    std::vector<std::pair<u32, std::string>> partial;
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            const std::string name = lower(e.name);
            if (name.size() < wantExt.size() ||
                name.compare(name.size() - wantExt.size(), wantExt.size(), wantExt) != 0)
                continue;
            if (name == want || name == want + wantExt) return e.key;
            if (name.find(want) != std::string::npos) partial.push_back({e.key, e.name});
        }
    }

    std::sort(partial.begin(), partial.end());
    partial.erase(std::unique(partial.begin(), partial.end()), partial.end());
    if (partial.size() == 1) return partial[0].first;
    for (const auto& [k, n] : partial) LOG_INFO("  candidate %08X %s", k, n.c_str());

    return 0;
}

// ZD_FIRE=<movie>[:frame] (docs/engine.md, docs/formats/fire.md): a FIRe movie by name or key, its
// root at that frame (1-based), drawn over every frame; ZD_FIRE_SET sets movie element properties
// ("path:prop=value,...;...", FIRe/MovieElement.h), ZD_FIRE_SOLO=path hides everything beside the
// path's clips, ZD_FIRE_ADVANCE=seconds runs its clock first. Without ActionScript the movie shows
// its timelines' own state; ZD_FIRE_SCRIPTS=1 runs it (its classes, frame scripts, tweens), and
// ZD_FIRE_RUN="frames N;event NAME ARG,...;..." (FIRe/DebugRun.h, which implies the scripts) runs
// frames and sends it the gamecode's events first, on the engine's clock (getTimer included).
std::unique_ptr<LyN::FIRe::Player> makeFirePlayer(const LyN::BigFile::Library& library, const std::string& spec) {
    std::string name = spec;
    u32 frame = 1;
    if (const size_t colon = spec.rfind(':'); colon != std::string::npos) {
        name = spec.substr(0, colon);
        frame = u32(std::max(1, std::atoi(spec.c_str() + colon + 1)));
    }

    char* end = nullptr;
    u32 key = u32(std::strtoul(name.c_str(), &end, 16));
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
        if (const char* t = Gear::switchGet("ZD_FIRE_ADVANCE"))  // at 60 engine frames a second
            for (f32 s = 0, end = f32(std::atof(t)); s + 1e-6f < end; s += 1.0f / 60.0f) player->advance(1.0f / 60.0f);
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
        LOG_INFO("ZD_FIRE: %s (%08X), frame %u", library.nameOf(key).c_str(), key, frame);
        return player;
    } catch (const std::exception& e) {
        LOG_ERROR("ZD_FIRE=%s: %s", spec.c_str(), e.what());
        return nullptr;
    }
}

// The render camera for the player's view: the viewport's, which the gamecode's camera sets from
// the camera object's matrix (X right, Y the view, Z up) and its field of view. Yaw and pitch are
// kept for the title and captures.
Host::Render::Camera playerCamera(const Host::Tools::PlayerSession& player, u32 display = 0) {
    Host::Render::Camera c;
    const LyN::Camera::View* v = LyN::Camera::view(display);

    // A cinematic camera can own TV view 0 even when no playable actor exists
    // (CineCAM in the outgame world). CAM_ViewMatrixSet receives that camera's
    // matrix at the views manager's frame end, 0x102E0C10/0x64A4C0.
    const Gear::Mat4& m = v && v->hasCamera ? v->matrix : player.viewMatrix();
    c.position = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    c.look = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    c.up = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    c.yaw = std::atan2(c.look.y, c.look.x);
    c.pitch = std::asin(std::fmax(-1.0f, std::fmin(1.0f, c.look.z)));
    c.fovY = v && v->hasCamera ? v->focal : player.fovY();

    return c;
}

// The PC window shows the view the gamecode's views manager sends to the TV (cam::windowView: [I]
// the renderer's composition stands in, docs/deviations.md T82): the player's camera's, or the
// sniper application's camera put in view 0 in its place (0x101D6CF0 -> 0x102DFD80). --display N
// inspects the engine's view N as it is; one the manager gave no camera (the GamePad's on PC) shows
// the window's view instead.
u32 pcPlayerView(u32 captureDisplay) {
    if (captureDisplay == 0) return u32(LyN::Camera::windowView());
    const LyN::Camera::View* v = LyN::Camera::view(captureDisplay);
    if (v && v->hasCamera) return captureDisplay;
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
    std::vector<Host::Render::Renderer::Display> out;
    if (captureDisplay != 0) return out;
    for (u32 v = 1; v < 4; v++) {
        const LyN::Camera::View* view = LyN::Camera::view(v);
        if (!view || (view->flags & 0x80) || (view->flags & 0x1800)) continue;
        Host::Render::Renderer::Display d;
        for (int i = 0; i < 4; i++) d.rect[i] = view->rect[i];
        d.fire = player.fireDrawn(i16(v));
        d.strViewport = v;

        // Its own view of the level with a camera and masks something passes (the views manager's mode
        // 5, the minimap's picture in picture; mode 1's −1 passes nothing): its camera, its displays and
        // its render parameters' view
        if (view->hasCamera && view->displayFlags != ~0u && view->displayFlags2 != ~0u) {
            d.scene = true;
            d.camera = playerCamera(player, v);
            d.required = view->displayFlags ? view->displayFlags : 1u << v;
            d.excluded = view->displayFlags2;
            d.params = player.renderParams(v);
        }

        out.push_back(std::move(d));
    }

    return out;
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
// and /maxdtframes:n clamps to n/60 s (DAT_00D30204) instead (ZD_EXE_FLAGS, docs/debug_features.md).
f32 gameDt(f32 dt, bool first) {
    static const i32 forcedFrames = Gear::debugExeFlag("forcedtframes"), maxFrames = Gear::debugExeFlag("maxdtframes");
    const f32 forced = forcedFrames > 0 ? f32(forcedFrames) / 60.0f : 0.0f;
    const f32 maximum = maxFrames >= 0 ? f32(maxFrames) / 60.0f : 0.1666661f;

    if (first) return forced != 0.0f ? forced : 1.0f / 60.0f;
    const f32 d = forced != 0.0f ? forced : dt;
    return maximum - d < 0.0f ? maximum : d;
}

// The camera's place as the player's feet (the camera's position and yaw; the eye height isn't
// known before a player exists)
Gear::Mat4 cameraStart(const Host::Render::Camera& camera) {
    Gear::Mat4 m = Gear::Mat4::identity();
    const f32 c = std::cos(camera.yaw), s = std::sin(camera.yaw);
    const Gear::Vec3 axes[3] = {{s, -c, 0}, {c, s, 0}, {0, 0, 1}};  // right, sight, up

    for (int k = 0; k < 3; k++) {
        m.at(0, k) = axes[k].x;
        m.at(1, k) = axes[k].y;
        m.at(2, k) = axes[k].z;
    }

    m.at(0, 3) = camera.position.x;
    m.at(1, 3) = camera.position.y;
    m.at(2, 3) = camera.position.z;
    return m;
}

// The player with its eye where the free camera is, facing the camera's yaw: a player that's already
// in the world moved there (and its fall stopped)
void placePlayerAtCamera(Host::Tools::PlayerSession& player, const Host::Render::Camera& camera) {
    Gear::Mat4 m = cameraStart(camera);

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
            rotated += m.at(row, axis) * local;
        }

        m.at(row, 3) -= rotated;
    }

    player.teleport(m);
}

LyN::Input::Input rawInput(const Host::Platform::Input& in) {
    LyN::Input::Input r;
    for (size_t i = 0; i < r.vk.size(); i++) r.vk[i] = in.vk[i];
    r.mouseButtons = in.mouseButtons;

    // The wheel as DirectInput's lZ, 120 a notch (up positive), which IO's masks 8 and 16 read
    r.wheel = i32(std::lround(in.scroll * 120.0f));
    r.mouseX = in.rawMouseX;
    r.mouseY = in.rawMouseY;
    r.pointerX = in.pointerX;
    r.pointerY = in.pointerY;
    for (int i = 0; i < 4; i++) r.pads[i] = in.pads[i];
    r.windowActive = in.windowActive;

    return r;
}

// Play mode's state: the gamecode library, loaded at start-up (null if it can't be), and the
// player, made on first use.
struct Play {
    const LyN::BigFile::Library* library = nullptr;
    std::vector<u32> worlds;
    std::unique_ptr<Host::Tools::PlayerSession> player;
    bool haveStart = false;  // --play-start: the feet and the sight's yaw, instead of Player_Start_LD
    Gear::Mat4 start;
    std::string give;        // --play-give: the weapon given at the first spawn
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
    for (const std::string& v : zplace) {
        const size_t comma = v.find(',');
        Gear::Vec3 at;
        f32 yaw = 0;

        if (comma == std::string::npos ||
            std::sscanf(v.c_str() + comma + 1, "%f,%f,%f,%f", &at.x, &at.y, &at.z, &yaw) != 4 ||
            player.spawnerPlace(library, v.substr(0, comma), at, yaw) == 0)
            LOG_ERROR("--play-zplace %s: no such spawner, or not name,x,y,z,yawDeg", v.c_str());
    }

    for (const std::string& v : zevolved)
        if (player.spawnerEvolved(library, v) == 0) LOG_ERROR("--play-zevolved %s: no such spawner", v.c_str());
    for (const std::string& v : zapply)
        if (player.spawnerApply(library, v) == 0) LOG_ERROR("--play-zapply %s: no such spawner", v.c_str());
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

        player.runToPlay(1.0f / 60.0f);
        for (const std::string& event : play.events)
            if (!player.eventPlay(*play.library, event))
                LOG_ERROR("--play-event %s: no placed EVE object", event.c_str());
        for (const std::string& event : play.activators)
            if (!player.eventActivate(*play.library, event))
                LOG_ERROR("--play-activator %s: no placed event object", event.c_str());
        if (play.torchFull) player.torchFull();
    } catch (const std::exception& e) {
        LOG_ERROR("play: %s", e.what());
        return false;
    }

    giveWeapon(player, *play.library, play.give);
    for (const auto& m : play.missions)
        if (!player.missionAct(m[0], m[1], m[2])) LOG_ERROR("--play-mission %d,%d,%d: refused", m[0], m[1], m[2]);
    for (const auto& [type, count] : play.giveItems)
        if (!player.inventoryItemGive(type, count)) LOG_ERROR("--play-give-item %d,%d: refused", type, count);
    if (0 <= play.drcLevel && !player.drcLevelSet(play.drcLevel)) LOG_ERROR("--play-drc-level: no game player");
    for (i32 id : play.shortcuts)
        if (!player.shortcutDiscover(id)) LOG_ERROR("--play-shortcut %d: no game manager", id);
    if (0 <= play.weatherState && !player.weatherSet(play.weatherState))
        LOG_ERROR("--play-weather: no weather manager");

    return true;
}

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

    void update(f32 dt, const Host::Platform::Input& in) override {
        if (statusOverlay_) statusOverlay_->frame(dt);  // the real frame time, for its frame rate

        // The inspector's fly toggle is separate from the PC game's
        // VK_ESCAPE action (slot 0, 0x100015C0 / 0x1019EFF0).
        const bool flyKey = in.vk[0xDC];
        if (flyKey && !flyKeyHeld_ && playing_ && !retailBoot_) flyFromPlayer();
        flyKeyHeld_ = flyKey;
        const bool logos = startup_ && !startup_->done();
        if (logos) {
            // 0xBC1F10 / 0x6AF890: the EXE's boot table completes before the
            // DLL's outgame loader. Its Bink audio uses the shared mixer.
            startup_->update(dt);
            if (startup_->frame())
                renderer_.setEventVideoFrames({{0, 0, true, startup_->frame()}});
            else
                renderer_.setEventVideoFrames({});
            renderer_.setBootImage(startup_->imageKey(), startup_->imageAlpha());
        } else if (retailBoot_) {
            if (!frontEndStarted_) {
                play_.player->displayModesSet(Host::Platform::displayModes());
                renderer_.setEventVideoFrames({});
                renderer_.setBootImage(0, 0);
                play_.player->startFrontEnd();
                frontEndStarted_ = true;
            }

            LyN::Input::Input input = rawInput(in);
            if (frontEscapeQueued_) input.vk[0x1B] = true;
            play_.player->frontEndFrame(gameDt(dt, !frontEndFrameSeen_), input);
            cursorHeld_ = play_.player->cursorCentredTake();
            if (Host::App::MouseLog::enabled())
                mouseLog_.frame(++mouseLogFrame_, play_.player->drc(), (in.mouseButtons & 1) != 0);
            u32 displayW = 0, displayH = 0;
            bool fullscreen = false, vsync = true;
            if (play_.player->displayPresentationTake(displayW, displayH, fullscreen, vsync))
                Host::Platform::displayPresentationSet(displayW, displayH, fullscreen, vsync);
            frontEscapeQueued_ = false;
            if (play_.player->quitRequested()) Host::Platform::quit();
            frontEndFrameSeen_ = true;
            playing_ = play_.player->spawned();
            camera_ = pcPlayerCamera(*play_.player);

            if (!hud_) renderer_.setFire(pcPlayerFire(*play_.player));
            renderer_.setDisplays(pcPlayerDisplays(*play_.player));
        } else {
            // Enter starts the inspection session; Esc (escape()) leaves it.
            const bool enter = in.vk[0x0D];
            if (enter && !enterHeld_ && !playing_) startPlay();
            enterHeld_ = enter;
            if (playing_) {
                LyN::Input::Input input = rawInput(in);
                if (frontEscapeQueued_) input.vk[0x1B] = true;
                frontEscapeQueued_ = false;
                play_.player->frame(gameDt(dt, firstPlayFrame_), input);
                cursorHeld_ = play_.player->cursorCentredTake();
                if (Host::App::MouseLog::enabled())
                    mouseLog_.frame(++mouseLogFrame_, play_.player->drc(), (in.mouseButtons & 1) != 0);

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
                    if (!fallWarned_ && feetZ < spawnZ_ - 50.0f) {
                        LOG_WARN(
                            "play: fell 50 m below the spawn: these worlds have no ground collision here. Load one of the "
                            "area's mission level states (M##_..., docs/levels.md, Playing), which include its Common world");
                        fallWarned_ = true;
                    }

                    camera_ = pcPlayerCamera(*play_.player);
                } else {
                    spawnActor_ = nullptr;
                    fallWarned_ = false;

                    // No player, but the views manager gave the window's view a camera (the front end after
                    // the pause's QUIT: the outgame's, 0x102E0C10): the window shows it, as the retail
                    // boot's does; without one the last view stays
                    if (const LyN::Camera::View* v = LyN::Camera::view(u32(LyN::Camera::windowView()));
                        v && v->hasCamera)
                        camera_ = pcPlayerCamera(*play_.player);
                }

                firstPlayFrame_ = false;

                // FIRe's players over the view (the HUD), unless ZD_FIRE draws a movie of its own
                if (!hud_) renderer_.setFire(pcPlayerFire(*play_.player));
                renderer_.setDisplays(pcPlayerDisplays(*play_.player));
            } else {
                updateFreeFly(dt, in);
                if (!hud_) renderer_.setFire({});  // flying is the viewer's, not the game's: no HUD
                renderer_.setDisplays({});
            }
        }

        // The run-time objects' lights (the player's torch) as the last frame left them; while
        // flying they stay where the player is
        if (play_.player && !logos) {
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

        if (in.key('p') && !captureHeld_ && captureLeft_ == 0) startCapture();
        if (captureAt_ >= 0 && (runTime_ += dt) >= captureAt_) {  // ZD_CAPTURE=seconds
            captureAt_ = -1;
            startCapture();
        }

        captureHeld_ = in.key('p');
        dt_ = dt;
        clock_ += std::min(dt, 1.0f / 6.0f);  // the renderer's clamp
        {
            Gear::perf::Scope scope(Gear::perf::kSceneUpdate);
            renderer_.advance(dt);
        }

        // TIME's clamp
        {
            Gear::perf::Scope scope(Gear::perf::kParticles);
            particles_.update(std::min(dt, 1.0f / 6.0f));
        }

        {
            Gear::perf::Scope scope(Gear::perf::kSound);
            if (LyN::Sound::SoundWorld* const sound = sound_.get()) {
                // SLib's clocks (0x5C1EC0): the frame time is the game's (0x469930's cap), the wall-clock time between its updates the
                // real one (1/60 s on the first update): the music's fades and the start delays follow the real time of a long frame
                sound->update(gameDt(dt, !soundUpdated_), {camera_.position, camera_.forward(), {0, 0, 1}},
                              soundUpdated_ ? dt : 1.0f / 60.0f);
                soundUpdated_ = true;
            }
        }

        fps_ = dt > 0 ? fps_ * 0.9f + (1.0f / dt) * 0.1f : fps_;
        if (hud_ && hudPlays_) hud_->advance(dt);  // ZD_FIRE_PLAY: the movie's timelines run
    }

    // ZD_FIRE's player, drawn by the renderer; it advances only with ZD_FIRE_PLAY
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
    void setHud(LyN::FIRe::Player* player, bool plays) {
        hud_ = player;
        hudPlays_ = plays;
    }

    void render(void* commandBuffer, void* pass, u32 width, u32 height) override {
        renderer_.setDisplayGamma(play_.player ? play_.player->displayGamma() : 1.0f);
        stats_ = renderer_.encode(commandBuffer, pass, camera_, width, height);
        if (captureLeft_ > 0) captureFrame(commandBuffer, pass, width, height);
    }

    const char* status() override {
        if (playing_ && play_.player->puppetObject()) {
            const Host::Tools::PlayerSession& p = *play_.player;
            const Gear::Vec3 v = p.puppetDyn().speed();
            const Gear::Mat4& pm = p.puppetMatrix();
            const Gear::Vec3 feet{pm.at(0, 3), pm.at(1, 3), pm.at(2, 3)};
            const PlayerState st = p.state();

            // (the interactions' prompts are the HUD's, which FIRe draws)
            std::snprintf(
                status_, sizeof(status_),
                "%.0f fps · play · %.2f m/s · stamina %.0f%% · feet %.2f,%.2f,%.2f · pitch %.0f deg · fov %.1f deg · "
                "\\ flies · Esc pauses",
                fps_, std::sqrt(v.x * v.x + v.y * v.y), st.stamina * 100.0f, feet.x, feet.y, feet.z,
                st.pitch / kDegToRad, camera_.fovY / kDegToRad);

            return status_;
        }

        if (playing_) {
            std::snprintf(status_, sizeof(status_), "%.0f fps · play · loading", fps_);
            return status_;
        }

        // The camera as --camera takes it, so a view can be reproduced exactly.
        f32 yaw = std::fmod(camera_.yaw / kDegToRad, 360.0f);
        if (yaw < 0) yaw += 360.0f;
        const std::string sound = sound_ ? sound_->status() : "";
        const std::string& sectors = renderer_.sectorStatus();  // "sector SCT_Parc (3) · sees 4 of 21"
        std::snprintf(status_, sizeof(status_),
                      "%.0f fps · %u draws · camera %.1f,%.1f,%.1f,%.0f,%.0f · speed %.1f%s%s%s%s", fps_,
                      stats_.drawCalls, camera_.position.x, camera_.position.y, camera_.position.z, yaw,
                      camera_.pitch / kDegToRad, speed_, sectors.empty() ? "" : " · ", sectors.c_str(),
                      sound.empty() ? "" : " · ", sound.c_str());

        return status_;
    }

    bool escape() override {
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
        return playing_ && play_.player && cursorHeld_ && !Gear::switchGet("ZD_NO_MOUSE_CAPTURE");
    }

    // The view the frame renders, and whether it's the player's (the status overlay reads them)
    Host::Render::Camera& camera() { return camera_; }
    bool playing() const { return playing_; }

private:
    std::unique_ptr<LyN::BootEnvironment::BootSequence> startup_;
    bool retailBoot_ = false, frontEndStarted_ = false, frontEndFrameSeen_ = false;
    bool syncLoading_ = false;
    bool frontEscapeQueued_ = false;
    bool cursorHeld_ = false;  // the gamecode put the cursor at the window's centre in the last frame
    Host::App::MouseLog mouseLog_;  // ZD_MOUSE_LOG: the touch's state, and a line when it looks stuck
    u32 mouseLogFrame_ = 0;
    bool flyKeyHeld_ = false;
    LyN::FIRe::Player* hud_ = nullptr;
    bool hudPlays_ = false;
    Host::Overlay::StatusOverlay* statusOverlay_ = nullptr;

    void flyFromPlayer() {
        playing_ = false;
        camera_.look = camera_.up = {};
        camera_.fovY = freeFovY_;
    }

    void updateFreeFly(f32 dt, const Host::Platform::Input& in) {
        if (in.mouseDown) {
            camera_.yaw -= in.mouseDX * 0.004f;
            camera_.pitch -= in.mouseDY * 0.004f;
            camera_.pitch = std::fmax(-1.55f, std::fmin(1.55f, camera_.pitch));
        }

        if (in.scroll != 0) speed_ = std::fmax(0.5f, std::fmin(200.0f, speed_ * std::pow(1.05f, in.scroll)));
        f32 step = speed_ * dt * (in.shift ? 4.0f : 1.0f);
        Gear::Vec3 move;
        if (in.key('w')) move += camera_.forward();
        if (in.key('s')) move += camera_.forward() * -1.0f;
        if (in.key('d')) move += camera_.right();
        if (in.key('a')) move += camera_.right() * -1.0f;
        if (in.key('e')) move += Gear::Vec3{0, 0, 1};
        if (in.key('q')) move += Gear::Vec3{0, 0, -1};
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
            renderer_.setVisualItems(pcPlayerVisuals(*play_.player));
            renderer_.prepareVisualItems();
        }

        LOG_INFO(
            "play: W/A/S/D to move, hold Left Shift to run, mouse to look, F torch; Esc pauses, backslash flies, Enter drops the player at the camera");
    }

    Play& play_;
    bool playing_ = false, firstPlayFrame_ = false, enterHeld_ = false;
    f32 freeFovY_;

    // The capture key: the next kCaptureFrames frames as displayed (live_NNN.png) and, per frame,
    // the camera at full precision with the frame's dt and the clock after it (cameras.txt, which
    // --replay reads).
    static constexpr u32 kCaptureFrames = 30;

    void startCapture() {
        char stamp[32];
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

    void captureFrame(void* commandBuffer, void* pass, u32 width, u32 height) {
        const u32 i = kCaptureFrames - captureLeft_;
        char path[64];
        std::snprintf(path, sizeof(path), "/live_%03u.png", i);
        renderer_.captureOutput(commandBuffer, pass, captureDir_ + path);
        char line[256];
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

    f32 captureAt_ = Gear::switchGet("ZD_CAPTURE") ? f32(std::atof(Gear::switchGet("ZD_CAPTURE"))) : -1.0f,
        runTime_ = 0;
    u32 captureLeft_ = 0;
    bool captureHeld_ = false;
    std::string captureDir_;
    std::ofstream captureLog_;
    f32 dt_ = 0, clock_ = 0;

    f32 spawnZ_ = 0;
    const void* spawnActor_ = nullptr;  // the actor spawnZ_ was taken for
    bool fallWarned_ = false;

    Host::Render::Renderer& renderer_;
    LyN::Particles::ParticleWorld& particles_;
    Host::Render::Camera camera_;
    Host::Render::FrameStats stats_;

    // The sound world heard: the owner's, read each time, as an area change replaces it (the level state's commit can come
    // inside the constructor's startPlay, before the owner has the viewer to tell)
    const std::unique_ptr<LyN::Sound::SoundWorld>& sound_;
    bool soundUpdated_ = false;  // SLib has had its first update
    f32 speed_ = 6.0f;
    f32 fps_ = 0;
    char status_[384] = {};
};

}  // namespace

int viewerMain(int argc, char** argv, const char* windowTitle) {
    // The benchmark runs' memory attribution (Host/App/bench_stats.h): the large blocks that stay, by call stack
    if (Gear::switchGet("ZD_BENCH_LARGE")) Host::App::Bench::startLargeTracking();
    Host::Overlay::StatusOverlay statusOverlay;  // ZD_OVERLAY: text over the frame, off without it
    Host::DebugFeatures::DebugFeatures debugFeatures;  // ZD_DEBUG: prints which features are on

    // The plain boot (no options, as the Finder launches the app): the only run that may ask for
    // the Data folder with a picker (App/data_folder.h)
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
    f32 frontEndPlayDt = 1.0f / 60.0f;  // --front-end-play-dt: the frames' time (the live loop's varies)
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
    u32 frontEndPlayUntilFrames = 3600;
    Gear::Vec3 frontEndPointer{0.5f, 0.5f, 0};  // normalized pointer for the menu capture fixture
    bool allSlots = false;
    bool listWogs = false;
    std::string listFilter;
    u32 frames = 1;
    f32 startTime = -1;  // --time: seconds of game time to run before the screenshot
    f32 bootTime = -1;  // --boot-time: inspect the EXE BootSequence at a fixed time
    f32 fovDeg = 0;  // --fov: the vertical field of view (default Camera::fovY)
    u32 width = 1600, height = 900;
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
    f32 pafDamage = 0, pafPeriod = 0;
    i32 pafF2C = 0;  // --play-paf's optional 4th: the paf's +0x2C (the vomit screen)
    f32 pafFrom = NAN;  // --play-paf's optional 5th: where it comes from, degrees (0 front, 90 right, 180 behind)
    u32 pafCount = 0;  // --play-paf-count N (the headless mode's --paf-count; 0: unlimited)

    // --local-second N (the headless mode's); without it, the clock's second in play, as the game reads it
    // (the characters manager's reseed, 0x102BD840), and 0 offscreen (--screenshot, --replay), so a
    // render is reproducible
    i32 localSecond = 0;
    bool localSecondGiven = false;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                LOG_ERROR("%s needs a value", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--data")
            dataArg = value();
        else if (a == "--worlog") {
            worLog = value();
            worLogProvided = true;
        } else if (a == "--map")
            mapPart = value();
        else if (a == "--wog")
            wogArg = value();
        else if (a == "--all-slots")
            allSlots = true;  // the state's later slots too (docs/levels.md, Streaming)
        else if (a == "--list-wogs") {  // optional filter text
            listWogs = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') listFilter = argv[++i];
        } else if (a == "--screenshot")
            screenshot = value();
        else if (a == "--front-end-screen")
            frontEndScreen = value();
        else if (a == "--front-end-play")
            frontEndPlay = value();
        else if (a == "--front-end-play-shots")
            frontEndPlayShots = u32(std::max(1, std::atoi(value().c_str())));
        else if (a == "--front-end-play-dt")
            frontEndPlayDt = std::max(0.001f, f32(std::atof(value().c_str())));
        else if (a == "--front-end-play-logos")
            frontEndPlayLogos = true;
        else if (a == "--front-end-play-stalls")
            frontEndPlayStalls = true;
        else if (a == "--bench")
            benchWarmup = std::max(0, std::atoi(value().c_str()));
        else if (a == "--bench-alloc-sites")
            benchAllocSites = true;
        else if (a == "--front-end-play-async")
            frontEndPlayAsync = true;
        else if (a == "--front-end-play-sounds")
            frontEndPlaySounds = true;
        else if (a == "--front-end-play-fire")
            frontEndPlayFire = true;
        else if (a == "--front-end-play-wall-dt")
            frontEndPlayWallDt = true;
        else if (a == "--front-end-play-flow")
            frontEndPlayFlow = true;
        else if (a == "--front-end-play-puppet")
            frontEndPlayPuppet = true;
        else if (a == "--front-end-play-live-sounds")
            frontEndPlayLive = true;
        else if (a == "--front-end-play-until")
            frontEndPlayUntil = value();
        else if (a == "--front-end-play-until-frames")
            frontEndPlayUntilFrames = u32(std::max(0, std::atoi(value().c_str())));
        else if (a == "--front-end-pointer") {
            if (std::sscanf(value().c_str(), "%f,%f", &frontEndPointer.x, &frontEndPointer.y) != 2 ||
                !(frontEndPointer.x >= 0 && frontEndPointer.x <= 1 && frontEndPointer.y >= 0 &&
                  frontEndPointer.y <= 1)) {
                LOG_ERROR("--front-end-pointer needs normalized x,y in [0,1]");
                return 2;
            }
        } else if (a == "--str-test")
            strTest = value();  // renderer fixture: text through FONTS.mat/FOD
        else if (a == "--display") {
            const std::string v = value();
            if (v != "0" && v != "1" && v != "2") {
                LOG_ERROR("--display wants 0, 1 or 2");
                return 2;
            }

            captureDisplay = u32(v[0] - '0');
        } else if (a == "--camera")
            cameraArg = value();
        else if (a == "--path")
            pathArg = value();  // "x,y,z,yaw,pitch;x,y,z,yaw,pitch": a camera move over --frames
        else if (a == "--replay")
            replayArg = value();  // a capture's cameras.txt (the P key)
        else if (a == "--fov")
            fovDeg = f32(std::atof(value().c_str()));  // vertical, to match a capture
        else if (a == "--frames")
            frames = u32(std::max(1, std::atoi(value().c_str())));
        else if (a == "--time")
            startTime = f32(std::atof(value().c_str()));
        else if (a == "--boot-time")
            bootTime = f32(std::atof(value().c_str()));
        else if (a == "--size")
            std::sscanf(value().c_str(), "%ux%u", &width, &height);
        else if (a == "--play")
            play = true;
        else if (a == "--play-input")
            playInput = value();
        else if (a == "--play-shots")
            playShots = u32(std::max(1, std::atoi(value().c_str())));
        else if (a == "--play-history")
            playHistory = u32(std::max(1, std::atoi(value().c_str())));
        else if (a == "--play-start")
            playStart = value();
        else if (a == "--play-teleport" || a == "--play-fly-to") {
            PlayTeleport t{};
            if (std::sscanf(value().c_str(), "%f,%f,%f,%f,%f", &t.time, &t.x, &t.y, &t.z, &t.yaw) != 5) {
                LOG_ERROR("--play-teleport needs T,x,y,z,yawDeg");
                return 2;
            }

            t.camera = a == "--play-fly-to";
            playTeleports.push_back(t);
        } else if (a == "--play-load") {
            PlayLoad l{};
            const std::string v = value();
            const size_t comma = v.find(',');

            if (comma == std::string::npos) {
                LOG_ERROR("--play-load needs T,level state");
                return 2;
            }

            l.time = std::strtof(v.c_str(), nullptr);
            l.state = v.substr(comma + 1);
            playLoads.push_back(l);
        } else if (a == "--front-end-play-area-change") {
            PlayAreaChange c{};
            const std::string v = value();
            const size_t first = v.find(','), second = v.rfind(',');

            if (first == std::string::npos || second == first) {
                LOG_ERROR("--front-end-play-area-change needs FRAME,STATE,MAP");
                return 2;
            }

            c.frame = u32(std::strtoul(v.c_str(), nullptr, 10));
            c.state = v.substr(first + 1, second - first - 1);
            c.map = i32(std::strtol(v.c_str() + second + 1, nullptr, 10));
            playAreaChanges.push_back(c);
        } else if (a == "--front-end-play-bed") {
            PlayBed b{};
            const std::string v = value();
            const size_t comma = v.find(',');

            if (comma == std::string::npos) {
                LOG_ERROR("--front-end-play-bed needs FRAME,OBJECT");
                return 2;
            }

            b.frame = u32(std::strtoul(v.c_str(), nullptr, 10));
            b.object = v.substr(comma + 1);
            playBeds.push_back(b);
        } else if (a == "--play-give")
            playGive = value();
        else if (a == "--play-weather") {
            playWeather = std::atoi(value().c_str());
            if (playWeather < 0 || playWeather > 2) LOG_ERROR("--play-weather needs 0, 1 or 2");
        } else if (a == "--play-give-item") {
            i32 type = 0, count = 1;
            if (std::sscanf(value().c_str(), "%d,%d", &type, &count) < 1)
                LOG_ERROR("--play-give-item needs type,count");
            playGiveItems.emplace_back(type, count);
        } else if (a == "--play-drc-level")
            playDrcLevel = std::atoi(value().c_str());
        else if (a == "--play-shortcut")
            playShortcuts.push_back(std::atoi(value().c_str()));
        else if (a == "--play-mission") {
            static const char* const kActions[] = {"activate", "validate", "silence", "osilence", "reset"};
            char action[16] = {};
            std::array<i32, 3> m{-1, 0, 0};

            if (std::sscanf(value().c_str(), "%15[a-z],%d,%d", action, &m[1], &m[2]) == 3)
                for (i32 k = 0; k < 5; k++)
                    if (std::string(action) == kActions[k]) m[0] = k;
            if (m[0] < 0)
                LOG_ERROR("--play-mission needs ACTION,M,O (activate, validate, silence, osilence or reset)");
            else
                playMissions.push_back(m);
        } else if (a == "--play-profile")
            playProfile = value();
        else if (a == "--play-continue")
            playContinue = u32(std::max(0, std::atoi(value().c_str())));
        else if (a == "--play-torch-full")
            playTorchFull = true;
        else if (a == "--play-opening")
            playOpening = true;
        else if (a == "--play-generator")
            playGenerator = true;
        else if (a == "--play-omniscient")
            playOmniscient = value();
        else if (a == "--play-camera")
            playCameraArg = value();
        else if (a == "--play-zpaf")
            playZpaf.push_back(value());
        else if (a == "--play-zplace")
            playZplace.push_back(value());
        else if (a == "--play-zevolved")
            playZevolved.push_back(value());
        else if (a == "--play-zapply")
            playZapply.push_back(value());
        else if (a == "--play-obj-apply")
            playObjApply.push_back(value());
        else if (a == "--play-light")
            playLights.push_back(value());
        else if (a == "--play-event")
            playEvents.push_back(value());
        else if (a == "--play-activator")
            playActivators.push_back(value());
        else if (a == "--play-matanim")
            playMatAnim.push_back(value());
        else if (a == "--play-paf") {
            if (std::sscanf(value().c_str(), "%i,%f,%f,%i,%f", reinterpret_cast<int*>(&pafType), &pafDamage, &pafPeriod,
                            &pafF2C, &pafFrom) < 3 ||
                !(0.0f < pafPeriod)) {
                LOG_ERROR("--play-paf wants type,damage,period[,f2C[,fromDegrees]]");
                return 2;
            }
        } else if (a == "--play-paf-count") {
            pafCount = u32(std::strtoul(value().c_str(), nullptr, 0));
        } else if (a == "--local-second") {
            localSecond = std::atoi(value().c_str());
            localSecondGiven = true;
        } else if (a.rfind("--", 0) == 0) {
            LOG_ERROR("unknown option %s", a.c_str());
            return 2;
        } else {
            char* end = nullptr;
            u32 key = u32(std::strtoul(a.c_str(), &end, 16));
            if (a.empty() || *end != 0) {
                LOG_ERROR("not a world key: %s", a.c_str());
                return 2;
            }

            worlds.push_back(key);
        }
    }

    if (captureDisplay && (!play || screenshot.empty())) {
        LOG_ERROR("--display 1/2 requires --play and --screenshot");
        return 2;
    }

    // --replay: a live capture's frames (the P key's cameras.txt), rendered offscreen at its size
    // and field of view with its frame times, into replay_NNN.png next to it (or --screenshot's stem)
    struct ReplayFrame {
        f32 pose[5];
        f32 dt, clock;
    };

    std::vector<ReplayFrame> replay;
    if (!replayArg.empty()) {
        std::ifstream in(replayArg);
        std::string line;
        while (std::getline(in, line)) {
            ReplayFrame f{};
            if (std::sscanf(line.c_str(), "# size %ux%u fov %f", &width, &height, &fovDeg) == 3) continue;
            if (std::sscanf(line.c_str(), "%f,%f,%f,%f,%f %f %f", &f.pose[0], &f.pose[1], &f.pose[2], &f.pose[3],
                            &f.pose[4], &f.dt, &f.clock) == 7)
                replay.push_back(f);
        }

        if (replay.empty()) {
            LOG_ERROR("--replay: no frames in %s", replayArg.c_str());
            return 2;
        }

        if (screenshot.empty()) screenshot = (std::filesystem::path(replayArg).parent_path() / "replay.png").string();
        if (startTime < 0) startTime = replay[0].clock;  // the clocks as the first frame saw them
    }

    const Host::App::DataPrompt dataPrompt = plainBoot ? Host::App::DataPrompt::picker : Host::App::DataPrompt::never;
    dataDir = Host::App::findDataFolder(dataArg, dataPrompt);
    if (dataDir.empty()) return 1;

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

    LyN::BigFile::Library library(dataDir);
    LOG_INFO("%zu archives, %zu keys", library.archiveCount(), library.keyCount());
    if (listWogs) {
        // Every level state (.wog), with how many worlds it loads (docs/levels.md explains the names)
        auto lower = [](std::string s) {
            for (char& c : s) c = char(std::tolower(u8(c)));
            return s;
        };

        std::vector<std::pair<std::string, u32>> wogs;
        for (const auto& archive : library.archives())
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                const std::string name = lower(e.name);
                if (name.size() > 4 && name.compare(name.size() - 4, 4, ".wog") == 0 &&
                    (listFilter.empty() || name.find(lower(listFilter)) != std::string::npos))
                    wogs.push_back({e.name.substr(0, e.name.size() - 4), e.key});
            }
        std::sort(wogs.begin(), wogs.end());
        wogs.erase(std::unique(wogs.begin(), wogs.end()), wogs.end());
        for (const auto& [name, key] : wogs) {
            const std::vector<u32> keys = LyN::World::worldsToLoad(library, key);
            std::printf("%-55s %3zu worlds\n", name.c_str(), keys.size());
            if (lower(name) == lower(listFilter))  // an exact name: its worlds too
                for (u32 w : keys) std::printf("    %08X %s\n", w, library.nameOf(w).c_str());
        }

        return 0;
    }

    if (bootTime >= 0) {
        if (screenshot.empty() || !worlds.empty() || !wogArg.empty() || !mapPart.empty()) {
            LOG_ERROR("--boot-time needs --screenshot and no world selection");
            return 2;
        }

        LyN::K3D::Assets bootAssets(library);
        LyN::K3D::Scene bootScene;
        void* bootDevice = Host::Platform::createMetalDevice();
        Host::Render::Renderer bootRenderer(bootDevice, (Host::App::resourcesDir() / "shaders").string());

        bootRenderer.setScene(bootScene, bootAssets);
        LyN::BootEnvironment::BootSequence startup(library);
        constexpr f32 tick = 1.0f / 60.0f;
        for (f32 at = 0; at < bootTime && !startup.done(); at += tick) startup.update(std::min(tick, bootTime - at));
        if (const LyN::Bink::Frame* frame = startup.frame()) bootRenderer.setEventVideoFrames({{0, 0, true, frame}});
        bootRenderer.setBootImage(startup.imageKey(), startup.imageAlpha());
        Host::Render::Camera bootCamera;
        const bool ok = bootRenderer.renderToPng(bootCamera, width, height, screenshot);
        LOG_INFO("BootSequence entry %zu, %.2f seconds: %s", startup.entry(), bootTime,
                 ok ? screenshot.c_str() : "render failed");

        return ok ? 0 : 1;
    }

    u32 bootState = 0;  // the level state the boot loaded (the loader's current state)
    std::vector<u32> stateWorlds;  // its slot-0 worlds
    if (!wogArg.empty()) {
        // A level state (.wog world group), by key or name: the worlds the game loads for it.
        u32 key = 0;
        char* end = nullptr;
        u32 asKey = u32(std::strtoul(wogArg.c_str(), &end, 16));

        if (end && *end == 0 && library.find(asKey)) key = asKey;
        if (!key) key = findByName(library, wogArg, ".wog");
        if (!key) {
            LOG_ERROR("--wog \"%s\": no such world group", wogArg.c_str());
            return 2;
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
        return 2;
    }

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

    void* device = Host::Platform::createMetalDevice();
    Host::Render::Renderer renderer(device, (Host::App::resourcesDir() / "shaders").string());
    renderer.setScene(scene, assets);
    if (!strTest.empty()) {
        const auto fontBytes = library.read(0xDB0110E3u);  // shipped FONTS.mat
        if (!fontBytes) throw Gear::LoadError("STR test: FONTS.mat missing");
        const std::vector<u32> submaterials = LyN::K3D::parseMaterialList(LyN::Resource::Resource(*fontBytes));
        static const int fontIdentity = 0;
        LyN::Strings::system().selectMaterial(&fontIdentity, LyN::Strings::materialSources(library, submaterials));
        std::u16string wide;
        for (unsigned char c : strTest) wide.push_back(char16_t(c));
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
        for (u32 w : worlds)
            for (auto& m : LyN::NavigationModifier::Modifier::loadWorld(library, w, navEditor))
                navModifiers.push_back(std::move(m));
        std::vector<Gear::Vec3> pathPoints;
        if (const char* spec = Gear::switchGet("ZD_NAV_PATH")) {
            navigation::PathRequest req;
            if (std::sscanf(spec, "%f,%f,%f:%f,%f,%f", &req.start.x, &req.start.y, &req.start.z, &req.dest.x,
                            &req.dest.y, &req.dest.z) == 6) {
                req.radius = 0.5f;
                req.layer = u8(std::max(0, std::atoi(layerText)));
                navigation::Path* path = navigation.pathNew();
                const i32 code = path->compute(&req);
                navigation::PathPoint pt;

                for (bool ok = path->pointFirst(&pt); ok; ok = path->pointNext(&pt)) pathPoints.push_back(pt.pos);
                LOG_INFO("ZD_NAV_PATH: code %d, %zu points, %.3f m", code, pathPoints.size(), path->lengthGet());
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
    camera.position = scene.focus + Gear::Vec3{-8, -8, 4};
    camera.yaw = std::atan2(scene.focus.y - camera.position.y, scene.focus.x - camera.position.x);
    camera.pitch = -0.3f;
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
        if (std::sscanf(playStart.c_str(), "%f,%f,%f,%f", &x, &y, &z, &yaw) == 4) {
            // The feet at the point, the sight (Y) at the yaw, Z up
            const f32 c = std::cos(yaw * 0.017453292f), sn = std::sin(yaw * 0.017453292f);
            const Gear::Vec3 axes[3] = {{sn, -c, 0}, {c, sn, 0}, {0, 0, 1}};
            for (int col = 0; col < 3; col++) {
                playState.start.at(0, col) = axes[col].x;
                playState.start.at(1, col) = axes[col].y;
                playState.start.at(2, col) = axes[col].z;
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
        playState.player->setLevelChanged([&](const LyN::K3D::Scene& s, LyN::CollisionObject::World&) {
            renderer.setScene(s, assets);
            particles = LyN::Particles::ParticleWorld(s, assets);
            renderer.setParticles(&particles, assets);
        });

        if (!Gear::switchGet("ZD_NO_SCENE_PREWARM") &&
            (screenshot.empty() || Gear::switchGet("ZD_ASYNC_LOADING") || frontEndPlayAsync))
            playState.player->setLevelPrepared([&](const LyN::K3D::Scene& s, u64 generation) {
                return renderer.prepareSceneResources(s, assets, generation);
            });
    } catch (const std::exception& e) {
        LOG_ERROR("play mode unavailable: %s", e.what());
    }

    if (playInput.empty())
        if (const char* s = Gear::switchGet("ZD_PLAY_INPUT")) playInput = s;
    playState.scripted = !playInput.empty();
    debugFeatures.attach(&renderer, [&playState] { return playState.player.get(); });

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

    if (!screenshot.empty() && frontEndPlay.empty()) {
        if (!frontEndScreen.empty()) {
            if (!playState.player ||
                (frontEndScreen != "start" && frontEndScreen != "main" && frontEndScreen != "slots" &&
                 frontEndScreen != "options" && frontEndScreen != "controller" && frontEndScreen != "controls" &&
                 frontEndScreen != "keyboard" && frontEndScreen != "remap" && frontEndScreen != "display" &&
                 frontEndScreen != "sound" && frontEndScreen != "language" && frontEndScreen != "credits")) {
                LOG_ERROR("--front-end-screen needs a menu page and the gamecode");
                return 2;
            }

            Host::Tools::PlayerSession& player = *playState.player;
            player.fireUseEngineClock(true);
            player.startFrontEnd();
            const bool category = frontEndScreen != "start" && frontEndScreen != "main" && frontEndScreen != "slots" &&
                                  frontEndScreen != "options";
            const i32 categoryRow = frontEndScreen == "controller"                              ? 0
                                    : frontEndScreen == "controls"                              ? 1
                                    : frontEndScreen == "keyboard" || frontEndScreen == "remap" ? 2
                                    : frontEndScreen == "display"                               ? 3
                                    : frontEndScreen == "sound"                                 ? 4
                                    : frontEndScreen == "language"                              ? 5
                                                                                                : 7;
            const u32 enterCategory = 80 + 15 * u32(categoryRow);
            const u32 stop = frontEndScreen == "start"     ? 24
                             : frontEndScreen == "main"    ? 120
                             : frontEndScreen == "slots"   ? 80
                             : frontEndScreen == "options" ? 90
                             : frontEndScreen == "remap"   ? enterCategory + 75
                             : frontEndScreen == "credits" ? enterCategory + 600
                                                           : enterCategory + 35;

            for (u32 frame = 1; frame <= stop; ++frame) {
                LyN::Input::Input input;
                input.pointerX = frontEndPointer.x;
                input.pointerY = frontEndPointer.y;
                if (frontEndScreen != "start") input.vk[0x0D] = frame == 30;
                if (frontEndScreen == "slots") input.vk[0x0D] = frame == 60 || frame == 30;
                if (frontEndScreen == "options" || category) {
                    input.vk[0x28] = frame == 50;
                    for (i32 row = 0; row < categoryRow && category; ++row)
                        if (frame == 80 + 15 * u32(row)) input.vk[0x28] = true;
                    input.vk[0x0D] = frame == 30 || frame == 65 || (category && frame == enterCategory) ||
                                     (frontEndScreen == "remap" && frame == enterCategory + 45);
                    if (frontEndScreen == "remap")
                        input.vk[0x28] = input.vk[0x28] || frame == enterCategory + 20 || frame == enterCategory + 35;
                }

                player.frontEndFrame(1.0f / 60.0f, input);
                renderer.advance(1.0f / 60.0f);
                particles.update(1.0f / 60.0f);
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
        const f32 runFor = startTime >= 0 ? startTime : 10.0f;
        for (f32 t = 0; t + 1e-4f < runFor; t += 1.0f / 30.0f) {
            renderer.advance(std::min(1.0f / 30.0f, runFor - t));
            particles.update(std::min(1.0f / 30.0f, runFor - t));
        }

        LOG_INFO("ran %.1f s of game time: %zu particles", runFor, particles.particleCount());
        if (Gear::switchGet("ZD_LIST_PARTICLES")) {  // every running system and its emitters
            for (const LyN::Particles::ParticleSystem& s : particles.systems()) {
                LOG_INFO("%s (%s) at %.1f %.1f %.1f", library.nameOf(s.objectKey).c_str(),
                         library.nameOf(s.parKey).c_str(), s.position.x, s.position.y, s.position.z);
                for (const LyN::Particles::Emitter& e : s.emitters) {
                    // how far the particles are from the object: median and farthest
                    std::vector<f32> dist;
                    for (const LyN::Particles::Particle& p : e.particles)
                        dist.push_back(Gear::length(p.pos - e.objectPos));
                    std::sort(dist.begin(), dist.end());
                    LOG_INFO(
                        "  %-40s %4zu/%-4u particles, state %d, %.1f/s, life %.1f-%.1f s, shape %d.%d, speed type %u, "
                        "orientation %u, material %s, %.2f / %.2f m out",
                        library.nameOf(e.element.pamKey).c_str(), e.particles.size(), e.capacity, e.state,
                        e.def->nbPerSec * e.element.freqFactor, e.def->phases[0].timeMin, e.def->phases[0].timeMax,
                        e.def->shape, e.def->shapeMode, e.def->speedType, e.def->orientation,
                        library.nameOf(e.materialKey).c_str(), dist.empty() ? 0.0f : dist[dist.size() / 2],
                        dist.empty() ? 0.0f : dist.back());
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
            } catch (const std::exception& e) {
                LOG_ERROR("play: %s", e.what());
                return 1;
            }

            Host::Tools::PlayerSession& player = *playState.player;

            // getTimer from the engine's clock, so the HUD's tweens repeat (docs/deviations.md T33)
            player.fireUseEngineClock(true);

            // The session until play (--play-zplace / --play-zapply before its first frame, --play-give at play)
            if (!startSession(playState, camera)) return 1;
            const f32 dt = 1.0f / 60.0f;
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
            for (const std::string& v : playZpaf) {
                ZPaf z;
                std::sscanf(v.c_str(), "%i,%f,%i,%i,%f,%f,%i", reinterpret_cast<int*>(&z.type), &z.damage, &z.weapon,
                            &z.part, &z.start, &z.period, &z.count);
                zpafs.push_back(z);
            }

            // --play-matanim target,channel,on,start (target zombie, weapon or arms; any number): before the frame
            struct MatAnimSwitch {
                i32 target = -1, channel = 0, on = 0;
                f32 start = 0;
            };

            std::vector<MatAnimSwitch> matSwitches;
            for (const std::string& v : playMatAnim) {
                char target[16] = {};
                MatAnimSwitch ms;
                if (std::sscanf(v.c_str(), "%15[a-z],%i,%i,%f", target, &ms.channel, &ms.on, &ms.start) == 4) {
                    const std::string t = target;
                    ms.target = t == "zombie" ? 0 : t == "weapon" ? 1 : t == "arms" ? 2 : -1;
                }

                if (ms.target < 0) {
                    LOG_ERROR("--play-matanim wants target,channel,on,start (target zombie, weapon or arms)");
                    continue;
                }

                matSwitches.push_back(ms);
            }

            // One frame of the player, the renderer's clocks keeping pace
            auto playFrame = [&]() {
                for (const PlayTeleport& t : playTeleports)
                    if (played == size_t(std::lround(t.time / dt))) {
                        const f32 c = std::cos(t.yaw * kDegToRad), sn = std::sin(t.yaw * kDegToRad);
                        Gear::Mat4 m = Gear::Mat4::identity();
                        const Gear::Vec3 axes[3] = {{sn, -c, 0}, {c, sn, 0}, {0, 0, 1}};

                        for (int col = 0; col < 3; col++) {
                            m.at(0, col) = axes[col].x;
                            m.at(1, col) = axes[col].y;
                            m.at(2, col) = axes[col].z;
                        }

                        m.at(0, 3) = t.x;
                        m.at(1, 3) = t.y;
                        m.at(2, 3) = t.z;
                        if (t.camera) {
                            Host::Render::Camera target;
                            target.position = {t.x, t.y, t.z};
                            target.yaw = t.yaw * kDegToRad;
                            placePlayerAtCamera(player, target);
                            const Gear::Mat4& feet = player.puppetMatrix();
                            LOG_INFO("play: fly-to camera %.3f,%.3f,%.3f feet %.3f,%.3f,%.3f", t.x, t.y, t.z,
                                     feet.at(0, 3), feet.at(1, 3), feet.at(2, 3));
                        } else {
                            player.teleport(m);
                        }
                    }
                if (pafEvery && played > 0 && played % pafEvery == 0 && (!pafCount || pafSent < pafCount)) {
                    player.playerPaf(pafType, pafDamage, pafF2C, pafFrom);
                    pafSent++;
                }

                for (const ZPaf& z : zpafs)
                    for (i32 k = 0; k < z.count; k++)
                        if (played == size_t(std::lround((z.start + f32(k) * z.period) / dt)))
                            player.zombiePaf(z.type, z.damage, z.weapon, z.part);
                for (const MatAnimSwitch& ms : matSwitches)
                    if (played == size_t(std::lround(ms.start / dt))) {
                        const i32 n = player.matAnimChannelSet(ms.target, ms.channel, ms.on != 0);
                        LOG_INFO("matanim %s channel 0x%X %s: %d levels",
                                 ms.target == 0   ? "zombie"
                                 : ms.target == 1 ? "weapon"
                                                  : "arms",
                                 ms.channel, ms.on ? "on" : "off", n);
                    }
                player.frame(dt, *inputs[played++]);

                // --play-omniscient: each matching spawner's zombie made omniscient once it lives
                if (!playOmniscient.empty())
                    for (const ZombieState& z : player.zombies()) {
                        if (!z.actor || omniscientDone.count(z.spawner)) continue;
                        if (library.nameOf(LyN::Objects::GameObject::from(z.spawner)->key()).find(playOmniscient) ==
                            std::string::npos)
                            continue;
                        if (player.zombieOmniscient(z.spawner)) omniscientDone.insert(z.spawner);
                    }
                renderer.advance(dt);
                if (particles.hasAttachedObjects()) {
                    placementsNow = player.placements();
                    particles.placeObjects(placementsNow);
                }

                particles.prepare(player.sectorGate());  // the object pass's preparation (0x63B9C0), before the render
                particles.update(dt);
                if (log && player.puppetObject()) {
                    const Gear::Vec3 v = player.puppetDyn().speed();
                    const Gear::Mat4& pm = player.puppetMatrix();
                    const Gear::Vec3 feet{pm.at(0, 3), pm.at(1, 3), pm.at(2, 3)};
                    const Host::Render::Camera c = playerCamera(player);

                    LOG_INFO(
                        "play %4zu: speed %.4f feet %.4f,%.4f,%.4f eye %.4f,%.4f,%.4f yaw %.3f pitch %.4f fov %.3f",
                        played, std::sqrt(v.x * v.x + v.y * v.y), feet.x, feet.y, feet.z, c.position.x, c.position.y,
                        c.position.z, c.yaw / kDegToRad, player.state().pitch, c.fovY / kDegToRad);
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
                const std::string stem =
                    screenshot.size() > 4 ? screenshot.substr(0, screenshot.size() - 4) : screenshot;
                std::vector<Host::Render::Camera> shots;
                std::vector<std::string> paths;

                for (size_t i = 0; i <= inputs.size(); i += playShots) {
                    shots.push_back(pcPlayerCamera(player, captureDisplay == 2 ? 0 : captureDisplay));
                    char path[1024];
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
                // The last K frames rendered, as the window would: the first K-1 are drawn and let go (no paths), so the post
                // chain's history (the remanence's accumulation buffer) is what K frames of the run make it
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
            const std::string stem = screenshot.size() > 4 ? screenshot.substr(0, screenshot.size() - 4) : screenshot;
            std::vector<Host::Render::Camera> cams;
            std::vector<std::string> paths;

            for (size_t i = 0; i < replay.size(); i++) {
                const ReplayFrame& f = replay[i];
                camera.position = {f.pose[0], f.pose[1], f.pose[2]};
                camera.yaw = f.pose[3] * kDegToRad;
                camera.pitch = f.pose[4] * kDegToRad;
                cams.push_back(camera);
                char path[1024];
                std::snprintf(path, sizeof(path), "%s_%03zu.png", stem.c_str(), i);
                paths.push_back(path);
            }

            auto tick = [&](size_t i) {
                if (i == 0) return;
                renderer.advance(replay[i].dt);
                particles.update(std::min(replay[i].dt, 1.0f / 6.0f));
            };

            if (!renderer.renderSequenceToPngs(cams, width, height, paths, tick)) return 1;
            LOG_INFO("wrote %zu frames to %s_NNN.png", replay.size(), stem.c_str());
            return 0;
        }

        if (!pathArg.empty()) {
            // --path: the camera moves from the first pose to the second over the frames, one
            // frame each, and every frame is written (out.png -> out_000.png, ...), for problems
            // that only show while the camera moves (the renderer keeps its state between frames)
            f32 p[2][5] = {};
            const size_t semi = pathArg.find(';');
            if (semi == std::string::npos ||
                std::sscanf(pathArg.c_str(), "%f,%f,%f,%f,%f", &p[0][0], &p[0][1], &p[0][2], &p[0][3], &p[0][4]) != 5 ||
                std::sscanf(pathArg.c_str() + semi + 1, "%f,%f,%f,%f,%f", &p[1][0], &p[1][1], &p[1][2], &p[1][3],
                            &p[1][4]) != 5) {
                LOG_ERROR("--path wants \"x,y,z,yaw,pitch;x,y,z,yaw,pitch\"");
                return 2;
            }

            const std::string stem = screenshot.size() > 4 ? screenshot.substr(0, screenshot.size() - 4) : screenshot;
            std::vector<Host::Render::Camera> cams;
            std::vector<std::string> paths;

            for (u32 i = 0; i < frames; i++) {
                const f32 t = frames > 1 ? f32(i) / f32(frames - 1) : 0.0f;
                auto mix = [&](int k) { return p[0][k] + (p[1][k] - p[0][k]) * t; };
                camera.position = {mix(0), mix(1), mix(2)};
                camera.yaw = mix(3) * kDegToRad;
                camera.pitch = mix(4) * kDegToRad;
                cams.push_back(camera);
                char path[1024];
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
                    renderer.advance(1.0f / 60.0f);
                    particles.update(1.0f / 60.0f);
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

    if (!Gear::switchGet("ZD_NO_SOUND")) {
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
            // (Sound/SLib/SLibMixer.h); a run with no device keeps the mixer's own-thread calls
            system->mixer().setRenderOnAudioThread(true);
            audio = Host::Platform::AudioOutput::open(system->outputRate(),
                                                      [system](f32* out, u32 n) { system->render(out, n); });
            if (!audio) {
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
    // SNL modifier destroys its instances when its object goes (Sound/Snl/SnlModifier.h): they forget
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
        playState.player->setLevelChanged([&](const LyN::K3D::Scene& s, LyN::CollisionObject::World& c) {
            renderer.setScene(s, assets);
            particles = LyN::Particles::ParticleWorld(s, assets);
            renderer.setParticles(&particles, assets);
            statusOverlay.setLevel(library.nameOf(playState.player->levelState()));

            // The debug displays keep what they were made of: point them at the committed world
            if (Gear::switchGet("ZD_SHOW_COLLISION")) renderer.setCollision(&c);
            if (Gear::switchGet("ZD_SHOW_NAVMESH")) {
                renderer.setNavMesh(nullptr, {});
                renderer.setNavMesh(&playState.player->navigation().meshes(), {});
            }

            if (soundSystem) {
                auto next = std::make_unique<LyN::Sound::SoundWorld>(*soundSystem, s);
                next->takeRetainedFrom(*soundWorld);
                soundWorld = std::move(next);  // stops only the old world's dropped sources
                soundWorld->activate();  // old destructor cleared the field callback
                playState.player->setSoundWorld(soundWorld.get());
            }
        });
    Viewer viewer(renderer, particles, camera, soundWorld, playState, play,
                  !frontEndPlay.empty() && !frontEndPlayAsync);
    if (retailBoot && playState.player)
        viewer.setRetailBoot(library, soundSystem ? &soundSystem->mixer() : nullptr,
                             frontEndPlay.empty() || frontEndPlayLogos);

    if (!frontEndPlay.empty()) {
        // --front-end-play: the live loop's frames (Viewer::update) at 60 Hz with the script's input,
        // the audio pulled and dropped; the flow's states and the window's view printed as they change
        std::vector<LyN::Input::Input> inputs;
        try {
            if (!playState.player) throw Gear::LoadError("the gamecode library isn't loaded");
            for (const Host::Tools::InputStep& step : Host::Tools::loadInputScript(frontEndPlay))
                for (u32 i = 0; i < step.frames; ++i) inputs.push_back(step.input);
            if (inputs.empty()) throw Gear::LoadError("the script has no frames");
        } catch (const std::exception& e) {
            LOG_ERROR("--front-end-play: %s", e.what());
            return 2;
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
                    for (const std::string& x : args) std::printf(" |%s", x.c_str());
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
            const LyN::Input::Input& s = inputs[std::min<size_t>(frame, inputs.size()) - 1];
            Host::Platform::Input in;
            for (size_t k = 0; k < 256; ++k) in.vk[k] = s.vk[k];
            in.mouseButtons = s.mouseButtons;
            in.rawMouseX = s.mouseX;
            in.rawMouseY = s.mouseY;
            in.pointerX = s.pointerX;
            in.pointerY = s.pointerY;
            in.scroll = f32(s.wheel) / 120.0f;
            for (int k = 0; k < 4; ++k) in.pads[k] = s.pads[k];
            in.windowActive = s.windowActive;
            const auto updateStart = std::chrono::steady_clock::now();
            if (frontEndPlayWallDt) {  // (the window's: the time since the last frame, 0 on the first)
                const auto now = std::chrono::steady_clock::now();
                dt = frame == 1 ? 0.0f : f32(std::chrono::duration<double>(now - lastFrame).count());
                lastFrame = now;
            }

            for (const PlayTeleport& t : playTeleports)
                if (frame == u32(std::lround(t.time / frontEndPlayDt))) {
                    Host::Render::Camera target;
                    target.position = {t.x, t.y, t.z};
                    target.yaw = t.yaw * kDegToRad;
                    playState.player->teleport(cameraStart(target));
                }
            for (const PlayAreaChange& c : playAreaChanges)
                if (frame == c.frame) {
                    const u32 key = findByName(library, c.state, ".wog");
                    const bool done = key && playState.player->testAreaChange(key, c.map);
                    say(Gear::format("front-end-play frame %u area change %s map %d: %s", frame, c.state.c_str(), c.map,
                                     done ? "done" : "not in play"));
                }
            for (const PlayBed& b : playBeds)
                if (frame == b.frame) {
                    const u32 key = findByName(library, b.object, ".obj");
                    const bool done = key && playState.player->bedUse(key);
                    say(Gear::format("front-end-play frame %u bed use %s: %s", frame, b.object.c_str(),
                                     done ? "done" : "refused"));
                }

            // (the window's frame is an autorelease pool around its update and its render, Platform/Sdl/App.mm: what a
            // load's uploads autorelease goes at the end of the frame, not at the end of the run)
            Host::Render::inFramePool([&] {
                for (const PlayLoad& l : playLoads)
                    if (frame == u32(std::lround(l.time / frontEndPlayDt))) {
                        u32 key = findByName(library, l.state, ".wog");
                        if (!key || !playState.player->levelRequest(key))
                            LOG_ERROR("--play-load %s: not loaded", l.state.c_str());
                    }
                {
                    Gear::perf::Scope scope(Gear::perf::kUpdate);
                    viewer.update(dt, in);
                }
            });

            // --bench: the frame the window would draw, committed offscreen with three in flight
            if (bench)
                bench->gpuWait(renderer.submitOffscreenFrame(width, height, [&](void* commandBuffer, void* pass) {
                    viewer.render(commandBuffer, pass, width, height);
                }));
            const double updateMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - updateStart).count();

            // The event videos (the loading screens' Bink) as they appear and go, and the frames whose
            // update held the loop (a synchronous load): what the live window shows as a stall
            const size_t videos = playState.player->eventVideoFrames().size();
            if (videos != previousVideos) {
                say(Gear::format("front-end-play frame %u videos %zu", frame, videos));
                previousVideos = videos;
            }

            if (frontEndPlayStalls && updateMs > 250.0)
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
            if (frontEndPlayAsync && updateMs < f64(frontEndPlayDt) * 1000.0)
                std::this_thread::sleep_for(
                    std::chrono::duration<double, std::milli>(f64(frontEndPlayDt) * 1000.0 - updateMs));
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
                const PlayerState ps = playState.player->state();
                const u32 puppet = u32(ps.puppetKind) << 8 | ps.puppetViews;
                if (puppet != previousPuppet) {
                    say(Gear::format("front-end-play frame %u puppet %d views %X", frame, ps.puppetKind,
                                     ps.puppetViews));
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
                for (const FlowEvent& e : playState.player->flowEvents()) {
                    if (e.kind == FlowEvent::kSequence) {
                        const std::string name = e.object
                                                     ? library.nameOf(LyN::Objects::GameObject::from(e.object)->key())
                                                     : std::string("-");
                        if (e.a < 0)
                            say(Gear::format("front-end-play frame %u seq %s all complete", frame, name.c_str()));
                        else
                            say(Gear::format("front-end-play frame %u seq %s %d complete", frame, name.c_str(), e.a));
                    } else if (e.kind == FlowEvent::kMission) {
                        static const char* const kWhat[] = {"?",     "activated", "validated", "validated in silence",
                                                            "reset", "completed"};
                        const char* what = kWhat[e.c >= 1 && e.c <= 5 ? e.c : 0];

                        if (e.b == 0)
                            say(Gear::format("front-end-play frame %u mission %d %s", frame, e.a, what));
                        else
                            say(Gear::format("front-end-play frame %u mission %d objective %d %s", frame, e.a, e.b,
                                             what));
                    } else if (e.kind == FlowEvent::kNote) {
                        // (the gamecode's notes: the menu's idle movie begins and ends, the loading's skip button...)
                        say(Gear::format("front-end-play frame %u flow %s", frame, e.text));
                    }
                }
            if (frontEndPlayShots && frame % frontEndPlayShots == 0) {
                const Host::Render::Camera& c = viewer.camera();
                std::printf("front-end-play frame %u camera %.3f %.3f %.3f look %.3f %.3f %.3f\n", frame, c.position.x,
                            c.position.y, c.position.z, c.look.x, c.look.y, c.look.z);
                const std::string path = (shot.parent_path() / (shot.stem().string() + "_" + std::to_string(frame) +
                                                                shot.extension().string()))
                                             .string();

                if (!renderer.renderToPng(c, width, height, path)) return 1;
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

        const bool ok = renderer.renderToPng(probeCamera, width, height, screenshot);
        LOG_INFO("front-end-play: %s", ok ? screenshot.c_str() : "render failed");
        return ok ? 0 : 1;
    }

    viewer.setHud(hud.get(), Gear::switchGet("ZD_FIRE_PLAY") != nullptr);
    viewer.setStatusOverlay(&statusOverlay);
    statusOverlay.setStatus([&viewer] { return viewer.status(); });
    return Host::Platform::run(windowTitle, width, height, device, viewer);
}
