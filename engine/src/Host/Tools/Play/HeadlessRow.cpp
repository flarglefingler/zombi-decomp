// The per-frame row of the player's state (and the option lines that go with it: --videos, --view, --anim, --interact, --reports,
// --breath, --switches, --melee, --assist, --cinematic-locks, --torch, --lights).
// Was: the old headlessMain's feetOf, dynReports and print.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

Gear::Vec3 HeadlessRun::feetOf() {
    PlayerSession& player = *player_;

    const Gear::Mat4& m = player.puppetMatrix();
    return Gear::Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)};
}

// --reports: a DYN's spheres (on or off: ZDM flag 2) and the kept reports of its last apply,
// oldest first, with the collision object each came from
void HeadlessRun::dynReports(const LyN::Dynamics::Dyn& d) {
    std::string zdms;
    for (size_t i = 0; i < d.zdmCount(); i++) zdms += (d.zdm(i).flags & 2) ? '-' : char('0' + i);
    std::printf("%6s reports zdm [%s] passes %u%s\n", "", zdms.c_str(), d.lastIterations(),
                (d.flags() & LyN::Dynamics::flag::IterationsExhausted) ? " exhausted" : "");
    for (const LyN::Dynamics::Dyn::Report* r : d.keptReports()) {
        const auto* inst = static_cast<const LyN::CollisionObject::Instance*>(r->cob);
        std::printf("%6s report %s zdm %u %s (%08X) tri %u/%u n %.4f %.4f %.4f at %.4f %.4f %.4f%s\n", "",
                    (r->flags & LyN::Dynamics::kGround) ? "ground" : "wall", r->zdm, inst ? inst->name.c_str() : "?",
                    inst ? inst->objectKey : 0, r->element, r->triangle, r->triangleNormal.x, r->triangleNormal.y,
                    r->triangleNormal.z, r->point.x, r->point.y, r->point.z,
                    (r->flags & LyN::Dynamics::contact::Embedded) ? " embedded" : "");
    }
}

void HeadlessRun::print(u32 frame) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    std::unique_ptr<LyN::Sound::System>& sound = *sound_;
    const f32& dt = dt_;

    if (!player.puppetObject()) {  // the session's player gone (back to the front end): the window's view
        const LyN::Camera::View* view = LyN::Camera::view(u32(LyN::Camera::windowView()));
        if (view)
            std::printf("%6u %7.3f no player, view camera %d %.3f %.3f %.3f sight %.3f %.3f %.3f\n", frame, frame * dt,
                        int(view->hasCamera), view->matrix.at(0, 3), view->matrix.at(1, 3), view->matrix.at(2, 3),
                        view->matrix.at(0, 1), view->matrix.at(1, 1), view->matrix.at(2, 1));
        else
            std::printf("%6u %7.3f no player\n", frame, frame * dt);

        return;
    }

    const PlayerState p = player.state();
    const LyN::Dynamics::Dyn& d = player.puppetDyn();
    const Gear::Vec3 v = d.speed();
    const Gear::Vec3 feet = feetOf();
    const Gear::Mat4& cam = player.viewMatrix();
    const Gear::Vec3 eye{cam.at(0, 3), cam.at(1, 3), cam.at(2, 3)};
    const Gear::Mat4& pm = player.puppetMatrix();
    const Gear::Vec3 s{pm.at(0, 1), pm.at(1, 1), pm.at(2, 1)};
    const f32 span = dt * f32(frame > lastFrame ? frame - lastFrame : 1);
    const f32 mx = (feet.x - lastFeet.x) / span, my = (feet.y - lastFeet.y) / span;

    lastFeet = feet;
    lastFrame = frame;
    const f32 lat = mx * cam.at(0, 0) + my * cam.at(1, 0);
    const f32 fx = cam.at(0, 1), fy = cam.at(1, 1), fl = std::sqrt(fx * fx + fy * fy);
    const f32 fwd = fl > 0 ? (mx * fx + my * fy) / fl : 0.0f;
    const f32 mv = std::sqrt(mx * mx + my * my);

    std::printf(
        "%6u %7.3f %3d %4d %7.4f %8.3f %8.3f %8.3f %8.4f %8.4f %8.4f %8.4f %7.2f %7.4f %6.3f %6.3f %7.4f %7.4f %7.4f "
        "%7.4f %7.2f %3d %6.3f %6.3f %6.3f\n",
        frame, frame * dt, p.behaviour, p.gait, std::sqrt(v.x * v.x + v.y * v.y), feet.x, feet.y, feet.z, eye.x, eye.y,
        eye.z, eye.z - feet.z, std::atan2(s.y, s.x) * 57.29578f, p.pitch, p.stamina, player.fovY() * 57.29578f, p.roll,
        mv, lat, fwd, mv > 1e-4f ? std::atan2(lat, fwd) * 57.29578f : 0.0f, d.hasGroundReport() ? 1 : 0, p.groundTimer,
        p.airTime, p.landingTime);
    if (videoLog) {
        const auto videos = player.eventVideoFrames();
        std::printf("%6u videos %zu flow %#x world %08X\n", frame, videos.size(), player.flowState(),
                    player.levelState());
        for (const auto& video : videos)
            if (video.frame)
                std::printf("%6u video target %08X display %u full %d time %.3f\n", frame, video.textureKey,
                            video.display, int(video.fullScreen), video.frame->time);
    }

    if (viewLog) {
        const f32 sx = cam.at(0, 1), sy = cam.at(1, 1), sz = cam.at(2, 1);
        std::printf("%6u view yaw %.3f pitch %.3f\n", frame, std::atan2(sy, sx) * 57.29578f,
                    std::asin(std::fmax(-1.0f, std::fmin(1.0f, sz))) * 57.29578f);

        // The scanner's pad while it renders: its position from the view's, along the view's
        // X (across), Y (ahead) and Z (up)
        if (const LyN::Objects::GameObject* pad = player.scannerPad(); pad && pad->controlRenderGet()) {
            const f32 dx = pad->matrix.m[12] - cam.m[12], dy = pad->matrix.m[13] - cam.m[13],
                      dz = pad->matrix.m[14] - cam.m[14];
            std::printf("%6u view pad across %.3f ahead %.3f up %.3f\n", frame,
                        dx * cam.m[0] + dy * cam.m[1] + dz * cam.m[2], dx * cam.m[4] + dy * cam.m[5] + dz * cam.m[6],
                        dx * cam.m[8] + dy * cam.m[9] + dz * cam.m[10]);
        }
    }

    if (anim) {
        LyN::Objects::GameObject* o = player.puppetObject();
        auto* kit = o ? static_cast<LyN::Actions::Modifier*>(o->modifier(LyN::Actions::kComponent, 0)) : nullptr;
        auto* skeleton = o ? static_cast<LyN::Skeleton::Modifier*>(o->modifier(LyN::Skeleton::kComponent, 0)) : nullptr;

        if (kit && skeleton) {
            std::function<std::string(const LyN::Actions::Node*)> describe =
                [&](const LyN::Actions::Node* n) -> std::string {
                if (!n) return "-";
                if (n->type == LyN::Actions::Node::kBlend) {
                    const auto* b = static_cast<const LyN::Actions::NodeBlend*>(n);
                    return Gear::format("B%.7g(%s,%s)", b->r,
                                        describe(n->children.size() > 0 ? n->children[0] : nullptr).c_str(),
                                        describe(n->children.size() > 1 ? n->children[1] : nullptr).c_str());
                }
                if (n->type != LyN::Actions::Node::kAction) return Gear::format("T%u", n->type);
                const auto* a = static_cast<const LyN::Actions::NodeAction*>(n);
                std::string s = Gear::format("A%d[%.7g", a->number == 0xFFFF ? -1 : int(a->number), a->ratio);
                if (const auto* item = static_cast<const LyN::Actions::NodeItem*>(a->currentItem())) {
                    auto& itemTree = const_cast<LyN::Actions::NodeItem*>(item)->itemTree;
                    s += Gear::format(",%.7g,", itemTree.root ? itemTree.root->ratio : -1.0f);
                    for (u32 k = 0; k < 4; k++)
                        if (const LyN::Actions::TreeData::Variable* v = itemTree.variable(k))
                            s += Gear::format("%s%.7g", k ? "/" : "", std::bit_cast<f32>(v->value[0]));
                }
                return s + "]";
            };
            const Gear::Mat4 cp = skeleton->boneDrawn(0x9FD413BF);  // CamProp1
            std::string leaves, branches;
            for (const LyN::EdgeAnimation::Leaf& l : kit->tree().leaves)
                leaves += Gear::format("%s%08X:%.9g", leaves.empty() ? "" : ",",
                                       kit->kit() ? kit->kit()->trackListKey(l.animation) : 0, l.time);
            for (const LyN::EdgeAnimation::Branch& b : kit->tree().branches)
                branches += Gear::format("%s%X:%X:%.9g", branches.empty() ? "" : ",", b.left, b.right, b.alpha);
            std::printf(
                "%6s anim act %d spd %.6f tree %s cam %.6f,%.6f,%.6f fwd %.6f,%.6f,%.6f leaves %s branches %s\n", "",
                p.action, p.animSpeed, describe(kit->tree().root).c_str(), cp.at(0, 3), cp.at(1, 3), cp.at(2, 3),
                cp.at(0, 1), cp.at(1, 1), cp.at(2, 1), leaves.empty() ? "-" : leaves.c_str(),
                branches.empty() ? "-" : branches.c_str());
            if (animSignalList >= 0) {
                // The live signals of a list: 6009 (0x1779) is the one that keeps the crouch's hips curve off
                // (0x10075D00), which the crouch grab's three actions carry (docs/gameplay/zombies.md, the
                // crouch-area grab's gaps)
                const auto* live = kit->signals().list(u32(animSignalList));
                std::printf("%6s signals %lld live %zu\n", "", static_cast<long long>(animSignalList),
                            live ? live->size() : size_t(0));
            }
        }
    }

    if (interact) {
        // The interactions: the prompt, player 0's selection, the actor's current interaction and
        // crouch area, the interaction behaviours running
        auto name = [&](OBJ* o) { return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-"); };

        // and how many nodes the puppet's action tree holds and sound instances live (what an
        // interaction leaves behind, if anything)
        LyN::Objects::GameObject* po = player.puppetObject();
        auto* pk = po ? static_cast<LyN::Actions::Modifier*>(po->modifier(LyN::Actions::kComponent, 0)) : nullptr;
        std::printf("%6s interact prompt \"%s\" sel %s cur %s area %s beh [%s] nodes %zu sounds %zu\n", "", p.prompt,
                    name(p.selectedObject).c_str(), name(p.interactionObject).c_str(), name(p.crouchAreaObject).c_str(),
                    p.behaviours, pk ? pk->tree().nodeCount() : 0, sound ? sound->instanceCount() : 0);
    }

    if (reports) dynReports(d);
    if (breath && sound) {
        // The breath list, the Stamina (10) and MC_State (7) switches (global: owner 0), and the
        // breath instance's voices: level (mB, with the user inserts' part) and wave
        const auto id = LyN::Sound::System::InstanceId(p.breathInstance);
        std::string voices;
        for (const LyN::Sound::System::VoiceInfo& v : sound->voices(id))
            if (!v.snapshot)
                voices += Gear::format(" %d mB (user %d) %s", v.level, v.userVolume, lib.nameOf(v.waveKey).c_str());
        std::printf("%6s breath low %d item %d playing %d p5 %.4f Stamina %u MC_State %u bump %d%s\n", "",
                    p.staminaLow ? 1 : 0, p.breathItem, id && sound->playing(id) ? 1 : 0, sound->instanceParam(id, 5),
                    sound->switchValue(0, 10), sound->switchValue(0, 7), p.wallBumped ? 1 : 0, voices.c_str());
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
        LyN::Objects::GameObject* po = player.puppetObject();
        auto* pk = po ? static_cast<LyN::Actions::Modifier*>(po->modifier(LyN::Actions::kComponent, 0)) : nullptr;
        f32 ratio = -1.0f;

        if (pk && pk->tree().root && pk->tree().root->type == LyN::Actions::Node::kAction)
            ratio = static_cast<const LyN::Actions::NodeAction*>(pk->tree().root)->ratio;
        auto nameOf = [&](OBJ* o) {
            return o ? lib.nameOf(LyN::Objects::GameObject::from(o)->key()) : std::string("-");
        };
        std::printf(
            "%6s melee hp %.3f/%.1f dead %d heart %d beh [%s] aim %d act %d ratio %.4f speed %.4f weapon %s st %d "
            "pact %d shots %u reached %u kick st %d pact %d shots %u reached %u\n",
            "", p.health, p.maxHealth, p.dead ? 1 : 0, p.heartbeatItem, p.behaviours, p.aiming ? 1 : 0, p.action, ratio,
            p.actionSpeed, nameOf(p.weaponObject).c_str(), p.weaponState, p.weaponPuppetAction, p.weaponShots,
            p.weaponEntitiesHit, p.kickState, p.kickPuppetAction, p.kickShots, p.kickEntitiesHit);

        // The weapon in use's puppet as the engine plays it: its action tree's action and ratio
        // (as the arms' above), whether its visual draws with its own skeleton, and the bone
        // its pose moved furthest from the bind pose (its slide, magazine or bolt), in mm
        if (p.weaponPuppetObject) {
            LyN::Objects::GameObject* wo = LyN::Objects::GameObject::from(p.weaponPuppetObject);
            auto* wk = static_cast<LyN::Actions::Modifier*>(wo->modifier(LyN::Actions::kComponent, 0));
            auto* ws = static_cast<LyN::Skeleton::Modifier*>(wo->modifier(LyN::Skeleton::kComponent, 0));
            std::string tree = "-";

            if (wk && wk->tree().root && wk->tree().root->type == LyN::Actions::Node::kAction) {
                const auto* a = static_cast<const LyN::Actions::NodeAction*>(wk->tree().root);
                tree = Gear::format("A%d[%.4f]", a->number == 0xFFFF ? -1 : int(a->number), a->ratio);
            }

            int own = 0;
            for (const auto& m : wo->modifiers())
                if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()); v && v->skinned())
                    own = v->skinSkeleton() == ws ? 1 : v->skinSkeleton() ? 2 : own;
            std::string moved = "-";
            if (ws) {
                const std::vector<Gear::Mat4>& owners = ws->owners();
                const LyN::Skeleton::Skeleton& sk = ws->skeleton();
                f32 best = 0.0f;

                for (size_t i = 0; i < owners.size() && i < sk.invBind().size(); i++) {
                    const Gear::Mat4 bind = LyN::Math::invertAffine(sk.invBind()[i]);
                    const f32 dx = owners[i].m[12] - bind.m[12], dy = owners[i].m[13] - bind.m[13],
                              dz = owners[i].m[14] - bind.m[14];
                    const f32 d = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0f;

                    if (d > best + 0.05f) {
                        best = d;
                        moved = Gear::format("%s %.1f", sk.bones()[i].name.c_str(), d);
                    }
                }
            }

            std::printf("%6s wpup %s act %d tree %s skin %s moved %s\n", "", lib.nameOf(wo->key()).c_str(),
                        p.weaponPuppetAction, tree.c_str(),
                        own == 1   ? "own"
                        : own == 2 ? "other"
                                   : "none",
                        moved.c_str());

            // The double-barrelled shotgun's shells: each one's render bit and its distance from
            // its bone (mm), then +0x374 / +0x380
            static const char* const kShell[4] = {"L", "Lfx", "R", "Rfx"};
            static const u32 kShellBone[4] = {0x78A9653F, 0x7A7BA4E8, 0x41C77FC1, 0x3EFBECB5};
            std::string shells;

            for (int i = 0; i < 4; i++) {
                if (!p.weaponCartridges[i]) {
                    shells += Gear::format(" %s -", kShell[i]);
                    continue;
                }

                const LyN::Objects::GameObject* c = LyN::Objects::GameObject::from(p.weaponCartridges[i]);
                f32 d = -1.0f;
                if (ws) {
                    const Gear::Mat4 b = wo->matrix * ws->boneDrawn(kShellBone[i]);
                    const f32 dx = c->matrix.m[12] - b.m[12], dy = c->matrix.m[13] - b.m[13],
                              dz = c->matrix.m[14] - b.m[14];

                    d = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0f;
                }

                shells += Gear::format(" %s %d %.1f", kShell[i],
                                       (c->control & LyN::Objects::GameObject::kControlRender) ? 1 : 0, d);
            }

            if (p.weaponCartridges[0] || p.weaponCartridges[1] || p.weaponCartridges[2] || p.weaponCartridges[3])
                std::printf("%6s shells%s shown %d %d\n", "", shells.c_str(), p.weaponCartridgeLeftShown ? 1 : 0,
                            p.weaponCartridgeRightShown ? 1 : 0);
        }

        // A fire-arm in use: its clip, reserve, the reload's flags, handling and recoil
        if (p.weaponFireArm)
            std::printf(
                "%6s gun clip %d/%d reserve %d flags 0x%x request %d category %d level %d recoil gauge %.4f at shot "
                "%.4f kick %.4f yaw %.4f\n",
                "", p.weaponClip, p.weaponClipCapacity, p.weaponReserve, p.weaponFlags, p.reloadRequested ? 1 : 0,
                p.weaponCategory, p.weaponLevel, p.recoilGauge, p.recoilGaugeAtShot, p.recoilPitch * 57.29578f,
                p.recoilYaw * 57.29578f);
    }

    if (assist) {
        std::printf(
            "%6s assist helpers %d target %d dist %7.3f ratio %6.3f strength %7.4f blend %5.3f strafe %8.5f turn %5.3f "
            "snap %d t %5.3f rate %8.5f %8.5f look %9.6f %9.6f\n",
            "", p.assistHelpers, p.assistTarget ? 1 : 0, p.assistDistance, p.assistRatio, p.assistStrength,
            p.assistBlend, p.assistStrafe, p.assistTurnFactor, p.assistSnapOn ? 1 : 0, p.assistSnapTimer, p.yawRate,
            p.pitchRate, p.lookYaw, p.lookPitch);
    }

    if (cinematicLog) {
        // A line whenever the sequence check (0x10288D60) or the third-person puppet changes
        const u32 state = (p.cinematicLocksInputs ? 1u : 0u) | (p.thirdPerson ? 2u : 0u) | (u32(p.actionSet) << 2);
        if (state != cinematicLogLast) {
            cinematicLogLast = state;
            std::printf("%6u %7.3f cinematic locks inputs %d third person %d action set %d\n", frame, frame * dt,
                        p.cinematicLocksInputs ? 1 : 0, p.thirdPerson ? 1 : 0, p.actionSet);
        }
    }

    if (torch) {
        const std::vector<LyN::K3D::LightItem> items = player.lightItems();
        std::string lights;
        for (const LyN::K3D::LightItem& item : items)
            lights += Gear::format("%s%.3f", lights.empty() ? "" : " ", item.multiplier);
        if (!items.empty()) {
            const LyN::K3D::SceneLight& l = items.front().placed;
            lights += Gear::format(" at %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f", l.position.x, l.position.y, l.position.z,
                                   l.direction.x, l.direction.y, l.direction.z);
        }

        std::printf("%6s torch on %d high %d battery %7.3f f %6.3f lights %s\n", "", p.torchOn ? 1 : 0,
                    p.torchHighBeam ? 1 : 0, p.torchBattery, p.torchFactor, lights.empty() ? "-" : lights.c_str());
    }

    if (lights) {
        for (const LyN::K3D::LightItem& item : player.lightItems())
            std::printf("%6s light %08X %s multiplier %.3f at %.3f,%.3f,%.3f\n", "", item.placed.objectKey,
                        lib.nameOf(item.placed.objectKey).c_str(), item.multiplier, item.placed.position.x,
                        item.placed.position.y, item.placed.position.z);
    }
}

}  // namespace Host::Tools
