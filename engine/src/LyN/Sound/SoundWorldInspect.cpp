// Tools only: the sound world's listings (ZD_SND_LIST, zd_sound --scan-binds): every emitter and field, and the bind
// shapes' progressions sampled over their boxes. The class's own code is SoundWorld.cpp.
//   SoundWorld::list        prints one line per emitter (its kit's mode, play and stop modes, delays, limits and
//                           sound, and for a set its mix bus and 3D volume) and per sound field (its mesh, banks and
//                           flags, then each layer's areas and binds).
//   SoundWorld::scanBinds   samples every bind shape's progression over its box on a grid and prints its range and
//                           the steps between neighbouring samples that are larger than kJumpThreshold: a check of
//                           the transcription of the shapes (BindShape.h), not the game's own code.
// Docs: docs/formats/sound.md (the sound fields' binds), docs/debug_switches.md (ZD_SND_LIST, ZD_SCAN_BINDS_VERBOSE).

#include <cstdio>

#include "Gear/Logging/DebugSwitches.h"
#include "Sound/SoundWorld.h"
#include "Sound/Snf/AreaRay.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/FieldRuntime.h"

namespace LyN::Sound {

namespace {

// The bind shapes' classes (m_loadedBindType, 0x835C40) that scanBinds treats specially (BindShape.h).
constexpr u32 kBindTypePerimeter = 4;  // the perimeter: probed against the floor (0x852460)
constexpr u32 kBindTypeLine = 5;       // the line p0p1 (0x852FB0)

// [I] The scan's own settings (it is a check of the transcription, not the game's code): the sampling grid, the
// size of a step that counts as a jump, the samples' height above a box's floor, and a value printed for a sample
// outside the grid.
constexpr f32 kGridStep = 0.1f;               // the distance between two samples of a bind's box
constexpr int kMaxGridSide = 4000;            // a box with more samples than this along one side is skipped
constexpr f32 kJumpThreshold = 0.25f;         // a step between neighbouring samples that counts as a jump
constexpr f32 kProbeHeightAboveFloor = 0.5f;  // the samples' height above a box's floor (not for a line)
constexpr f32 kOffGridValue = -9;             // printed for a neighbour outside the grid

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
    // One function, kept whole: for each field, layer and bind with a shape of its own, a sampling pass over the
    // box, a pass over the steps between neighbours, the printed line, and for a perimeter its two sides
    for (const auto& fieldObject : fields_) {
        for (u32 layerIndex = 0; layerIndex < 2; layerIndex++) {
            const SoundField::Layer& layer = fieldObject->field.layers[layerIndex];

            for (size_t bindIndex = 0; bindIndex < layer.binds.size(); bindIndex++) {
                const SoundField::Bind& bind = layer.binds[bindIndex];
                const SoundField::Bind* shape = fieldObject->field.shapeOf(layerIndex, bind);
                if (!shape) continue;

                const int columnCount = int((shape->boxMax.x - shape->boxMin.x) / kGridStep) + 1;
                const int rowCount = int((shape->boxMax.y - shape->boxMin.y) / kGridStep) + 1;

                if (columnCount <= 0 || rowCount <= 0 || columnCount > kMaxGridSide || rowCount > kMaxGridSide) {
                    continue;
                }

                std::vector<f32> grid(size_t(columnCount) * size_t(rowCount), -1.0f);
                f32 lowest = 2;
                f32 highest = -1;
                size_t held = 0;
                std::map<int, size_t> over;  // a perimeter's samples by the area under them (-1: no floor)
                size_t below = 0;            // and by the floor's height against the box's top
                size_t equal = 0;
                size_t above = 0;

                for (int y = 0; y < rowCount; y++) {
                    for (int x = 0; x < columnCount; x++) {
                        const Gear::Vec3 point{
                            shape->boxMin.x + f32(x) * kGridStep, shape->boxMin.y + f32(y) * kGridStep,
                            shape->type == kBindTypeLine
                                ? std::max((shape->vects[0].z + shape->vects[1].z) * 0.5f, shape->boxMin.z)
                                : shape->boxMin.z + kProbeHeightAboveFloor};

                        if (!bindShapeHolds(*shape, point)) continue;

                        BindFrame frame;
                        bindShapeProgression(
                            *shape, 1.0f, point, {0, 1, 0}, [](u32, f32 value) { return value; }, frame);
                        grid[size_t(y) * size_t(columnCount) + size_t(x)] = frame.progression;
                        lowest = std::min(lowest, frame.progression);
                        highest = std::max(highest, frame.progression);
                        held++;

                        if (shape->type == kBindTypePerimeter) {
                            const auto hit = castFromField(*fieldObject, point);
                            over[hit ? int(hit->area[layerIndex]) : -1]++;

                            // the floor against the box's top, as 0x737E90 asks (the floor below the top: the bind holds)
                            // (a nested ternary on purpose: an if chain, or the height in a local, compiles to other
                            // instructions)
                            if (hit) {
                                (hit->world.z < fieldToWorld(*fieldObject, shape->boxMax).z    ? below
                                 : hit->world.z == fieldToWorld(*fieldObject, shape->boxMax).z ? equal
                                                                                               : above)++;
                            }
                        }
                    }
                }

                size_t jumps = 0;
                f32 worst = 0;
                int worstX = 0;
                int worstY = 0;

                for (int y = 0; y < rowCount; y++) {
                    for (int x = 0; x < columnCount; x++) {
                        const f32 here = grid[size_t(y) * size_t(columnCount) + size_t(x)];
                        if (here < 0) continue;

                        for (int direction = 0; direction < 2; direction++) {
                            const int neighbourX = x + (direction == 0);
                            const int neighbourY = y + (direction == 1);
                            if (neighbourX >= columnCount || neighbourY >= rowCount) continue;

                            const f32 neighbour = grid[size_t(neighbourY) * size_t(columnCount) + size_t(neighbourX)];
                            if (neighbour < 0) continue;

                            const f32 delta = std::fabs(here - neighbour);
                            if (delta > kJumpThreshold) {
                                if (!jumps || delta > worst) {
                                    worst = delta;
                                    worstX = x;
                                    worstY = y;
                                }

                                jumps++;
                            }
                        }
                    }
                }

                if (jumps && Gear::switchGet("ZD_SCAN_BINDS_VERBOSE")) {
                    for (size_t k = 0; k < shape->vects.size(); k++) {
                        std::printf("    p%zu %.3f %.3f %.3f\n", k, shape->vects[k].x, shape->vects[k].y,
                                    shape->vects[k].z);
                    }

                    for (size_t k = 0; k < shape->depths.size(); k++) {
                        std::printf("    depth%zu %.3f\n", k, shape->depths[k]);
                    }

                    for (size_t k = 0; k < shape->angles.size(); k++) {
                        std::printf("    angle%zu %.3f\n", k, shape->angles[k]);
                    }

                    // the grid around the worst jump, three rows of three samples
                    for (int dy = -1; dy <= 1; dy++) {
                        for (int dx = -1; dx <= 1; dx++) {
                            const int sampleX = worstX + dx;
                            const int sampleY = worstY + dy;
                            const f32 value =
                                sampleX >= 0 && sampleY >= 0 && sampleX < columnCount && sampleY < rowCount
                                    ? grid[size_t(sampleY) * size_t(columnCount) + size_t(sampleX)]
                                    : kOffGridValue;

                            std::printf(" %6.3f", value);
                        }

                        std::printf("\n");
                    }
                }

                std::printf("bind %s L%u %-22s type %u held %6zu range %.3f..%.3f jumps %zu%s\n",
                            fieldObject->name.c_str(), layerIndex, bind.name.c_str(), shape->type, held,
                            held ? lowest : 0.0f, held ? highest : 0.0f, jumps,
                            jumps ? Gear::format(" (worst %.2f at %.2f,%.2f)", worst,
                                                 shape->boxMin.x + f32(worstX) * kGridStep,
                                                 shape->boxMin.y + f32(worstY) * kGridStep)
                                        .c_str()
                                  : "");

                if (shape->type == kBindTypePerimeter) {
                    // A perimeter's two sides: the areas under the held samples, and under its side points (probed
                    // from the point itself, as the layer does, layer_update.cpp)
                    auto areaName = [&](int uid) -> std::string {
                        for (const SoundField::Area& area : layer.areas) {
                            if (int(area.uid) == uid) return area.name;
                        }

                        return uid < 0 ? "-" : Gear::format("area %d", uid);
                    };

                    std::string line = "    held over:";
                    for (const auto& [uid, sampleCount] : over) {
                        line += Gear::format(" %s %zu", areaName(uid).c_str(), sampleCount);
                    }

                    Gear::Vec3 sidePoints[4];
                    const int count = bindShapeSidePoints(*shape, sidePoints);
                    line += "; sides:";

                    for (int k = 0; k < count; k++) {
                        const auto hit = castFromField(*fieldObject, sidePoints[k]);
                        line += Gear::format(" %s (%.2f,%.2f)", areaName(hit ? int(hit->area[layerIndex]) : -1).c_str(),
                                             sidePoints[k].x, sidePoints[k].y);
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
    const LyN::BigFile::Library& library = system_.library();

    for (const auto& emitter : emitters_) {
        const SoundKit& kit = emitter->kit;
        const bool autoStart = emitter->applied && kit.complete && kit.mode() >= SoundKit::kOnceAtStart &&
                               kit.mode() <= SoundKit::kActivated;
        std::string sound = kit.useBank ? Gear::format("%zu bank(s)", kit.banks.size()) : library.nameOf(kit.soundKey);

        // A zone-mode kit's activator (0x846F50): "micro 100" (the camera's) or "object 8B0114C0" (0: none)
        std::string activator;
        if (kit.mode() == SoundKit::kZone) {
            activator = kit.playActivatorIsMicro
                            ? Gear::format(" zone %u activator micro %u", kit.playZone, kit.playActivator)
                            : Gear::format(" zone %u activator object %08X", kit.playZone, kit.playActivator);
        }

        // (the status column, AUTO / on / off, is a nested ternary on purpose: an if chain compiles to other
        // instructions)
        std::printf("emitter %-44s %s %-15s play %08X stop %08X delay %.1f max %u loc %u/%u limits %u/%u%s %s "
                    "@ %.1f,%.1f,%.1f: %s\n",
                    emitter->name.c_str(), autoStart ? "AUTO" : (emitter->applied ? "on  " : "off "),
                    modeName(kit.mode()), kit.playMode, kit.stopMode, kit.playDelay, kit.maxInstance,
                    unsigned(kit.localizerMode), unsigned(kit.localizerFlag), unsigned(kit.playLimit),
                    unsigned(kit.stopLimit), activator.c_str(), kit.complete ? "" : "(graph)", emitter->position.x,
                    emitter->position.y, emitter->position.z, sound.c_str());

        if (!kit.useBank && kit.soundType == u32(SlibType::Set)) {
            if (auto set = system_.set(kit.soundKey)) {
                const Insert* volume3d = set->insert(Insert::kVolume3d);
                std::printf("        set mode %u, %d mB, bus %u (%d mB), %s", set->playMode, set->volume, set->group,
                            system_.sceneMix().chainLevel(set->group), set->loops() ? "loop" : "one-shot");

                if (volume3d) {
                    std::printf(", 3D %s near/mid/far %.1f/%.1f/%.1f",
                                (volume3d->volume3d.flags & 1) ? "sphere" : "box", volume3d->volume3d.range[0][0],
                                volume3d->volume3d.range[0][1], volume3d->volume3d.range[0][2]);
                }

                std::printf("\n");
            }
        }
    }

    for (const auto& fieldObject : fields_) {
        std::printf("field %s @ %.1f,%.1f,%.1f: mesh %s (%zu triangles), banks %s / %s, flags %X, ray %.1f, "
                    "activator z %.2f\n",
                    fieldObject->name.c_str(), fieldObject->matrix.t.x, fieldObject->matrix.t.y,
                    fieldObject->matrix.t.z, library.nameOf(fieldObject->field.meshKey).c_str(),
                    fieldObject->mesh->triangleCount(), library.nameOf(fieldObject->field.banks[0]).c_str(),
                    library.nameOf(fieldObject->field.banks[1]).c_str(), fieldObject->field.flags,
                    fieldObject->field.rayDepth, fieldObject->field.activatorZ);

        for (int layerIndex = 0; layerIndex < 2; layerIndex++) {
            const SoundField::Layer& layer = fieldObject->field.layers[layerIndex];

            for (const SoundField::Area& area : layer.areas) {
                std::string item = "-";
                if (fieldObject->banks[layerIndex] && area.uid < fieldObject->banks[layerIndex]->items.size()) {
                    item = library.nameOf(fieldObject->banks[layerIndex]->items[area.uid].key);
                }

                std::printf("  layer %d area %3u %-20s -> %s\n", layerIndex, area.uid, area.name.c_str(), item.c_str());
            }

            for (size_t bindIndex = 0; bindIndex < layer.binds.size(); bindIndex++) {
                const SoundField::Bind& bind = layer.binds[bindIndex];
                const SoundField::Bind* shape = fieldObject->field.shapeOf(u32(layerIndex), bind);

                std::printf("  layer %d bind %-16s type %u%s flag %u v%u mid %.2f/%.2f curves %zu depths %zu\n",
                            layerIndex, bind.name.c_str(), shape ? shape->type : 0, shape ? "" : " (no shape)",
                            shape ? shape->transitionFlag : 0, shape ? shape->aslotVersion : 0,
                            shape ? shape->midFraction[0] : 0.0f, shape ? shape->midFraction[1] : 0.0f,
                            shape ? shape->curves.size() : 0, shape ? shape->depths.size() : 0);
            }
        }
    }
}

}  // namespace LyN::Sound
