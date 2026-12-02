// The per-frame row of the player's state, and the option lines that go with it: --videos, --view, --anim,
// --interact, --reports, --breath, --switches, --melee, --assist, --cinematic-locks, --torch and --lights.
//   feetOf       the player puppet's position (its matrix's translation)
//   dynReports   --reports: a DYN's spheres and the reports its last apply kept
//   print        the row of the frame (behaviour, gait, speed, feet, eye, yaw, pitch, stamina, field of view, roll,
//                the ground report and timers), then each option's lines under it
// Specified by docs/player.md; the options' use is in docs/engine.md.
// Was: the old headlessMain's feetOf, dynReports and print.

#include "Tools/Play/HeadlessRun.h"
#include "Abi/Coop.h"
#include "Camera/View.h"
#include "K3D/WorldVisuals.h"
#include "Overlay/NameTagPlace.h"

namespace Host::Tools {

namespace {

constexpr f32 kRadiansToDegrees = 57.29578f;  // the rows print every angle in degrees
constexpr f32 kMetresToMillimetres = 1000.0f;  // --melee prints the weapon bones' and shells' distances in mm
constexpr f32 kMinimumMoveSpeed = 1e-4f;  // below it the row's move angle is 0 (atan2 of a rest would be noise)

// [I] the weapon bone --melee names is the one that moved furthest from the bind pose; a bone replaces the best so
// far only when it moved more than this many mm further (the tool's own tie-break, not the game's)
constexpr f32 kBoneMovedMinimumStep = 0.05f;
constexpr u32 kNoActionNumber = 0xFFFF;       // an action node's number when it has none (printed as -1)
constexpr u32 kCamProp1Bone = 0x9FD413BF;     // the CamProp1 bone of the puppet's skeleton (the camera's prop)
constexpr u32 kItemTreeVariableCount = 4;     // --anim: the variables of an action item's tree that are printed
constexpr int kShellCount = 4;                // the double-barrelled shotgun's shells: left, its fx, right, its fx

}  // namespace

Gear::Vec3 HeadlessRun::feetOf() {
    PlayerSession& player = *player_;

    const Gear::Mat4& puppetMatrix = player.puppetMatrix();
    return Gear::Vec3{puppetMatrix.at(0, 3), puppetMatrix.at(1, 3), puppetMatrix.at(2, 3)};
}

// --reports: a DYN's spheres (on or off: ZDM flag 2) and the kept reports of its last apply,
// oldest first, with the collision object each came from
void HeadlessRun::dynReports(const LyN::Dynamics::Dyn& dyn) {
    std::string zdms;
    for (size_t i = 0; i < dyn.zdmCount(); i++) zdms += (dyn.zdm(i).flags & 2) ? '-' : char('0' + i);

    std::printf("%6s reports zdm [%s] passes %u%s\n", "", zdms.c_str(), dyn.lastIterations(),
                (dyn.flags() & LyN::Dynamics::flag::IterationsExhausted) ? " exhausted" : "");

    for (const LyN::Dynamics::Dyn::Report* report : dyn.keptReports()) {
        const auto* instance = static_cast<const LyN::CollisionObject::Instance*>(report->cob);
        std::printf("%6s report %s zdm %u %s (%08X) tri %u/%u n %.4f %.4f %.4f at %.4f %.4f %.4f%s\n", "",
                    (report->flags & LyN::Dynamics::kGround) ? "ground" : "wall", report->zdm,
                    instance ? instance->name.c_str() : "?", instance ? instance->objectKey : 0, report->element,
                    report->triangle, report->triangleNormal.x, report->triangleNormal.y, report->triangleNormal.z,
                    report->point.x, report->point.y, report->point.z,
                    (report->flags & LyN::Dynamics::contact::Embedded) ? " embedded" : "");
    }
}

// The row of a frame and the lines of the options that go with it. One function, as the original: its blocks share the
// frame's locals (the player's state, the view matrix, the sound system) and each prints its own lines. Not cut into
// one function per option: with the --melee block cut out, the optimised print differs from the original's
// (cleanup_asm_compare.py: stack layout), so it stays whole.
void HeadlessRun::print(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    const f32& dt = dt_;

    if (!player.puppetObject()) {  // the session's player gone (back to the front end): the window's view
        const LyN::Camera::View* view = LyN::Camera::view(u32(LyN::Camera::windowView()));
        if (view) {
            std::printf("%6u %7.3f no player, view camera %d %.3f %.3f %.3f sight %.3f %.3f %.3f\n", frame, frame * dt,
                        int(view->hasCamera), view->matrix.at(0, 3), view->matrix.at(1, 3), view->matrix.at(2, 3),
                        view->matrix.at(0, 1), view->matrix.at(1, 1), view->matrix.at(2, 1));
        } else {
            std::printf("%6u %7.3f no player\n", frame, frame * dt);
        }

        return;
    }

    const PlayerState playerState = player.state();
    const LyN::Dynamics::Dyn& dyn = player.puppetDyn();
    const Gear::Vec3 velocity = dyn.speed();
    const Gear::Vec3 feet = feetOf();
    const Gear::Mat4& viewMatrix = player.viewMatrix();
    const Gear::Vec3 eye{viewMatrix.at(0, 3), viewMatrix.at(1, 3), viewMatrix.at(2, 3)};
    const Gear::Mat4& puppetMatrix = player.puppetMatrix();
    const Gear::Vec3 sight{puppetMatrix.at(0, 1), puppetMatrix.at(1, 1), puppetMatrix.at(2, 1)};
    const f32 span = dt * f32(frame > lastFrame ? frame - lastFrame : 1);
    const f32 moveX = (feet.x - lastFeet.x) / span;
    const f32 moveY = (feet.y - lastFeet.y) / span;

    lastFeet = feet;
    lastFrame = frame;

    // The feet's move over the span, across the view (lateral) and along its heading on the ground (forward)
    const f32 lateral = moveX * viewMatrix.at(0, 0) + moveY * viewMatrix.at(1, 0);
    const f32 headingX = viewMatrix.at(0, 1);
    const f32 headingY = viewMatrix.at(1, 1);
    const f32 headingLength = std::sqrt(headingX * headingX + headingY * headingY);
    const f32 forward = headingLength > 0 ? (moveX * headingX + moveY * headingY) / headingLength : 0.0f;
    const f32 moveSpeed = std::sqrt(moveX * moveX + moveY * moveY);

    // The row's columns: frame, time, behaviour, gait, speed, feet x y z, eye x y z, eye height, yaw, pitch, stamina,
    // field of view, roll, move speed, lateral, forward, move angle, ground report, ground timer, air time,
    // landing time
    std::printf(
        "%6u %7.3f %3d %4d %7.4f %8.3f %8.3f %8.3f %8.4f %8.4f %8.4f %8.4f %7.2f %7.4f %6.3f %6.3f %7.4f %7.4f %7.4f "
        "%7.4f %7.2f %3d %6.3f %6.3f %6.3f\n",
        frame, frame * dt, playerState.behaviour, playerState.gait,
        std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y), feet.x, feet.y, feet.z, eye.x, eye.y, eye.z,
        eye.z - feet.z, std::atan2(sight.y, sight.x) * kRadiansToDegrees, playerState.pitch, playerState.stamina,
        player.fovY() * kRadiansToDegrees, playerState.roll, moveSpeed, lateral, forward,
        moveSpeed > kMinimumMoveSpeed ? std::atan2(lateral, forward) * kRadiansToDegrees : 0.0f,
        dyn.hasGroundReport() ? 1 : 0, playerState.groundTimer, playerState.airTime, playerState.landingTime);

    if (videoLog) {
        const auto videos = player.eventVideoFrames();
        std::printf("%6u videos %zu flow %#x world %08X\n", frame, videos.size(), player.flowState(),
                    player.levelState());

        for (const auto& video : videos) {
            if (video.frame) {
                std::printf("%6u video target %08X display %u full %d time %.3f\n", frame, video.textureKey,
                            video.display, int(video.fullScreen), video.frame->time);
            }
        }
    }

    // Each co-op name tag's place in five windows (16:9, taller, wider, a laptop's, a laptop's full screen): the overlay's
    // (NameTagPlace) and the game's own projection's, CAM_View3Dto2D's 0..1 across the game's viewport of that window
    if (nameTagPlaces) {
        if (const coop::Session* session = PlayerSession::coopSession()) {
            constexpr u32 kSizes[][2] = {{1280, 720}, {1280, 1024}, {2560, 1080}, {1512, 982}, {3456, 2234}};
            const u32 ratio = LyN::K3D::renderGlobals().ratio;
            const Host::Overlay::TagView view = Host::Overlay::windowTagView(viewMatrix);
            for (int i = 0; i < session->nameTagCount(); i++) {
                coop::NameTag tag;
                if (!session->nameTag(i, tag)) continue;
                const Gear::Vec3 point{tag.position[0], tag.position[1], tag.position[2]};
                Gear::Vec3 game{};
                LyN::Camera::CAM_View3Dto2D(i64(LyN::Camera::windowView()), &point, &game);
                for (const auto& size : kSizes) {
                    Host::Overlay::TagPlace place;
                    if (!Host::Overlay::nameTagPlace(view, ratio, size[0], size[1], point, &place)) continue;
                    const LyN::K3D::Viewport viewport = LyN::K3D::displayViewport(ratio, size[0], size[1]);
                    std::printf("%6u name tag %s place %ux%u ours %.2f,%.2f game %.2f,%.2f\n", frame, tag.text, size[0],
                                size[1], place.x, place.y, f32(viewport.x) + game.x * f32(viewport.width),
                                f32(viewport.y) + game.y * f32(viewport.height));
                }
            }
        }
    }

    if (viewLog) {
        const f32 viewSightX = viewMatrix.at(0, 1);
        const f32 viewSightY = viewMatrix.at(1, 1);
        const f32 viewSightZ = viewMatrix.at(2, 1);

        std::printf("%6u view yaw %.3f pitch %.3f\n", frame, std::atan2(viewSightY, viewSightX) * kRadiansToDegrees,
                    std::asin(std::fmax(-1.0f, std::fmin(1.0f, viewSightZ))) * kRadiansToDegrees);

        // The scanner's pad while it renders: its position from the view's, along the view's
        // X (across), Y (ahead) and Z (up)
        if (const LyN::Objects::GameObject* pad = player.scannerPad(); pad && pad->controlRenderGet()) {
            const f32 deltaX = pad->matrix.m[12] - viewMatrix.m[12];
            const f32 deltaY = pad->matrix.m[13] - viewMatrix.m[13];
            const f32 deltaZ = pad->matrix.m[14] - viewMatrix.m[14];

            std::printf("%6u view pad across %.3f ahead %.3f up %.3f\n", frame,
                        deltaX * viewMatrix.m[0] + deltaY * viewMatrix.m[1] + deltaZ * viewMatrix.m[2],
                        deltaX * viewMatrix.m[4] + deltaY * viewMatrix.m[5] + deltaZ * viewMatrix.m[6],
                        deltaX * viewMatrix.m[8] + deltaY * viewMatrix.m[9] + deltaZ * viewMatrix.m[10]);
        }
    }

    if (anim) {
        LyN::Objects::GameObject* puppet = player.puppetObject();
        auto* actions =
            puppet ? static_cast<LyN::Actions::Modifier*>(puppet->modifier(LyN::Actions::kComponent, 0)) : nullptr;
        auto* skeleton =
            puppet ? static_cast<LyN::Skeleton::Modifier*>(puppet->modifier(LyN::Skeleton::kComponent, 0)) : nullptr;

        if (actions && skeleton) {
            // A node of the action tree as text: B<ratio>(<child>,<child>) for a blend, A<number>[<ratio>,...] for an
            // action with its current item's ratio and variables, T<type> for any other node
            std::function<std::string(const LyN::Actions::Node*)> describe =
                [&](const LyN::Actions::Node* node) -> std::string {
                if (!node) return "-";

                if (node->type == LyN::Actions::Node::kBlend) {
                    const auto* blend = static_cast<const LyN::Actions::NodeBlend*>(node);
                    return Gear::format("B%.7g(%s,%s)", blend->r,
                                        describe(node->children.size() > 0 ? node->children[0] : nullptr).c_str(),
                                        describe(node->children.size() > 1 ? node->children[1] : nullptr).c_str());
                }

                if (node->type != LyN::Actions::Node::kAction) return Gear::format("T%u", node->type);

                const auto* action = static_cast<const LyN::Actions::NodeAction*>(node);
                std::string text = Gear::format(
                    "A%d[%.7g", action->number == kNoActionNumber ? -1 : int(action->number), action->ratio);
                if (const auto* item = static_cast<const LyN::Actions::NodeItem*>(action->currentItem())) {
                    auto& itemTree = const_cast<LyN::Actions::NodeItem*>(item)->itemTree;
                    text += Gear::format(",%.7g,", itemTree.root ? itemTree.root->ratio : -1.0f);

                    for (u32 k = 0; k < kItemTreeVariableCount; k++) {
                        if (const LyN::Actions::TreeData::Variable* variable = itemTree.variable(k))
                            text += Gear::format("%s%.7g", k ? "/" : "", std::bit_cast<f32>(variable->value[0]));
                    }
                }

                return text + "]";
            };

            const Gear::Mat4 camProp = skeleton->boneDrawn(kCamProp1Bone);  // CamProp1
            std::string leaves, branches;
            for (const LyN::EdgeAnimation::Leaf& leaf : actions->tree().leaves) {
                leaves += Gear::format("%s%08X:%.9g", leaves.empty() ? "" : ",",
                                       actions->kit() ? actions->kit()->trackListKey(leaf.animation) : 0, leaf.time);
            }

            for (const LyN::EdgeAnimation::Branch& branch : actions->tree().branches) {
                branches +=
                    Gear::format("%s%X:%X:%.9g", branches.empty() ? "" : ",", branch.left, branch.right, branch.alpha);
            }

            std::printf(
                "%6s anim act %d spd %.6f tree %s cam %.6f,%.6f,%.6f fwd %.6f,%.6f,%.6f leaves %s branches %s\n", "",
                playerState.action, playerState.animSpeed, describe(actions->tree().root).c_str(), camProp.at(0, 3),
                camProp.at(1, 3), camProp.at(2, 3), camProp.at(0, 1), camProp.at(1, 1), camProp.at(2, 1),
                leaves.empty() ? "-" : leaves.c_str(), branches.empty() ? "-" : branches.c_str());

            if (animSignalList >= 0) {
                // The live signals of a list: 6009 (0x1779) is the one that keeps the crouch's hips curve off
                // (0x10075D00), which the crouch grab's three actions carry (docs/gameplay/zombies.md, the
                // crouch-area grab's gaps)
                const auto* live = actions->signals().list(u32(animSignalList));
                std::printf("%6s signals %lld live %zu\n", "", static_cast<long long>(animSignalList),
                            live ? live->size() : size_t(0));
            }
        }
    }

    if (interact) {
        // The interactions: the prompt, player 0's selection, the actor's current interaction and
        // crouch area, the interaction behaviours running
        auto objectName = [&](OBJ* object) {
            return object ? library.nameOf(LyN::Objects::GameObject::from(object)->key()) : std::string("-");
        };

        // and how many nodes the puppet's action tree holds and sound instances live (what an
        // interaction leaves behind, if anything)
        LyN::Objects::GameObject* puppet = player.puppetObject();
        auto* actions =
            puppet ? static_cast<LyN::Actions::Modifier*>(puppet->modifier(LyN::Actions::kComponent, 0)) : nullptr;

        std::printf("%6s interact prompt \"%s\" sel %s cur %s area %s beh [%s] nodes %zu sounds %zu\n", "",
                    playerState.prompt, objectName(playerState.selectedObject).c_str(),
                    objectName(playerState.interactionObject).c_str(), objectName(playerState.crouchAreaObject).c_str(),
                    playerState.behaviours, actions ? actions->tree().nodeCount() : 0,
                    sound ? sound->instanceCount() : 0);
    }

    if (reports) dynReports(dyn);

    if (breath && sound) {
        // The breath list, the Stamina (10) and MC_State (7) switches (global: owner 0), and the
        // breath instance's voices: level (mB, with the user inserts' part) and wave
        const auto instance = LyN::Sound::System::InstanceId(playerState.breathInstance);
        std::string voices;
        for (const LyN::Sound::System::VoiceInfo& voice : sound->voices(instance)) {
            if (!voice.snapshot) {
                voices += Gear::format(" %d mB (user %d) %s", voice.level, voice.userVolume,
                                       library.nameOf(voice.waveKey).c_str());
            }
        }

        std::printf("%6s breath low %d item %d playing %d p5 %.4f Stamina %u MC_State %u bump %d%s\n", "",
                    playerState.staminaLow ? 1 : 0, playerState.breathItem,
                    instance && sound->playing(instance) ? 1 : 0, sound->instanceParam(instance, 5),
                    sound->switchValue(0, 10), sound->switchValue(0, 7), playerState.wallBumped ? 1 : 0,
                    voices.c_str());
    }

    if (switches && sound) {
        // The enemy manager's switches (global: owner 0): MC_State (7), Weapon_Level (9)
        std::printf("%6s switches MC_State %u Weapon_Level %u\n", "", sound->switchValue(0, 7),
                    sound->switchValue(0, 9));
    }

    if (melee) {
        // The health, then the weapon in use and the front kick: their machines' states, their
        // puppets' actions, the shots counted and the entities reached; aiming; the action's
        // ratio and speed (the puppet's node)
        LyN::Objects::GameObject* puppet = player.puppetObject();
        auto* actions =
            puppet ? static_cast<LyN::Actions::Modifier*>(puppet->modifier(LyN::Actions::kComponent, 0)) : nullptr;
        f32 ratio = -1.0f;

        if (actions && actions->tree().root && actions->tree().root->type == LyN::Actions::Node::kAction)
            ratio = static_cast<const LyN::Actions::NodeAction*>(actions->tree().root)->ratio;

        auto objectName = [&](OBJ* object) {
            return object ? library.nameOf(LyN::Objects::GameObject::from(object)->key()) : std::string("-");
        };

        std::printf(
            "%6s melee hp %.3f/%.1f dead %d heart %d beh [%s] aim %d act %d ratio %.4f speed %.4f weapon %s st %d "
            "pact %d shots %u reached %u kick st %d pact %d shots %u reached %u\n",
            "", playerState.health, playerState.maxHealth, playerState.dead ? 1 : 0, playerState.heartbeatItem,
            playerState.behaviours, playerState.aiming ? 1 : 0, playerState.action, ratio, playerState.actionSpeed,
            objectName(playerState.weaponObject).c_str(), playerState.weaponState, playerState.weaponPuppetAction,
            playerState.weaponShots, playerState.weaponEntitiesHit, playerState.kickState, playerState.kickPuppetAction,
            playerState.kickShots, playerState.kickEntitiesHit);

        // The weapon in use's puppet as the engine plays it: its action tree's action and ratio
        // (as the arms' above), whether its visual draws with its own skeleton, and the bone
        // its pose moved furthest from the bind pose (its slide, magazine or bolt), in mm
        if (playerState.weaponPuppetObject) {
            LyN::Objects::GameObject* weaponPuppet = LyN::Objects::GameObject::from(playerState.weaponPuppetObject);
            auto* weaponActions =
                static_cast<LyN::Actions::Modifier*>(weaponPuppet->modifier(LyN::Actions::kComponent, 0));
            auto* weaponSkeleton =
                static_cast<LyN::Skeleton::Modifier*>(weaponPuppet->modifier(LyN::Skeleton::kComponent, 0));
            std::string tree = "-";

            if (weaponActions && weaponActions->tree().root &&
                weaponActions->tree().root->type == LyN::Actions::Node::kAction) {
                const auto* action = static_cast<const LyN::Actions::NodeAction*>(weaponActions->tree().root);
                tree = Gear::format("A%d[%.4f]", action->number == kNoActionNumber ? -1 : int(action->number),
                                    action->ratio);
            }

            // Whether the weapon's skinned visual draws with its own skeleton (1), another (2) or none (0)
            int ownSkeleton = 0;
            for (const auto& modifier : weaponPuppet->modifiers()) {
                if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get());
                    visual && visual->skinned()) {
                    if (visual->skinSkeleton() == weaponSkeleton)
                        ownSkeleton = 1;
                    else if (visual->skinSkeleton())
                        ownSkeleton = 2;
                }
            }

            std::string moved = "-";
            if (weaponSkeleton) {
                const std::vector<Gear::Mat4>& owners = weaponSkeleton->owners();
                const LyN::Skeleton::Skeleton& skeletonData = weaponSkeleton->skeleton();
                f32 best = 0.0f;

                for (size_t i = 0; i < owners.size() && i < skeletonData.invBind().size(); i++) {
                    const Gear::Mat4 bind = LyN::Math::invertAffine(skeletonData.invBind()[i]);
                    const f32 deltaX = owners[i].m[12] - bind.m[12];
                    const f32 deltaY = owners[i].m[13] - bind.m[13];
                    const f32 deltaZ = owners[i].m[14] - bind.m[14];
                    const f32 distance =
                        std::sqrt(deltaX * deltaX + deltaY * deltaY + deltaZ * deltaZ) * kMetresToMillimetres;

                    if (distance > best + kBoneMovedMinimumStep) {
                        best = distance;
                        moved = Gear::format("%s %.1f", skeletonData.bones()[i].name.c_str(), distance);
                    }
                }
            }

            // (a nested ternary in the call: an if chain into a variable compiles to other instructions)
            std::printf("%6s wpup %s act %d tree %s skin %s moved %s\n", "",
                        library.nameOf(weaponPuppet->key()).c_str(), playerState.weaponPuppetAction, tree.c_str(),
                        ownSkeleton == 1   ? "own"
                        : ownSkeleton == 2 ? "other"
                                           : "none",
                        moved.c_str());

            // The double-barrelled shotgun's shells: each one's render bit and its distance from
            // its bone (mm), then +0x374 / +0x380
            static const char* const kShellNames[kShellCount] = {"L", "Lfx", "R", "Rfx"};

            // The bone each shell sits on, in the order of kShellNames
            //                                         L           Lfx         R           Rfx
            static const u32 kShellBones[kShellCount] = {0x78A9653F, 0x7A7BA4E8, 0x41C77FC1, 0x3EFBECB5};
            std::string shells;

            for (int i = 0; i < kShellCount; i++) {
                if (!playerState.weaponCartridges[i]) {
                    shells += Gear::format(" %s -", kShellNames[i]);
                    continue;
                }

                const LyN::Objects::GameObject* cartridge =
                    LyN::Objects::GameObject::from(playerState.weaponCartridges[i]);
                f32 distance = -1.0f;

                if (weaponSkeleton) {
                    const Gear::Mat4 bone = weaponPuppet->matrix * weaponSkeleton->boneDrawn(kShellBones[i]);
                    const f32 deltaX = cartridge->matrix.m[12] - bone.m[12];
                    const f32 deltaY = cartridge->matrix.m[13] - bone.m[13];
                    const f32 deltaZ = cartridge->matrix.m[14] - bone.m[14];

                    distance = std::sqrt(deltaX * deltaX + deltaY * deltaY + deltaZ * deltaZ) * kMetresToMillimetres;
                }

                shells +=
                    Gear::format(" %s %d %.1f", kShellNames[i],
                                 (cartridge->control & LyN::Objects::GameObject::kControlRender) ? 1 : 0, distance);
            }

            if (playerState.weaponCartridges[0] || playerState.weaponCartridges[1] || playerState.weaponCartridges[2] ||
                playerState.weaponCartridges[3]) {
                std::printf("%6s shells%s shown %d %d\n", "", shells.c_str(),
                            playerState.weaponCartridgeLeftShown ? 1 : 0,
                            playerState.weaponCartridgeRightShown ? 1 : 0);
            }
        }

        // A fire-arm in use: its clip, reserve, the reload's flags, handling and recoil
        if (playerState.weaponFireArm) {
            std::printf(
                "%6s gun clip %d/%d reserve %d flags 0x%x request %d category %d level %d recoil gauge %.4f at shot "
                "%.4f kick %.4f yaw %.4f\n",
                "", playerState.weaponClip, playerState.weaponClipCapacity, playerState.weaponReserve,
                playerState.weaponFlags, playerState.reloadRequested ? 1 : 0, playerState.weaponCategory,
                playerState.weaponLevel, playerState.recoilGauge, playerState.recoilGaugeAtShot,
                playerState.recoilPitch * kRadiansToDegrees, playerState.recoilYaw * kRadiansToDegrees);
        }
    }

    if (assist) {
        std::printf(
            "%6s assist helpers %d target %d dist %7.3f ratio %6.3f strength %7.4f blend %5.3f strafe %8.5f turn %5.3f "
            "snap %d t %5.3f rate %8.5f %8.5f look %9.6f %9.6f\n",
            "", playerState.assistHelpers, playerState.assistTarget ? 1 : 0, playerState.assistDistance,
            playerState.assistRatio, playerState.assistStrength, playerState.assistBlend, playerState.assistStrafe,
            playerState.assistTurnFactor, playerState.assistSnapOn ? 1 : 0, playerState.assistSnapTimer,
            playerState.yawRate, playerState.pitchRate, playerState.lookYaw, playerState.lookPitch);
    }

    if (cinematicLog) {
        // A line whenever the sequence check (0x10288D60) or the third-person puppet changes
        const u32 cinematicState = (playerState.cinematicLocksInputs ? 1u : 0u) | (playerState.thirdPerson ? 2u : 0u) |
                                   (u32(playerState.actionSet) << 2);
        if (cinematicState != cinematicLogLast) {
            cinematicLogLast = cinematicState;
            std::printf("%6u %7.3f cinematic locks inputs %d third person %d action set %d\n", frame, frame * dt,
                        playerState.cinematicLocksInputs ? 1 : 0, playerState.thirdPerson ? 1 : 0,
                        playerState.actionSet);
        }
    }

    if (torch) {
        const std::vector<LyN::K3D::LightItem> items = player.lightItems();
        std::string lightList;
        for (const LyN::K3D::LightItem& item : items)
            lightList += Gear::format("%s%.3f", lightList.empty() ? "" : " ", item.multiplier);

        if (!items.empty()) {
            const LyN::K3D::SceneLight& light = items.front().placed;
            lightList += Gear::format(" at %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f", light.position.x, light.position.y,
                                      light.position.z, light.direction.x, light.direction.y, light.direction.z);
        }

        std::printf("%6s torch on %d high %d battery %7.3f f %6.3f lights %s\n", "", playerState.torchOn ? 1 : 0,
                    playerState.torchHighBeam ? 1 : 0, playerState.torchBattery, playerState.torchFactor,
                    lightList.empty() ? "-" : lightList.c_str());
    }

    if (lights) {
        for (const LyN::K3D::LightItem& item : player.lightItems()) {
            std::printf("%6s light %08X %s multiplier %.3f at %.3f,%.3f,%.3f\n", "", item.placed.objectKey,
                        library.nameOf(item.placed.objectKey).c_str(), item.multiplier, item.placed.position.x,
                        item.placed.position.y, item.placed.position.z);
        }
    }
}

}  // namespace Host::Tools
