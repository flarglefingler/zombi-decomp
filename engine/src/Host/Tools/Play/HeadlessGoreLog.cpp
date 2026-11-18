// What --gore prints: the effects' events of a frame and the projector layers' projections.
// Was: the old headlessMain's goreCheck and projectionsCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

// --gore: the effects' events of this frame, one line each
void HeadlessRun::goreCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const GoreEvent& e : player.goreEvents()) {
        auto id = [&]() -> u32 {
            auto it = effectIds.find(e.objectSerial);
            return it == effectIds.end() ? 0 : it->second;
        };
        switch (e.kind) {
            case GoreEvent::kSpawn:
                ++effectCount;
                if (e.objectSerial) effectIds[e.objectSerial] = effectCount;
                std::printf("%6u %7.3f gore spawn fx%u %s by %s bone %08X pos %.4f,%.4f,%.4f X %.4f,%.4f,%.4f "
                            "Y %.4f,%.4f,%.4f Z %.4f,%.4f,%.4f\n",
                            f, f * dt, effectCount, lib.nameOf(e.templateKey).c_str(), objName(e.owner).c_str(), e.bone,
                            e.position.x, e.position.y, e.position.z, e.axisX.x, e.axisX.y, e.axisX.z, e.axisY.x,
                            e.axisY.y, e.axisY.z, e.axisZ.x, e.axisZ.y, e.axisZ.z);

                break;
            case GoreEvent::kState:
                std::printf("%6u %7.3f gore fx%u state %d -> %d\n", f, f * dt, id(), e.from, e.to);
                break;
            case GoreEvent::kDestroy:
                std::printf("%6u %7.3f gore fx%u destroyed\n", f, f * dt, id());
                effectIds.erase(e.objectSerial);
                break;
            case GoreEvent::kProjector:
                std::printf(
                    "%6u %7.3f gore fx%u projector %d %s size %.4f roll %.4f near %.3f far %.3f alpha %.3f origin "
                    "%.4f,%.4f,%.4f dir %.4f,%.4f,%.4f\n",
                    f, f * dt, id(), e.projector, lib.nameOf(e.templateKey).c_str(), e.size, e.roll, e.nearPlane,
                    e.farPlane, e.alpha, e.position.x, e.position.y, e.position.z, e.axisZ.x, e.axisZ.y, e.axisZ.z);

                break;
            case GoreEvent::kProjectorAlpha:
                std::printf("%6u %7.3f gore fx%u projector %d alpha %.4f\n", f, f * dt, id(), e.projector, e.alpha);
                break;
            case GoreEvent::kProjectorRelease:
                std::printf("%6u %7.3f gore fx%u projector %d released%s\n", f, f * dt, id(), e.projector,
                            e.to ? " at once" : "");
                break;
            case GoreEvent::kImpact:
                // (an impact's copy is spawned before the impact's line: name it now; a new number
                // even when the address is an earlier object's, which needn't have said it went)
                if (e.object && e.templateKey) {
                    ++effectCount;
                    if (e.objectSerial) effectIds[e.objectSerial] = effectCount;
                }

                std::printf(
                    "%6u %7.3f gore impact %s fx%u material %d weapon %d at %.4f,%.4f,%.4f normal %.4f,%.4f,%.4f "
                    "count %d\n",
                    f, f * dt, e.templateKey ? lib.nameOf(e.templateKey).c_str() : "-", id(), e.material, e.weaponType,
                    e.position.x, e.position.y, e.position.z, e.axisZ.x, e.axisZ.y, e.axisZ.z, e.count);

                break;
            case GoreEvent::kRetire:
                std::printf("%6u %7.3f gore fx%u retired (count %d)\n", f, f * dt, id(), e.count);
                break;
            case GoreEvent::kCut:
                std::printf("%6u %7.3f gore cut %08X by %s\n", f, f * dt, e.bone, objName(e.owner).c_str());
                break;
            case GoreEvent::kBlood: {
                // The player's close headshot blood: the camera's copy, the arms' and the weapon's
                // blood switched on
                std::string cam = "no camera blood";
                if (e.object) {
                    ++effectCount;
                    if (e.objectSerial) effectIds[e.objectSerial] = effectCount;
                    cam = Gear::format("fx%u %s", effectCount, lib.nameOf(e.templateKey).c_str());
                }

                std::printf("%6u %7.3f gore blood %s, arms %s, weapon %s, reads left %d\n", f, f * dt, cam.c_str(),
                            e.count < 0 ? "none" : Gear::format("on (%d entries)", e.count).c_str(),
                            e.material < 0 ? "none" : Gear::format("on (%d levels)", e.material).c_str(), e.to);
                break;
            }
            case GoreEvent::kBloodCamera:
                std::printf("%6u %7.3f gore blood fx%u on %s at %.4f,%.4f,%.4f\n", f, f * dt, id(),
                            objName(e.owner).c_str(), e.position.x, e.position.y, e.position.z);
                break;
            case GoreEvent::kBloodState:
                std::printf("%6u %7.3f gore blood arms opacity %.4f, reads left %d -> %d%s%s\n", f, f * dt, e.alpha,
                            e.from, e.to, e.count < 0 ? "" : Gear::format(", arms off (%d entries)", e.count).c_str(),
                            e.material < 0 ? "" : Gear::format(", weapon off (%d levels)", e.material).c_str());

                break;
            case GoreEvent::kWound:
                std::printf("%6u %7.3f gore wound channel 0x%X region %d by %s bone %08X rank %d size %.4f roll %.4f "
                            "texture %08X %s at %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f entries %d\n",
                            f, f * dt, e.channel, e.region, objName(e.owner).c_str(), e.bone, e.rank, e.size, e.roll,
                            e.templateKey, lib.nameOf(e.templateKey).c_str(), e.position.x, e.position.y, e.position.z,
                            e.axisZ.x, e.axisZ.y, e.axisZ.z, e.count);

                break;
            default:
                break;
        }
    }
}

// --gore: the run-time items' Projector layers' projections, a line when a layer's count or last
// slot changes
void HeadlessRun::projectionsCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    for (const LyN::K3D::VisualItem& it : player.visualItems())
        for (const LyN::K3D::MatAnimDraw& d : it.matAnims)
            for (size_t li = 0; li < d.layers.size(); li++) {
                const LyN::K3D::MatAnimProjectorDraw* p = d.layers[li].projector.get();
                if (!p) continue;
                auto& last = projections[{it.objectKey, it.viiKey, d.sub, u32(li)}];
                if (last.first == p->count && last.second == p->lastSlot) continue;
                last = {p->count, p->lastSlot};
                std::printf("%6u %7.3f gore projections %s %s layer %zu count %u last %d\n", f, f * dt,
                            lib.nameOf(it.objectKey).c_str(), lib.nameOf(d.layers[li].mtaKey).c_str(), li, p->count,
                            p->lastSlot);
                for (u32 k = 0; k < p->count && k < 4; k++) {
                    const LyN::K3D::MatAnimProjectorDraw::Slot& s = p->slots[k];
                    std::printf(
                        "%6u %7.3f gore   slot %u %08X %s rank %d origin %.4f,%.4f,%.4f dir %.4f,%.4f,%.4f fade %.3f bone offset %.4f\n",
                        f, f * dt, k, s.texture, lib.nameOf(s.texture).c_str(), s.rank, s.origin.x, s.origin.y,
                        s.origin.z, -s.direction[0], -s.direction[1], -s.direction[2], s.fade, s.boneOffset);
                }
            }
}

}  // namespace Host::Tools
