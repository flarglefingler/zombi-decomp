#include <algorithm>

#include "Sound/Snf/AreaRay.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/FieldRuntime.h"

// The global SNF manager's update (0x7380B0, docs/formats/sound.md, Sound fields, Runtime): the fields
// of a level are not independent. Per layer one field is picked for the listener, the others stand
// down or follow it.
namespace LyN::Sound {

namespace {

using Field = SoundWorld::Field;
using Candidate = GlobalSnf::Candidate;

// 0x737A40: beside the winning bind, the area (or bind) at each of its side points, probed in every
// field of the list (the winner first); a bind there wins over an area it reaches over, and a higher
// area over a lower. Only the entries of fields the probe met stay set.
void probeSides(GlobalSnf& g, u32 layer, Field& winner, int bindIdx, const std::vector<Field*>& list) {
    const SoundField::Bind* shape = winner.shapeAt(layer, bindIdx);
    if (!shape) return;
    Gear::Vec3 points[4];
    const int n = bindShapeSidePoints(*shape, points);
    const SoundField::Bind& bindRec = winner.field.layers[layer].binds[size_t(bindIdx)];

    for (int i = 0; i < n; i++) {
        const Gear::Vec3 world = fieldToWorld(winner, points[i]);
        Candidate& entry = g.sides[layer][i];
        entry = {};
        for (Field* other : list) {
            // into this field's space (0x6DF500), where the ray (0x6DD790) and the bind tests start
            const Gear::Vec3 local = worldToField(*other, world);
            const auto probe = castFromField(*other, local);
            if (shape->transitionFlag & 4) {
                const SoundField::Layer& L = other->field.layers[layer];
                for (u32 idx : L.sortedBinds) {
                    if (other == &winner && &L.binds[idx] == &bindRec) continue;
                    const SoundField::Bind* s = other->field.shapeOf(layer, L.binds[idx]);
                    if (!s || !bindShapeHolds(*s, local)) continue;
                    const f32 top = fieldToWorld(*other, s->boxMax).z;
                    if (!probe || probe->world.z < top) entry = {other, top, 2, i32(L.binds[idx].uid)};

                    break;
                }
            }

            if (probe && (entry.kind == 0 || entry.z < probe->world.z))
                entry = {other, probe->world.z, 1, i32(probe->area[layer])};
        }
    }
}

// 0x737800: each field of the list takes the state the pick gives it, and its layer follows
void applyPick(System& system, GlobalSnf& g, u32 layer, const Candidate& best, const std::vector<Field*>& list) {
    for (Field* f : list) {
        SoundWorld::Field::Layer& st = f->layers[layer];
        bool changed = false;
        if (best.field == f) {
            changed = st.uid != best.uid;
            if (changed) {
                st.uid = best.uid;
                st.state = best.kind;
            }
        } else if (best.field == nullptr) {
            if (st.state != 0) {
                st.state = 0;
                st.uid = -1;
                changed = true;
            }
        } else if (best.kind == 2) {
            if (g.sides[layer][0].field == f || g.sides[layer][1].field == f) {
                if (st.state != 3 || st.uid != best.uid) {
                    st.state = 3;
                    st.uid = best.uid;
                    changed = true;
                }
            } else {
                changed = st.state != 0;
                if (changed) {
                    st.state = 0;
                    st.uid = -1;
                }
            }
        } else if (st.state != 0) {
            st.state = 0;
            st.uid = -1;
            changed = true;
        }

        if (changed) layerChanged(system, *f, layer, &g);
        layerUpdate(system, *f, layer, &g);
    }
}

}  // namespace

void globalSnfUpdate(System& system, std::vector<Field*>& fields) {
    if (fields.empty()) return;
    GlobalSnf g;

    // 0x738400: each field's finds, the highest area (or bind top) of each layer winning; the first
    // field keeps a tie
    Candidate best[2];
    for (Field* f : fields) {
        Candidate cand[2];
        if (!fieldCandidates(*f, cand)) continue;
        for (int l = 0; l < 2; l++) {
            if (best[l].kind == 0)
                best[l] = cand[l];
            else if (cand[l].kind != 0 && best[l].z < cand[l].z)
                best[l] = cand[l];
        }
    }

    for (u32 l = 0; l < 2; l++) {
        std::vector<Field*> list = fields;
        if (best[l].field && best[l].kind == 2) {
            Field* winner = best[l].field;
            g.winner[l] = winner;

            // the winner first, the field it replaces taking its place
            const auto at = std::find(list.begin(), list.end(), winner);
            if (at != list.end()) {
                *at = list[0];
                list[0] = winner;
            }

            int bind = -1;
            const auto& binds = winner->field.layers[l].binds;
            for (size_t i = 0; i < binds.size(); i++)
                if (i32(binds[i].uid) == best[l].uid) {
                    bind = int(i);
                    break;
                }
            if (bind >= 0) probeSides(g, l, *winner, bind, list);
        }

        applyPick(system, g, l, best[l], list);
    }
}

}  // namespace LyN::Sound
