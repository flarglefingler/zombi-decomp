// --front-end-input, --front-end-view and the --front-end-* probes: the retail no-state boot traced through the game flow.
// Was: the old headlessMain's `if (frontEndProbe) {...}` block.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

int HeadlessRun::frontEndProbeRun() {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    const f32& dt = dt_;

    // --front-end-input: the script's steps, one input a frame; it also logs the list's other
    // events and the menu pointer's draws (the STR glyph 0x10009A60 submits)
    std::vector<LyN::Input::Input> scripted;
    if (!frontEndInput.empty()) {
        try {
            for (const Host::Tools::InputStep& step : Host::Tools::loadInputScript(frontEndInput))
                for (u32 i = 0; i < step.frames; ++i) scripted.push_back(step.input);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "--front-end-input: %s\n", e.what());
            return 2;
        }
    }

    const bool verbose = !frontEndInput.empty();
    player.setFireEventLog([verbose](u32 fp, const std::string& name, const std::vector<std::string>& args, bool sent) {
        const bool extra = verbose && (name == "displayScrollEvent" || name == "displayKeymappingEvent" ||
                                       name == "displayTitleEvent" || name == "displayCreditsEvent" ||
                                       name == "displayLoadingScreenEvent" || name == "displayControlsLayoutEvent" ||
                                       name == "resetSoloMultiEvent");

        if (!extra && name != "displayStartScreenEvent" && name != "displaySoloMultiEvent" &&
            name != "displaySoloMultiScrollbarEvent" && name != "displaySoloMultiGammaPicEvent" &&
            name != "displaySaveScreenEvent" && name != "SetMainMenuPopupEvent")
            return;
        std::printf("front hud %u %s %s", fp, name.c_str(), sent ? "sent" : "no movie");
        for (const auto& arg : args) std::printf(" |%s", arg.c_str());
        std::printf("\n");
    });
    player.startFrontEnd();
    i32 previous = player.flowState();
    bool openingDoorPlaced = false;
    u32 openingDoorFrame = 0;
    bool openingPadPlaced = false;
    u32 generatorFrame = 0;

    // CP02: three of the Safe House's lights the generator's events switch (CineEVT_M01_LumOff
    // and CineEVT_M01_GenOn's SCR tracks, OBJ_ControlRenderSet on their targets): an omni light,
    // a self-illuminated mesh and the ceiling's unlit mesh; their render bits as the scene's
    // light and visual visibility read them (wor::Objects::placements). (Keys: other levels have
    // objects of the same names.)
    const std::array<u32, 3> openingLights{0x68063D2D, 0x68063D35, 0x7DD15784};
    auto openingLightsRendered = [&] {
        std::array<i32, 3> on{-1, -1, -1};
        for (const LyN::K3D::ObjectPlacement& p : player.objects().placements())
            for (size_t i = 0; i < openingLights.size(); ++i)
                if (p.objectKey == openingLights[i]) on[i] = p.lightsVisible ? 1 : 0;

        return on;
    };

    std::array<i32, 3> lightsBefore{-1, -1, -1}, lightsAfter{-1, -1, -1};
    bool skipVideoBefore = false, skipVideoClosed = false, skipPlayable = false;
    std::printf("front end frame 0 state %#x\n", previous);
    std::array<f32, 3> pointerShown{-1, -1, 0};

    // --front-end-input with --sound: the started sounds, to log when each ends (a stop's or its own)
    std::vector<std::pair<LyN::Sound::System::InstanceId, std::string>> soundsLive;
    std::vector<LyN::Sound::System::InstanceId> soundsUnnamed;  // the plays whose start (SA-035) has not come yet
    bool quitShown = false;

    for (u32 frame = 1; frame <= frontEndFrames; ++frame) {
        LyN::Input::Input input;
        if (frontEndOpeningProbe && !openingDoorPlaced && player.flowState() == 0x14 &&
            player.levelState() == 0xADD199BF) {
            Gear::Mat4 m = Gear::Mat4::identity();
            m.at(0, 0) = -1;
            m.at(1, 0) = 0;
            m.at(0, 1) = 0;
            m.at(1, 1) = -1;
            m.at(0, 3) = -21.87f;
            m.at(1, 3) = -37.3f;
            m.at(2, 3) = -40.1f;
            player.teleport(m);
            openingDoorPlaced = true;
            openingDoorFrame = frame;
            std::printf("front opening placed frame %u\n", frame);
        }

        if (frontEndOpeningProbe && openingDoorPlaced && frame == openingDoorFrame + 30) input.vk[0x45] = true;
        if (frontEndOpeningProbe && !openingPadPlaced && frame == 9999 && player.levelState() == 0xADD190F0) {
            Gear::Mat4 m = Gear::Mat4::identity();
            m.at(0, 0) = 1;
            m.at(1, 0) = 0;
            m.at(0, 1) = 0;
            m.at(1, 1) = 1;
            m.at(0, 3) = -77.06f;
            m.at(1, 3) = 6.9f;
            m.at(2, 3) = 57.92f;
            player.teleport(m);
            openingPadPlaced = true;
            std::printf("front pad placed frame %u\n", frame);
        }

        // The wake-up's activator locks the actions (0x10288D60) until about frame 10180
        if (frontEndOpeningProbe && openingPadPlaced && frame == 10200) input.vk[0x45] = true;

        // The generator (GPE_Generator's panel), once its objective (M01 o2) is active: placed in
        // front of it 30 frames later, E 30 frames after that
        if (frontEndOpeningProbe && generatorFrame && frame == generatorFrame) {
            Gear::Mat4 m = Gear::Mat4::identity();
            m.at(0, 0) = 0;
            m.at(1, 0) = 1;
            m.at(0, 1) = -1;
            m.at(1, 1) = 0;
            m.at(0, 3) = -94.6f;
            m.at(1, 3) = -7.3f;
            m.at(2, 3) = 57.92f;
            player.teleport(m);
            std::printf("front generator placed frame %u\n", frame);
        }

        if (frontEndOpeningProbe && generatorFrame && frame == generatorFrame + 30) input.vk[0x45] = true;

        // 0x1019F440: a Return key at the start screen.
        if (!scripted.empty()) {
            if (frame <= scripted.size()) input = scripted[frame - 1];
        } else if (frontEndMouseProbe) {
            input.vk[0x0D] = frame == 30;
            input.pointerX = .15f;
            input.pointerY = .40f;
            input.mouseX = frame == 50 ? 1.f : 0.f;
            input.mouseButtons = frame == 65 ? 1 : 0;
        } else if (frontEndRemapProbe) {
            // PC options -> keyboard -> remap -> replace Move Forward's
            // default W with P (0x101A8850 / 0x101B0950).
            input.vk[0x0D] = frame == 30 || frame == 65 || frame == 110 || frame == 160 || frame == 180;
            input.vk[0x28] = frame == 50 || frame == 80 || frame == 95 || frame == 130 || frame == 145;
            input.vk[0x50] = frame == 200;
            input.vk[0x1B] = frame == 215 || frame == 230;
        } else if (frontEndIdleProbe) {
            input.vk[0x0D] = frame == 30 || frame == 60;
        } else if (frontEndOptionsProbe) {
            // The menu's 0.7 s selection transition must finish before
            // the next page takes input (0x101ADD70, +0x220).
            input.vk[0x0D] = frame == 30 || frame == 65 || frame == 135;
            input.vk[0x28] =
                frame == 50 || frame == 120 || frame == 124 || frame == 128 || frame == 190 || frame == 194;
            input.vk[0x27] = frame == 210;
            input.vk[0x1B] = frame == 230 || frame == 285;
        } else if (frontEndOpeningProbe) {
            input.vk[0x0D] = frame == 30 || frame == 60 || frame == 120 || frame == 160;
        } else if (frontEndSkipProbe) {
            input.vk[0x0D] = frame == 30 || frame == 60 || frame == 120 || frame == 160 || frame == 300;
        } else {
            input.vk[0x0D] =
                frame == 30 || frame == 60 || (!Gear::switchGet("ZD_FRONT_HOLD") && (frame == 120 || frame == 160));
        }

        player.frontEndFrame(dt, input);
        if (verbose) {
            // The pointer's glyph (0x10009A60's STR_DisplayViewport_W): when it appears, moves or
            // goes (its entry, time 1e-5 s, expired in this frame's count and drawn once more)
            const LyN::Strings::Entry* glyph = nullptr;
            for (const LyN::Strings::Entry& e : LyN::Strings::system().entries())
                if ((e.displayed || e.expiring) && e.text == u"/FFFFFFFF/+") glyph = &e;
            const std::array<f32, 3> at = glyph ? glyph->position : std::array<f32, 3>{-1, -1, 0};
            if (at != pointerShown) {
                if (glyph)
                    std::printf("front pointer frame %u at %.3f %.3f\n", frame, at[0], at[1]);
                else
                    std::printf("front pointer frame %u hidden\n", frame);
                pointerShown = at;
            }
        }

        if (frontEndSkipProbe && (frame == 299 || frame == 300 || frame == 400)) {
            const size_t videos = player.eventVideoFrames().size();
            const i32 flow = player.flowState();
            const i32 behaviour = player.state().behaviour;

            std::printf("front skip frame %u state %#x videos %zu behaviour %#x\n", frame, flow, videos, behaviour);
            if (frame == 299) skipVideoBefore = videos == 1 && flow == 0xE;
            if (frame == 300) skipVideoClosed = videos == 0;
            if (frame == 400) skipPlayable = videos == 0 && flow == 0x14 && behaviour != 0;
        }

        if (frontEndOpeningProbe && (frame == 9999 || frame == 10201 || frame == 10700)) {
            const DrcInfo drc = player.drc();
            const InventoryInfo inv = player.inventory();
            std::printf("front pad frame %u drc level %d prepper %d inventory %d\n", frame, drc.level, drc.prepperPad,
                        inv.itemCount);
            for (i32 i = 0; i < inv.itemCount; ++i) std::printf("front item %d %d\n", i, inv.items[i].type);
        }

        if (frontEndOpeningProbe)
            for (const FlowEvent& e : player.flowEvents()) {
                if (e.kind == FlowEvent::kMission || e.kind == FlowEvent::kSequence || e.kind == FlowEvent::kNote ||
                    e.kind == FlowEvent::kDialog)
                    std::printf("front opening frame %u event %d %d %d %d %s\n", frame, e.kind, e.a, e.b, e.c, e.text);
                if (e.kind == FlowEvent::kMission && e.a == 1 && e.b == 2 && e.c == 1 && !generatorFrame)
                    generatorFrame = frame + 30;
            }
        if (frontEndOpeningProbe && player.levelState() == 0xADD190F0 &&
            (frame == 10199 || (generatorFrame && (frame == generatorFrame - 1 || frame == generatorFrame + 600)))) {
            const std::array<i32, 3> on = openingLightsRendered();
            std::printf("front lights frame %u", frame);
            for (size_t i = 0; i < openingLights.size(); ++i)
                std::printf(" %s %d", lib.nameOf(openingLights[i]).c_str(), on[i]);
            std::printf("\n");
            if (frame == generatorFrame - 1) lightsBefore = on;
            if (frame == generatorFrame + 600) lightsAfter = on;
        }

        if (frontEndViewEvery && frame % frontEndViewEvery == 0) {
            // The window's view (cam::windowView) as the views manager left it: whether a camera
            // owns it, its position and sight
            const i32 w = LyN::Camera::windowView();
            if (const LyN::Camera::View* view = LyN::Camera::view(u32(w)))
                std::printf("front view frame %u view %d camera %d position %.3f %.3f %.3f sight %.3f %.3f %.3f\n",
                            frame, w, int(view->hasCamera), view->matrix.at(0, 3), view->matrix.at(1, 3),
                            view->matrix.at(2, 3), view->matrix.at(0, 1), view->matrix.at(1, 1), view->matrix.at(2, 1));
            else
                std::printf("front view frame %u view %d none\n", frame, w);
        }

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
            for (auto it = soundsUnnamed.begin(); it != soundsUnnamed.end();) {
                if (sound->pending(*it)) {
                    ++it;
                    continue;
                }

                const std::string what = sound->describe(*it);
                if (!what.empty() || sound->playing(*it)) {
                    std::printf("front sound frame %u %s\n", frame, what.c_str());
                    if (verbose) soundsLive.emplace_back(*it, what.substr(0, what.find(' ')));
                }

                it = soundsUnnamed.erase(it);
            }

            for (auto it = soundsLive.begin(); it != soundsLive.end();) {
                if (sound->playing(it->first)) {
                    ++it;
                    continue;
                }

                std::printf("front sound frame %u ends %s\n", frame, it->second.c_str());
                it = soundsLive.erase(it);
            }

            std::vector<f32> pcm(u32(std::lround(f32(sound->outputRate()) * dt)) * 2);
            sound->render(pcm.data(), u32(pcm.size() / 2));
        }

        if (verbose && player.quitRequested() && !quitShown) {  // the display's quit (vt+0x48)
            std::printf("front quit frame %u\n", frame);
            quitShown = true;
        }

        const i32 state = player.flowState();
        if (state != previous) {
            std::printf("front end frame %u state %#x level %08X fire0 %zu fire1 %zu\n", frame, state,
                        player.levelState(), player.fireDrawn(0).size(), player.fireDrawn(1).size());
            previous = state;
        }
    }

    if (frontEndOpeningProbe) {
        const DrcInfo drc = player.drc();
        if (player.levelState() != 0xADD190F0 || drc.level != 2 || !drc.prepperPad) {
            std::fprintf(stderr, "front opening: M00-to-M01 / Prepper Pad check failed (level %08X, Pad %d/%d)\n",
                         player.levelState(), drc.level, drc.prepperPad);
            return 1;
        }

        // Dark until the generator (the lights off, the unlit ceiling shown), lit after it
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
