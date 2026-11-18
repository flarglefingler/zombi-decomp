// What --gore prints: the effects' events of a frame and the projector layers' projections.
//   goreCheck: one line per effect event the gamecode made this frame (an effect object spawned, its state changes,
//     its projector, its destruction, an impact on the environment, a part cut, the player's close headshot blood and
//     a hit's wound), the effects numbered fx1, fx2... in the order they were spawned (docs/gameplay/gore.md 13).
//   projectionsCheck: a line (and one per slot) whenever a run-time item's Projector layer's count or last slot
//     changes, as the frame's render update left them.
// Was: the old headlessMain's goreCheck and projectionsCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// How many of a Projector layer's slots a "gore   slot" line is printed for
constexpr u32 kProjectionSlotsPrinted = 4;

}  // namespace

// --gore: the effects' events of this frame, one line each
void HeadlessRun::goreCheck(u32 frame) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const GoreEvent& event : player.goreEvents()) {
        auto effectId = [&]() -> u32 {
            auto found = effectIds.find(event.objectSerial);
            return found == effectIds.end() ? 0 : found->second;
        };

        switch (event.kind) {
            case GoreEvent::kSpawn:
                ++effectCount;
                if (event.objectSerial) effectIds[event.objectSerial] = effectCount;

                std::printf("%6u %7.3f gore spawn fx%u %s by %s bone %08X pos %.4f,%.4f,%.4f X %.4f,%.4f,%.4f "
                            "Y %.4f,%.4f,%.4f Z %.4f,%.4f,%.4f\n",
                            frame, frame * dt, effectCount, lib.nameOf(event.templateKey).c_str(),
                            objName(event.owner).c_str(), event.bone, event.position.x, event.position.y,
                            event.position.z, event.axisX.x, event.axisX.y, event.axisX.z, event.axisY.x, event.axisY.y,
                            event.axisY.z, event.axisZ.x, event.axisZ.y, event.axisZ.z);

                break;
            case GoreEvent::kState:
                std::printf("%6u %7.3f gore fx%u state %d -> %d\n", frame, frame * dt, effectId(), event.from,
                            event.to);
                break;
            case GoreEvent::kDestroy:
                std::printf("%6u %7.3f gore fx%u destroyed\n", frame, frame * dt, effectId());
                effectIds.erase(event.objectSerial);
                break;
            case GoreEvent::kProjector:
                std::printf(
                    "%6u %7.3f gore fx%u projector %d %s size %.4f roll %.4f near %.3f far %.3f alpha %.3f origin "
                    "%.4f,%.4f,%.4f dir %.4f,%.4f,%.4f\n",
                    frame, frame * dt, effectId(), event.projector, lib.nameOf(event.templateKey).c_str(), event.size,
                    event.roll, event.nearPlane, event.farPlane, event.alpha, event.position.x, event.position.y,
                    event.position.z, event.axisZ.x, event.axisZ.y, event.axisZ.z);

                break;
            case GoreEvent::kProjectorAlpha:
                std::printf("%6u %7.3f gore fx%u projector %d alpha %.4f\n", frame, frame * dt, effectId(),
                            event.projector, event.alpha);
                break;
            case GoreEvent::kProjectorRelease:
                std::printf("%6u %7.3f gore fx%u projector %d released%s\n", frame, frame * dt, effectId(),
                            event.projector, event.to ? " at once" : "");
                break;
            case GoreEvent::kImpact:
                // (an impact's copy is spawned before the impact's line: name it now; a new number
                // even when the address is an earlier object's, which needn't have said it went)
                if (event.object && event.templateKey) {
                    ++effectCount;
                    if (event.objectSerial) effectIds[event.objectSerial] = effectCount;
                }

                std::printf(
                    "%6u %7.3f gore impact %s fx%u material %d weapon %d at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f "
                    "count %d\n",
                    frame, frame * dt, event.templateKey ? lib.nameOf(event.templateKey).c_str() : "-", effectId(),
                    event.material, event.weaponType, event.position.x, event.position.y, event.position.z,
                    event.axisZ.x, event.axisZ.y, event.axisZ.z, event.count);

                break;
            case GoreEvent::kRetire:
                std::printf("%6u %7.3f gore fx%u retired (count %d)\n", frame, frame * dt, effectId(), event.count);
                break;
            case GoreEvent::kCut:
                std::printf("%6u %7.3f gore cut %08X by %s\n", frame, frame * dt, event.bone,
                            objName(event.owner).c_str());
                break;
            case GoreEvent::kBlood: {
                // The player's close headshot blood: the camera's copy, the arms' and the weapon's
                // blood switched on
                std::string cameraBlood = "no camera blood";
                if (event.object) {
                    ++effectCount;
                    if (event.objectSerial) effectIds[event.objectSerial] = effectCount;
                    cameraBlood = Gear::format("fx%u %s", effectCount, lib.nameOf(event.templateKey).c_str());
                }

                std::printf("%6u %7.3f gore blood %s, arms %s, weapon %s, reads left %d\n", frame, frame * dt,
                            cameraBlood.c_str(),
                            event.count < 0 ? "none" : Gear::format("on (%d entries)", event.count).c_str(),
                            event.material < 0 ? "none" : Gear::format("on (%d levels)", event.material).c_str(),
                            event.to);

                break;
            }
            case GoreEvent::kBloodCamera:
                std::printf("%6u %7.3f gore blood fx%u on %s at %.4f,%.4f,%.4f\n", frame, frame * dt, effectId(),
                            objName(event.owner).c_str(), event.position.x, event.position.y, event.position.z);
                break;
            case GoreEvent::kBloodState:
                std::printf("%6u %7.3f gore blood arms opacity %.4f, reads left %d -> %d%s%s\n", frame, frame * dt,
                            event.alpha, event.from, event.to,
                            event.count < 0 ? "" : Gear::format(", arms off (%d entries)", event.count).c_str(),
                            event.material < 0 ? "" : Gear::format(", weapon off (%d levels)", event.material).c_str());

                break;
            case GoreEvent::kWound:
                std::printf("%6u %7.3f gore wound channel 0x%X region %d by %s bone %08X rank %d size %.4f roll %.4f "
                            "texture %08X %s at %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f entries %d\n",
                            frame, frame * dt, event.channel, event.region, objName(event.owner).c_str(), event.bone,
                            event.rank, event.size, event.roll, event.templateKey,
                            lib.nameOf(event.templateKey).c_str(), event.position.x, event.position.y, event.position.z,
                            event.axisZ.x, event.axisZ.y, event.axisZ.z, event.count);

                break;
            default:
                break;
        }
    }
}

// --gore: the run-time items' Projector layers' projections, a line when a layer's count or last
// slot changes
void HeadlessRun::projectionsCheck(u32 frame) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const LyN::K3D::VisualItem& item : player.visualItems())
        for (const LyN::K3D::MatAnimDraw& draw : item.matAnims)
            for (size_t layer = 0; layer < draw.layers.size(); layer++) {
                const LyN::K3D::MatAnimProjectorDraw* projector = draw.layers[layer].projector.get();
                if (!projector) continue;

                auto& lastSeen = projections[{item.objectKey, item.viiKey, draw.sub, u32(layer)}];
                if (lastSeen.first == projector->count && lastSeen.second == projector->lastSlot) continue;
                lastSeen = {projector->count, projector->lastSlot};

                std::printf("%6u %7.3f gore projections %s %s layer %zu count %u last %d\n", frame, frame * dt,
                            lib.nameOf(item.objectKey).c_str(), lib.nameOf(draw.layers[layer].mtaKey).c_str(), layer,
                            projector->count, projector->lastSlot);

                for (u32 k = 0; k < projector->count && k < kProjectionSlotsPrinted; k++) {
                    const LyN::K3D::MatAnimProjectorDraw::Slot& slot = projector->slots[k];

                    std::printf("%6u %7.3f gore   slot %u %08X %s rank %d origin %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f "
                                "fade %.3f bone offset %.4f\n",
                                frame, frame * dt, k, slot.texture, lib.nameOf(slot.texture).c_str(), slot.rank,
                                slot.origin.x, slot.origin.y, slot.origin.z, -slot.direction[0], -slot.direction[1],
                                -slot.direction[2], slot.fade, slot.boneOffset);
                }
            }
}

}  // namespace Host::Tools
