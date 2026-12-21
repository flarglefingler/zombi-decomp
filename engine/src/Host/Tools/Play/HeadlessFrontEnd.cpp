// --front-end-input, --front-end-view and the --front-end-* probes: the retail no-state boot traced through the game flow.
//   frontEndProbeRun runs the front end (the start screen, the solo/multi menu, the options) for --front-end-frames
//   frames with the keys each probe presses (Return at the start screen, the mouse, the options menu's remap, the idle
//   camera, the opening probe's walk through M00 into the Safe House's generator, the video skip), and prints what
//   the probe watches: the HUD's front-end events, the flow's state changes, the sounds, the pointer's glyph, the
//   window's view. The opening and skip probes also check their outcome and give exit code 1 when it fails.
// Was: the old headlessMain's `if (frontEndProbe) {...}` block.

#include "Tools/Play/HeadlessRun.h"

#include <chrono>
#include <thread>

namespace Host::Tools {

namespace {

// The keys the probes press (indexes of LyN::Input::Input::vk, the Windows virtual-key codes)
constexpr int kKeyReturn = 0x0D;
constexpr int kKeyEscape = 0x1B;
constexpr int kKeyRight = 0x27;
constexpr int kKeyDown = 0x28;
constexpr int kKeyE = 0x45;  // the use key
constexpr int kKeyP = 0x50;  // the letter the remap test binds Move Forward to

// The game flow's states the probes wait for ([I]: named by use, not traced to the flow's own names)
constexpr i32 kFlowStateMainMenu = 0xB;  // the main menu: the global save is read by then
constexpr i32 kFlowStateVideo = 0xE;  // [I] the skip probe's event video is shown in it
constexpr i32 kFlowStatePlay =
    0x14;  // [I] the play: the skip probe expects it playable, the opening probe places the player

// The level states of the opening probe: M00 (where the opening door is), then M01, the Safe House ("front opening:
// M00-to-M01 / Prepper Pad check failed" names it)
constexpr u32 kLevelStateM00 = 0xADD199BF;  // [I] M00 is named by use: where the opening door is placed
constexpr u32 kLevelStateM01 = 0xADD190F0;

// The opening probe's checks of the Prepper Pad after the opening: its level
constexpr i32 kOpeningDrcLevel = 2;

// CP02: three of the Safe House's lights the generator's events switch (see the comment where they are read): their
// object keys, in the order of the comment (an omni light, a self-illuminated mesh, the ceiling's unlit mesh)
constexpr u32 kOpeningOmniLight = 0x68063D2D;
constexpr u32 kOpeningSelfIlluminatedMesh = 0x68063D35;
constexpr u32 kOpeningCeilingMesh = 0x7DD15784;

// The opening probe's mission event that arms the generator: M01's objective o2 activated (FlowEvent::kMission: a the
// mission, b the objective, c 1 activated)
constexpr i32 kGeneratorMission = 1;
constexpr i32 kGeneratorObjective = 2;
constexpr i32 kMissionActivated = 1;

// Where the opening probe places the player (feet; the matrix is built where it is used)
struct Position {
    f32 x, y, z;
};

constexpr Position kOpeningDoorPosition{-21.87f, -37.3f, -40.1f};  // in front of the M00 door
constexpr Position kOpeningPadPosition{-77.06f, 6.9f, 57.92f};  // at the wake-up's activator, which locks the actions
constexpr Position kGeneratorPosition{-94.6f, -7.3f, 57.92f};  // in front of GPE_Generator's panel

// The opening probe's frames: the key press after the door is placed, the pad's placement and the frames its check
// reads, the wake-up's release, and the frames of the lights check
constexpr u32 kOpeningDoorUseDelay = 30;  // frames after the door's placement the use key is pressed
constexpr u32 kOpeningPadFrame = 9999;  // the pad is placed (when M01 is in play), and its first check
constexpr u32 kOpeningWakeUpFrame = 10200;  // the use key after the wake-up's activator releases the actions
constexpr u32 kOpeningPadCheckFrame = 10201;  // the pad's check, the frame after the use key
constexpr u32 kOpeningPadLateCheckFrame = 10700;  // the pad's last check
constexpr u32 kOpeningLightsDarkFrame = 10199;  // the lights before the wake-up's key
constexpr u32 kGeneratorPlaceDelay = 30;  // frames after the generator's objective is active the player is placed
constexpr u32 kGeneratorUseDelay = 30;  // frames after the placement the use key is pressed
constexpr u32 kGeneratorLitDelay = 600;  // frames after the placement the lights are lit

// The skip probe's frames: the video is shown before the first, closed after the second, the play is checked at the
// third
constexpr u32 kSkipBeforeFrame = 299;
constexpr u32 kSkipClosedFrame = 300;
constexpr u32 kSkipPlayableFrame = 400;

// The mouse probe's pointer (the window's fractions)
constexpr f32 kMouseProbePointerX = .15f;
constexpr f32 kMouseProbePointerY = .40f;

}  // namespace

// (Kept whole: cutting the per-frame choice of keys into a function of its own changed the compiled float code, a
// select of the mouse probe's pointer move, so the run stays one function.)
int HeadlessRun::frontEndProbeRun() {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    const f32& dt = dt_;

    // --front-end-input: the script's steps, one input a frame; it also logs the list's other
    // events and the menu pointer's draws (the STR glyph 0x10009A60 submits)
    std::vector<LyN::Input::Input> scriptedInput;
    if (!frontEndInput.empty()) {
        try {
            for (const Host::Tools::InputStep& step : Host::Tools::loadInputScript(frontEndInput))
                for (u32 i = 0; i < step.frames; ++i) scriptedInput.push_back(step.input);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "--front-end-input: %s\n", error.what());
            return 2;
        }
    }

    const bool verbose = !frontEndInput.empty();
    player.setFireEventLog([verbose, subtitleEvents = dialogLog](u32 firePlayer, const std::string& name,
                                                                 const std::vector<std::string>& args, bool sent) {
        // --dialogs also logs the subtitle's events to the video movie (HudLogs.cpp hudSubtitle, 0x1012ED30)
        const bool extra = (verbose && (name == "displayScrollEvent" || name == "displayKeymappingEvent" ||
                                        name == "displayTitleEvent" || name == "displayCreditsEvent" ||
                                        name == "displayLoadingScreenEvent" || name == "displayControlsLayoutEvent" ||
                                        name == "resetSoloMultiEvent")) ||
                           (subtitleEvents && (name == "pushSubtitleTextEvent" || name == "displaySubtitleEvent"));

        if (!extra && name != "displayStartScreenEvent" && name != "displaySoloMultiEvent" &&
            name != "displaySoloMultiScrollbarEvent" && name != "displaySoloMultiGammaPicEvent" &&
            name != "displaySaveScreenEvent" && name != "SetMainMenuPopupEvent")
            return;

        std::printf("front hud %u %s %s", firePlayer, name.c_str(), sent ? "sent" : "no movie");
        for (const auto& arg : args) std::printf(" |%s", arg.c_str());
        std::printf("\n");
    });
    player.startFrontEnd();

    i32 previousFlowState = player.flowState();
    bool openingDoorPlaced = false;
    u32 openingDoorFrame = 0;
    bool openingPadPlaced = false;
    u32 generatorFrame = 0;

    // CP02: three of the Safe House's lights the generator's events switch (CineEVT_M01_LumOff
    // and CineEVT_M01_GenOn's SCR tracks, OBJ_ControlRenderSet on their targets): an omni light,
    // a self-illuminated mesh and the ceiling's unlit mesh; their render bits as the scene's
    // light and visual visibility read them (wor::Objects::placements). (Keys: other levels have
    // objects of the same names.)
    const std::array<u32, 3> openingLights{kOpeningOmniLight, kOpeningSelfIlluminatedMesh, kOpeningCeilingMesh};
    auto openingLightsRendered = [&] {
        std::array<i32, 3> rendered{-1, -1, -1};
        for (const LyN::K3D::ObjectPlacement& placement : player.objects().placements())
            for (size_t i = 0; i < openingLights.size(); ++i)
                if (placement.objectKey == openingLights[i]) rendered[i] = placement.lightsVisible ? 1 : 0;

        return rendered;
    };

    std::array<i32, 3> lightsBefore{-1, -1, -1}, lightsAfter{-1, -1, -1};
    bool skipVideoBefore = false, skipVideoClosed = false, skipPlayable = false;
    std::printf("front end frame 0 state %#x\n", previousFlowState);
    std::array<f32, 3> pointerShown{-1, -1, 0};

    // --front-end-input with --sound: the started sounds, to log when each ends (a stop's or its own)
    std::vector<std::pair<LyN::Sound::System::InstanceId, std::string>> soundsLive;
    std::vector<LyN::Sound::System::InstanceId> soundsUnnamed;  // the plays whose start (SA-035) has not come yet
    bool quitShown = false;
    bool subtitlesPending = subtitles;

    std::chrono::steady_clock::time_point paceStart{};
    for (u32 frame = 1; frame <= frontEndFrames; ++frame) {
        LyN::Input::Input input;

        // --subtitles: the option as the options menu's item 7 sets it, once the global save is in (a fresh one's
        // defaults would take it back)
        if (subtitlesPending && player.flowState() == kFlowStateMainMenu) {
            if (!player.subtitlesShow(true)) std::fprintf(stderr, "--subtitles: no universe\n");
            subtitlesPending = false;
        }

        if (frontEndOpeningProbe && !openingDoorPlaced && player.flowState() == kFlowStatePlay &&
            player.levelState() == kLevelStateM00) {
            Gear::Mat4 placement = Gear::Mat4::identity();
            placement.at(0, 0) = -1;
            placement.at(1, 0) = 0;
            placement.at(0, 1) = 0;
            placement.at(1, 1) = -1;
            placement.at(0, 3) = kOpeningDoorPosition.x;
            placement.at(1, 3) = kOpeningDoorPosition.y;
            placement.at(2, 3) = kOpeningDoorPosition.z;
            player.teleport(placement);
            openingDoorPlaced = true;
            openingDoorFrame = frame;
            std::printf("front opening placed frame %u\n", frame);
        }

        if (frontEndOpeningProbe && openingDoorPlaced && frame == openingDoorFrame + kOpeningDoorUseDelay)
            input.vk[kKeyE] = true;

        if (frontEndOpeningProbe && !openingPadPlaced && frame == kOpeningPadFrame &&
            player.levelState() == kLevelStateM01) {
            Gear::Mat4 placement = Gear::Mat4::identity();
            placement.at(0, 0) = 1;
            placement.at(1, 0) = 0;
            placement.at(0, 1) = 0;
            placement.at(1, 1) = 1;
            placement.at(0, 3) = kOpeningPadPosition.x;
            placement.at(1, 3) = kOpeningPadPosition.y;
            placement.at(2, 3) = kOpeningPadPosition.z;
            player.teleport(placement);
            openingPadPlaced = true;
            std::printf("front pad placed frame %u\n", frame);
        }

        // The wake-up's activator locks the actions (0x10288D60) until about frame 10180
        if (frontEndOpeningProbe && openingPadPlaced && frame == kOpeningWakeUpFrame) input.vk[kKeyE] = true;

        // The generator (GPE_Generator's panel), once its objective (M01 o2) is active: placed in
        // front of it 30 frames later, E 30 frames after that
        if (frontEndOpeningProbe && generatorFrame && frame == generatorFrame) {
            Gear::Mat4 placement = Gear::Mat4::identity();
            placement.at(0, 0) = 0;
            placement.at(1, 0) = 1;
            placement.at(0, 1) = -1;
            placement.at(1, 1) = 0;
            placement.at(0, 3) = kGeneratorPosition.x;
            placement.at(1, 3) = kGeneratorPosition.y;
            placement.at(2, 3) = kGeneratorPosition.z;
            player.teleport(placement);
            std::printf("front generator placed frame %u\n", frame);
        }

        if (frontEndOpeningProbe && generatorFrame && frame == generatorFrame + kGeneratorUseDelay)
            input.vk[kKeyE] = true;

        // 0x1019F440: a Return key at the start screen.
        // The keys each probe presses are listed by frame: the script's input when --front-end-input gives one, else
        // the first probe set below, else the default (Return at frames 30, 60 and, unless ZD_FRONT_HOLD holds the
        // screen, 120 and 160).
        if (!scriptedInput.empty()) {
            if (frame <= scriptedInput.size()) input = scriptedInput[frame - 1];
        } else if (frontEndMouseProbe) {
            // The pointer rests at (.15, .40); Return at frame 30, a mouse move at 50, the left button at 65
            input.vk[kKeyReturn] = frame == 30;
            input.pointerX = kMouseProbePointerX;
            input.pointerY = kMouseProbePointerY;
            input.mouseX = frame == 50 ? 1.f : 0.f;
            input.mouseButtons = frame == 65 ? 1 : 0;
        } else if (frontEndRemapProbe) {
            // PC options -> keyboard -> remap -> replace Move Forward's
            // default W with P (0x101A8850 / 0x101B0950).
            input.vk[kKeyReturn] = frame == 30 || frame == 65 || frame == 110 || frame == 160 || frame == 180;
            input.vk[kKeyDown] = frame == 50 || frame == 80 || frame == 95 || frame == 130 || frame == 145;
            input.vk[kKeyP] = frame == 200;
            input.vk[kKeyEscape] = frame == 215 || frame == 230;
        } else if (frontEndIdleProbe) {
            input.vk[kKeyReturn] = frame == 30 || frame == 60;
        } else if (frontEndOptionsProbe) {
            // The menu's 0.7 s selection transition must finish before
            // the next page takes input (0x101ADD70, +0x220).
            input.vk[kKeyReturn] = frame == 30 || frame == 65 || frame == 135;
            input.vk[kKeyDown] =
                frame == 50 || frame == 120 || frame == 124 || frame == 128 || frame == 190 || frame == 194;
            input.vk[kKeyRight] = frame == 210;
            input.vk[kKeyEscape] = frame == 230 || frame == 285;
        } else if (frontEndOpeningProbe) {
            input.vk[kKeyReturn] = frame == 30 || frame == 60 || frame == 120 || frame == 160;
        } else if (frontEndSkipProbe) {
            input.vk[kKeyReturn] = frame == 30 || frame == 60 || frame == 120 || frame == 160 || frame == 300;
        } else {
            input.vk[kKeyReturn] =
                frame == 30 || frame == 60 || (!Gear::switchGet("ZD_FRONT_HOLD") && (frame == 120 || frame == 160));
        }

        // Match the window's console input filtering for scripted lobby starts.
        if (!scriptedInput.empty() && console_.frame(dt, {input.vk.data(), {}, false})) {
            const bool active = input.windowActive;
            input = {};
            input.windowActive = active;
        }
        player.frontEndFrame(dt, input);
        if (verbose) {
            // The pointer's glyph (0x10009A60's STR_DisplayViewport_W): when it appears, moves or
            // goes (its entry, time 1e-5 s, expired in this frame's count and drawn once more)
            const LyN::Strings::Entry* glyph = nullptr;
            for (const LyN::Strings::Entry& entry : LyN::Strings::system().entries())
                if ((entry.displayed || entry.expiring) && entry.text == u"/FFFFFFFF/+") glyph = &entry;

            const std::array<f32, 3> glyphPosition = glyph ? glyph->position : std::array<f32, 3>{-1, -1, 0};
            if (glyphPosition != pointerShown) {
                if (glyph)
                    std::printf("front pointer frame %u at %.3f %.3f\n", frame, glyphPosition[0], glyphPosition[1]);
                else
                    std::printf("front pointer frame %u hidden\n", frame);
                pointerShown = glyphPosition;
            }
        }

        if (frontEndSkipProbe &&
            (frame == kSkipBeforeFrame || frame == kSkipClosedFrame || frame == kSkipPlayableFrame)) {
            const size_t videos = player.eventVideoFrames().size();
            const i32 flow = player.flowState();
            const i32 behaviour = player.state().behaviour;

            std::printf("front skip frame %u state %#x videos %zu behaviour %#x\n", frame, flow, videos, behaviour);
            if (frame == kSkipBeforeFrame) skipVideoBefore = videos == 1 && flow == kFlowStateVideo;
            if (frame == kSkipClosedFrame) skipVideoClosed = videos == 0;
            if (frame == kSkipPlayableFrame) skipPlayable = videos == 0 && flow == kFlowStatePlay && behaviour != 0;
        }

        if (frontEndOpeningProbe &&
            (frame == kOpeningPadFrame || frame == kOpeningPadCheckFrame || frame == kOpeningPadLateCheckFrame)) {
            const DrcInfo drc = player.drc();
            const InventoryInfo inventory = player.inventory();

            std::printf("front pad frame %u drc level %d prepper %d inventory %d\n", frame, drc.level, drc.prepperPad,
                        inventory.itemCount);
            for (i32 i = 0; i < inventory.itemCount; ++i) std::printf("front item %d %d\n", i, inventory.items[i].type);
        }

        if (frontEndOpeningProbe)
            for (const FlowEvent& flowEvent : player.flowEvents()) {
                if (flowEvent.kind == FlowEvent::kMission || flowEvent.kind == FlowEvent::kSequence ||
                    flowEvent.kind == FlowEvent::kNote || flowEvent.kind == FlowEvent::kDialog)
                    std::printf("front opening frame %u event %d %d %d %d %s\n", frame, flowEvent.kind, flowEvent.a,
                                flowEvent.b, flowEvent.c, flowEvent.text);

                if (flowEvent.kind == FlowEvent::kMission && flowEvent.a == kGeneratorMission &&
                    flowEvent.b == kGeneratorObjective && flowEvent.c == kMissionActivated && !generatorFrame)
                    generatorFrame = frame + kGeneratorPlaceDelay;
            }

        if (frontEndOpeningProbe && player.levelState() == kLevelStateM01 &&
            (frame == kOpeningLightsDarkFrame ||
             (generatorFrame && (frame == generatorFrame - 1 || frame == generatorFrame + kGeneratorLitDelay)))) {
            const std::array<i32, 3> rendered = openingLightsRendered();

            std::printf("front lights frame %u", frame);
            for (size_t i = 0; i < openingLights.size(); ++i)
                std::printf(" %s %d", lib.nameOf(openingLights[i]).c_str(), rendered[i]);
            std::printf("\n");

            if (frame == generatorFrame - 1) lightsBefore = rendered;
            if (frame == generatorFrame + kGeneratorLitDelay) lightsAfter = rendered;
        }

        if (frontEndViewEvery && frame % frontEndViewEvery == 0) {
            // The window's view (cam::windowView) as the views manager left it: whether a camera
            // owns it, its position and sight
            const i32 windowView = LyN::Camera::windowView();
            if (const LyN::Camera::View* view = LyN::Camera::view(u32(windowView)))
                std::printf("front view frame %u view %d camera %d position %.3f %.3f %.3f sight %.3f %.3f %.3f\n",
                            frame, windowView, int(view->hasCamera), view->matrix.at(0, 3), view->matrix.at(1, 3),
                            view->matrix.at(2, 3), view->matrix.at(0, 1), view->matrix.at(1, 1), view->matrix.at(2, 1));
            else
                std::printf("front view frame %u view %d none\n", frame, windowView);
        }

        // The idle probe samples the first view's camera at four frames: 260, 320, 380 and 440
        if (frontEndIdleProbe && (frame == 260 || frame == 320 || frame == 380 || frame == 440)) {
            if (const LyN::Camera::View* view = LyN::Camera::view(0))
                std::printf("front idle camera frame %u position %.4f %.4f %.4f sight %.4f %.4f %.4f\n", frame,
                            view->matrix.at(0, 3), view->matrix.at(1, 3), view->matrix.at(2, 3), view->matrix.at(0, 1),
                            view->matrix.at(1, 1), view->matrix.at(2, 1));
        }

        if (sound) {
            for (LyN::Sound::System::InstanceId id : player.takeStartedSounds()) soundsUnnamed.push_back(id);
            sound->update(dt);

            // (a deferred play is named once its start came, after its update and its delay)
            for (auto unnamed = soundsUnnamed.begin(); unnamed != soundsUnnamed.end();) {
                if (sound->pending(*unnamed)) {
                    ++unnamed;
                    continue;
                }

                const std::string what = sound->describe(*unnamed);
                if (!what.empty() || sound->playing(*unnamed)) {
                    std::printf("front sound frame %u %s\n", frame, what.c_str());
                    if (verbose) soundsLive.emplace_back(*unnamed, what.substr(0, what.find(' ')));
                }

                unnamed = soundsUnnamed.erase(unnamed);
            }

            for (auto live = soundsLive.begin(); live != soundsLive.end();) {
                if (sound->playing(live->first)) {
                    ++live;
                    continue;
                }

                std::printf("front sound frame %u ends %s\n", frame, live->second.c_str());
                live = soundsLive.erase(live);
            }

            // (the mixer's output is stereo: two samples a frame of the rate)
            std::vector<f32> pcm(u32(std::lround(f32(sound->outputRate()) * dt)) * 2);
            sound->render(pcm.data(), u32(pcm.size() / 2));
        }

        if (verbose && player.quitRequested() && !quitShown) {  // the display's quit (vt+0x48)
            std::printf("front quit frame %u\n", frame);
            quitShown = true;
        }

        // --coop-pace: each frame lasts its time on the clock, so two processes meet in the menu's co-op lobby (ours)
        if (coopPace) {
            if (paceStart == std::chrono::steady_clock::time_point{}) paceStart = std::chrono::steady_clock::now();
            std::this_thread::sleep_until(paceStart + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                          std::chrono::duration<double>(double(frame) * dt)));
        }

        const i32 flowState = player.flowState();
        if (flowState != previousFlowState) {
            std::printf("front end frame %u state %#x level %08X fire0 %zu fire1 %zu\n", frame, flowState,
                        player.levelState(), player.fireDrawn(0).size(), player.fireDrawn(1).size());
            previousFlowState = flowState;
        }
    }

    if (frontEndOpeningProbe) {
        const DrcInfo drc = player.drc();
        if (player.levelState() != kLevelStateM01 || drc.level != kOpeningDrcLevel || !drc.prepperPad) {
            std::fprintf(stderr, "front opening: M00-to-M01 / Prepper Pad check failed (level %08X, Pad %d/%d)\n",
                         player.levelState(), drc.level, drc.prepperPad);
            return 1;
        }

        // Dark until the generator (the lights off, the unlit ceiling shown), lit after it (the expected arrays stay
        // inline temporaries: named constants compile to another comparison)
        if (lightsBefore != std::array<i32, 3>{0, 0, 1} || lightsAfter != std::array<i32, 3>{1, 1, 0}) {
            std::fprintf(stderr, "front opening: the Safe House's generator lighting check failed\n");
            return 1;
        }
    }

    if (frontEndSkipProbe && !(skipVideoBefore && skipVideoClosed && skipPlayable)) {
        std::fprintf(stderr, "front skip: video closure or playable-state check failed\n");
        return 1;
    }

    return 0;
}

}  // namespace Host::Tools
