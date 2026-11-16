// Tools only: the sound world's listings (ZD_SND_LIST, zd_sound --scan-binds): every emitter and field, and the bind
// shapes' progressions sampled over their boxes. The class's own code is SoundWorld.cpp.

#include <cstdio>

#include "Gear/Logging/DebugSwitches.h"
#include "Sound/SoundWorld.h"
#include "Sound/Snf/AreaRay.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/FieldRuntime.h"

namespace LyN::Sound {

namespace {

const char* modeName(u8 mode) {
    switch (mode) {
        case SoundKit::kNone:
            return "script";
        case SoundKit::kZone:
            return "zone";
        case SoundKit::kCondition:
            return "condition";
        case SoundKit::kOnceAtStart:
            return "once";
        case SoundKit::kAlways:
            return "always";
        case SoundKit::kActivatedWithControl:
            return "activation(ctl)";
        case SoundKit::kActivated:
            return "activation";
        case SoundKit::kMixState:
            return "mix-state";
        default:
            return "?";
    }
}

}  // namespace

void SoundWorld::scanBinds() const {
    for (const auto& f : fields_) {
        for (u32 l = 0; l < 2; l++) {
            const SoundField::Layer& layer = f->field.layers[l];
            for (size_t i = 0; i < layer.binds.size(); i++) {
                const SoundField::Bind& b = layer.binds[i];
                const SoundField::Bind* s = f->field.shapeOf(l, b);
                if (!s) continue;
                constexpr f32 step = 0.1f;
                const int nx = int((s->boxMax.x - s->boxMin.x) / step) + 1,
                          ny = int((s->boxMax.y - s->boxMin.y) / step) + 1;

                if (nx <= 0 || ny <= 0 || nx > 4000 || ny > 4000) continue;
                std::vector<f32> grid(size_t(nx) * size_t(ny), -1.0f);
                f32 lo = 2, hi = -1;
                size_t held = 0;
                std::map<int, size_t> over;  // a perimeter's samples by the area under them (-1: no floor)
                size_t below = 0, equal = 0, above = 0;  // and by the floor's height against the box's top

                for (int y = 0; y < ny; y++)
                    for (int x = 0; x < nx; x++) {
                        const Gear::Vec3 p{s->boxMin.x + f32(x) * step, s->boxMin.y + f32(y) * step,
                                           s->type == 5 ? std::max((s->vects[0].z + s->vects[1].z) * 0.5f, s->boxMin.z)
                                                        : s->boxMin.z + 0.5f};

                        if (!bindShapeHolds(*s, p)) continue;
                        BindFrame frame;
                        bindShapeProgression(*s, 1.0f, p, {0, 1, 0}, [](u32, f32 v) { return v; }, frame);
                        grid[size_t(y) * size_t(nx) + size_t(x)] = frame.progression;
                        lo = std::min(lo, frame.progression);
                        hi = std::max(hi, frame.progression);
                        held++;
                        if (s->type == 4) {
                            const auto hit = castFromField(*f, p);
                            over[hit ? int(hit->area[l]) : -1]++;

                            // the floor against the box's top, as 0x737E90 asks (the floor below the top: the bind holds)
                            if (hit)
                                (hit->world.z < fieldToWorld(*f, s->boxMax).z    ? below
                                 : hit->world.z == fieldToWorld(*f, s->boxMax).z ? equal
                                                                                 : above)++;
                        }
                    }
                size_t jumps = 0;
                f32 worst = 0;
                int jx = 0, jy = 0;

                for (int y = 0; y < ny; y++)
                    for (int x = 0; x < nx; x++) {
                        const f32 a = grid[size_t(y) * size_t(nx) + size_t(x)];
                        if (a < 0) continue;
                        for (int d = 0; d < 2; d++) {
                            const int xx = x + (d == 0), yy = y + (d == 1);
                            if (xx >= nx || yy >= ny) continue;
                            const f32 c = grid[size_t(yy) * size_t(nx) + size_t(xx)];
                            if (c < 0) continue;
                            const f32 delta = std::fabs(a - c);
                            if (delta > 0.25f) {
                                if (!jumps || delta > worst) {
                                    worst = delta;
                                    jx = x;
                                    jy = y;
                                }

                                jumps++;
                            }
                        }
                    }
                if (jumps && Gear::switchGet("ZD_SCAN_BINDS_VERBOSE")) {
                    for (size_t k = 0; k < s->vects.size(); k++)
                        std::printf("    p%zu %.3f %.3f %.3f\n", k, s->vects[k].x, s->vects[k].y, s->vects[k].z);
                    for (size_t k = 0; k < s->depths.size(); k++) std::printf("    depth%zu %.3f\n", k, s->depths[k]);
                    for (size_t k = 0; k < s->angles.size(); k++) std::printf("    angle%zu %.3f\n", k, s->angles[k]);
                    for (int dy = -1; dy <= 1; dy++) {
                        for (int dx = -1; dx <= 1; dx++) {
                            const int xx = jx + dx, yy = jy + dy;
                            const f32 v = xx >= 0 && yy >= 0 && xx < nx && yy < ny
                                              ? grid[size_t(yy) * size_t(nx) + size_t(xx)]
                                              : -9;

                            std::printf(" %6.3f", v);
                        }

                        std::printf("\n");
                    }
                }

                std::printf("bind %s L%u %-22s type %u held %6zu range %.3f..%.3f jumps %zu%s\n", f->name.c_str(), l,
                            b.name.c_str(), s->type, held, held ? lo : 0.0f, held ? hi : 0.0f, jumps,
                            jumps ? Gear::format(" (worst %.2f at %.2f,%.2f)", worst, s->boxMin.x + f32(jx) * step,
                                                 s->boxMin.y + f32(jy) * step)
                                        .c_str()
                                  : "");
                if (s->type == 4) {
                    // A perimeter's two sides: the areas under the held samples, and under its side points (probed
                    // from the point itself, as the layer does, layer_update.cpp)
                    auto areaName = [&](int uid) -> std::string {
                        for (const SoundField::Area& a : layer.areas)
                            if (int(a.uid) == uid) return a.name;
                        return uid < 0 ? "-" : Gear::format("area %d", uid);
                    };
                    std::string line = "    held over:";
                    for (const auto& [uid, n] : over) line += Gear::format(" %s %zu", areaName(uid).c_str(), n);
                    Gear::Vec3 points[4];
                    const int count = bindShapeSidePoints(*s, points);
                    line += "; sides:";
                    for (int k = 0; k < count; k++) {
                        const auto hit = castFromField(*f, points[k]);
                        line += Gear::format(" %s (%.2f,%.2f)", areaName(hit ? int(hit->area[l]) : -1).c_str(),
                                             points[k].x, points[k].y);
                    }

                    std::printf("%s\n", line.c_str());
                    std::printf(
                        "    floor below the box top %zu, equal %zu, above %zu (the bind holds where it is below)\n",
                        below, equal, above);
                }
            }
        }
    }
}

void SoundWorld::list() const {
    const LyN::BigFile::Library& lib = system_.library();
    for (const auto& e : emitters_) {
        const SoundKit& k = e->kit;
        const bool autoStart =
            e->applied && k.complete && k.mode() >= SoundKit::kOnceAtStart && k.mode() <= SoundKit::kActivated;
        std::string sound = k.useBank ? Gear::format("%zu bank(s)", k.banks.size()) : lib.nameOf(k.soundKey);

        // A zone-mode kit's activator (0x846F50): "micro 100" (the camera's) or "object 8B0114C0" (0: none)
        std::string activator;
        if (k.mode() == SoundKit::kZone)
            activator = k.playActivatorIsMicro
                            ? Gear::format(" zone %u activator micro %u", k.playZone, k.playActivator)
                            : Gear::format(" zone %u activator object %08X", k.playZone, k.playActivator);
        std::printf(
            "emitter %-44s %s %-15s play %08X stop %08X delay %.1f max %u loc %u/%u limits %u/%u%s %s @ %.1f,%.1f,%.1f: %s\n",
            e->name.c_str(), autoStart ? "AUTO" : (e->applied ? "on  " : "off "), modeName(k.mode()), k.playMode,
            k.stopMode, k.playDelay, k.maxInstance, unsigned(k.localizerMode), unsigned(k.localizerFlag),
            unsigned(k.playLimit), unsigned(k.stopLimit), activator.c_str(), k.complete ? "" : "(graph)", e->position.x,
            e->position.y, e->position.z, sound.c_str());
        if (!k.useBank && k.soundType == u32(SlibType::Set)) {
            if (auto s = system_.set(k.soundKey)) {
                const Insert* v3 = s->insert(Insert::kVolume3d);
                std::printf("        set mode %u, %d mB, bus %u (%d mB), %s", s->playMode, s->volume, s->group,
                            system_.sceneMix().chainLevel(s->group), s->loops() ? "loop" : "one-shot");
                if (v3) {
                    std::printf(", 3D %s near/mid/far %.1f/%.1f/%.1f", (v3->volume3d.flags & 1) ? "sphere" : "box",
                                v3->volume3d.range[0][0], v3->volume3d.range[0][1], v3->volume3d.range[0][2]);
                }

                std::printf("\n");
            }
        }
    }

    for (const auto& f : fields_) {
        std::printf(
            "field %s @ %.1f,%.1f,%.1f: mesh %s (%zu triangles), banks %s / %s, flags %X, ray %.1f, activator z %.2f\n",
            f->name.c_str(), f->matrix.t.x, f->matrix.t.y, f->matrix.t.z, lib.nameOf(f->field.meshKey).c_str(),
            f->mesh->triangleCount(), lib.nameOf(f->field.banks[0]).c_str(), lib.nameOf(f->field.banks[1]).c_str(),
            f->field.flags, f->field.rayDepth, f->field.activatorZ);
        for (int l = 0; l < 2; l++) {
            const SoundField::Layer& layer = f->field.layers[l];
            for (const SoundField::Area& a : layer.areas) {
                std::string item = "-";
                if (f->banks[l] && a.uid < f->banks[l]->items.size()) item = lib.nameOf(f->banks[l]->items[a.uid].key);
                std::printf("  layer %d area %3u %-20s -> %s\n", l, a.uid, a.name.c_str(), item.c_str());
            }

            for (size_t i = 0; i < layer.binds.size(); i++) {
                const SoundField::Bind& b = layer.binds[i];
                const SoundField::Bind* s = f->field.shapeOf(u32(l), b);
                std::printf("  layer %d bind %-16s type %u%s flag %u v%u mid %.2f/%.2f curves %zu depths %zu\n", l,
                            b.name.c_str(), s ? s->type : 0, s ? "" : " (no shape)", s ? s->transitionFlag : 0,
                            s ? s->aslotVersion : 0, s ? s->midFraction[0] : 0.0f, s ? s->midFraction[1] : 0.0f,
                            s ? s->curves.size() : 0, s ? s->depths.size() : 0);
            }
        }
    }
}

}  // namespace LyN::Sound
