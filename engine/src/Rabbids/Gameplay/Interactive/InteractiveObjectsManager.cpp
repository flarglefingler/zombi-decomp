#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// InteractiveObjectsManager (source): see the parts below.
// The manager of the interactive objects and its template list. Built with -ffp-contract=off, which
// InteractiveObjects.cpp is not.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   interactive_objects_manager.cpp  (no class of its own)

namespace Rabbids {

namespace {

constexpr f32 kRadToDeg = 57.295776f;  // 0x10321958
constexpr Gear::Vec3 kZ{0, 0, 1};      // DAT_1035C0E8

Gear::Vec3 column(const Gear::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }

// FUN_10006C80 / FUN_100110E0: a if b − a >= 0 else b; a if a − b >= 0 else b
f32 minOf(f32 a, f32 b) { return 0.0f <= b - a ? a : b; }
f32 maxOf(f32 a, f32 b) { return 0.0f <= a - b ? a : b; }

Gear::Vec3 normalized(Gear::Vec3 v) {
    const f32 len = std::sqrt(Gear::dot(v, v));
    return len == 0.0f ? v : v * (1.0f / len);
}

f32 curveAt(MathCurve* curve, f32 x) {
    // MTH_FloatCurve (no null check in the DLL; [I] a missing curve reads 0)
    return curve ? g_AIFunctionTable->MTH_FloatCurve(curve, x) : 0.0f;
}

}  // namespace

InteractiveObjectsManager::InteractiveObjectsManager(const reflx::View& values) {
    Tuning t(values, kClassName);
    m_CurveCoef_Angle = curveGet(t.key("m_CurveCoef_Angle"));
    m_CurveCoef_Distance = curveGet(t.key("m_CurveCoef_Distance"));
    m_CurveCoef_AllowedAngle = curveGet(t.key("m_CurveCoef_AllowedAngle"));
}

InteractiveObjectsManager::~InteractiveObjectsManager() {
    // 0x102B4DA0 -> 0x102B4C80: out of the AIManager
    if (AIManager* m = AIManager::instance(); m && m->interactiveObjects() == this) m->interactiveObjectsSet(nullptr);
}

void InteractiveObjectsManager::init() {
    // vt+0x0C (0x102B66E0): the AIManager's +0x7C; the selections and the template list emptied
    if (AIManager* m = AIManager::instance()) m->interactiveObjectsSet(this);
    for (Candidate& c : selections_) c = Candidate{};
    templates_.clear();
}

void InteractiveObjectsManager::registerTemplate(InteractiveTemplate* t) { templates_.push_back(t); }

void InteractiveObjectsManager::unregisterTemplate(InteractiveTemplate* t, bool alsoSelections) {
    // 0x102B5520
    for (size_t i = 0; i < templates_.size();) {
        if (templates_[i] != t) {
            i++;
            continue;
        }

        if (!alsoSelections && t) t->select(false, nullptr);  // vt+0x54(0, 0)
        templates_.erase(templates_.begin() + i);
    }

    if (alsoSelections)
        for (Candidate& c : selections_) std::erase(c.templates, t);
}

bool InteractiveObjectsManager::registered(const InteractiveTemplate* t) const {
    return std::find(templates_.begin(), templates_.end(), t) != templates_.end();
}

std::vector<InteractiveTemplate*> InteractiveObjectsManager::templatesOfType(u32 type) const {
    std::vector<InteractiveTemplate*> out;
    for (InteractiveTemplate* t : templates_)
        if (t && t->type() == type) out.push_back(t);
    return out;
}

InteractiveTemplate* InteractiveObjectsManager::firstBusy(int p) const {
    // 0x102B5430: the first template of the selection whose vt+0xE0 is above −1
    for (InteractiveTemplate* u : selections_[size_t(p)].templates)
        if (u && -1.0f < u->busyValue()) return u;
    return nullptr;
}

void InteractiveObjectsManager::managerUpdate(f32) {
    // 0x102B5630
    if (templates_.empty()) return;

    // 0x102DB580: the PlayerManager's slots with a player, in order
    playerCount_ = 0;
    if (PlayerManager* pm = PlayerManager::instance())
        for (int i = 0; i < 4 && playerCount_ < 4; i++)
            if (Player* pl = pm->slot(i)) players_[size_t(playerCount_++)] = pl;
    for (int p = 0; p < playerCount_; p++) {
        Player* player = players_[size_t(p)];
        if (!player || player->state == 1) continue;  // the selection left as it is
        std::vector<Candidate> cands;
        PlayableActor* actor = player->actor;  // (+0x44 -> vt+0x12C returns the actor itself)
        if (actor && actor->canSelectInteraction()) {  // 0x100DD070
            // The player's point: the eye (the camera's view object) projected onto the actor's
            // vertical axis through its position (0x10300F50)
            Gear::Vec3 P{};
            Gear::Mat4 am;
            actor->object->matrixGetM44(&am);
            if (!player->camera()) {
                P = actor->object->posGet();  // FUN_1019A150
            } else {
                const Gear::Vec3 E = player->camera()->object->posGet();
                const Gear::Vec3 A = actor->object->posGet();
                const Gear::Vec3 Z = column(am, 2);

                P = projectOnLine(E, A, A + Z);
            }

            for (size_t ti = 0; ti < templates_.size(); ti++) {
                InteractiveTemplate* t = templates_[ti];
                if (!t || !t->enabled()) continue;
                if (t->object && (g_AIFunctionTable->OBJ_CustomBitsGet(t->object) & 0x10)) continue;
                t->refresh(player);
                if (!t->canInteract(player)) continue;

                // Custom bit 2 with a rabbids::ScannerPickable not analysed (0x1001B0F0, 0x101E0570):
                // skipped (one without stays a candidate)
                if (t->object && (g_AIFunctionTable->OBJ_CustomBitsGet(t->object) & 2))
                    if (const ScannerPickable* s = instanceOf<ScannerPickable>(t->object); s && !s->analysed())
                        continue;
                const f32 r = t->range();
                const Gear::Vec3 T = t->point();
                const bool force = t->forced();
                const f32 d2 = ((T.y - P.y) * (T.y - P.y) + (T.x - P.x) * (T.x - P.x)) + (T.z - P.z) * (T.z - P.z);
                const f32 r2 = r * r;

                if (!(r2 >= d2) && !force) continue;
                const Gear::Vec3 dir = t->direction();
                const Gear::Vec3 a{dir.x, dir.y, 0}, b{P.x - T.x, P.y - T.y, 0};
                const f32 ang = vecAngleUnsigned(a, b) * kRadToDeg;

                if (!(t->angle() * 0.5f >= ang) && !force) continue;
                Gear::Vec3 D{T.x - P.x, T.y - P.y, T.z - P.z};
                if (!player->camera()) continue;
                Gear::Mat4 vm;
                player->camera()->object->matrixGetM44(&vm);
                const Gear::Vec3 S = column(vm, 1);  // the view object's sight

                // The aim box (vt+0x74): the target moves to the box's point nearest half a metre
                // along the sight
                Gear::Vec3 lo, hi;
                if (t->aimBox(&lo, &hi) && std::fabs(a.z) <= 1e-7f) {
                    // 0x102FF6F0: Y the direction, Z up, X = Y × Z
                    const Gear::Vec3 Y = normalized(a);
                    Gear::Vec3 Zf = normalized(kZ);
                    Gear::Vec3 X = Gear::cross(Y, Zf);

                    if (std::fabs(X.x) <= 1e-7f && std::fabs(X.y) <= 1e-7f && std::fabs(X.z) <= 1e-7f) {
                        Zf.y += 1.0f;
                        X = Gear::cross(Y, Zf);
                    }

                    X = normalized(X);
                    Zf = Gear::cross(X, Y);
                    Gear::Vec3 L = (P + S * 0.5f) - T;
                    L = {Gear::dot(L, X), Gear::dot(L, Y), Gear::dot(L, Zf)};
                    if (t->aimBoxShrinks()) {
                        f32 k = d2 / r2;
                        if (1.0f - k < 0.0f) k = 1.0f;
                        const f32 s = 1.0f - k;
                        lo = lo * s;
                        hi = hi * s;
                    }

                    const Gear::Vec3 mn{minOf(lo.x, hi.x), minOf(lo.y, hi.y), minOf(lo.z, hi.z)};
                    const Gear::Vec3 mx{maxOf(lo.x, hi.x), maxOf(lo.y, hi.y), maxOf(lo.z, hi.z)};
                    L = {maxOf(L.x, mn.x), maxOf(L.y, mn.y), maxOf(L.z, mn.z)};
                    L = {minOf(L.x, mx.x), minOf(L.y, mx.y), minOf(L.z, mx.z)};
                    const Gear::Vec3 W{(Y.x * L.y + X.x * L.x) + Zf.x * L.z, (Y.y * L.y + X.y * L.x) + Zf.y * L.z,
                                       (Y.z * L.y + X.z * L.x) + Zf.z * L.z};
                    D = (W + T) - P;
                }

                // The sight: the allowed yaw, then the pitch once turned onto D's heading; or one angle
                f32 sAng = 0;
                const f32 hA = t->allowedAngle(), vA = t->allowedVerticalAngle();
                if (0.0f < vA) {
                    const f32 yaw = vecAngle({S.x, S.y, 0}, {D.x, D.y, 0}, kZ);
                    bool ok = false;
                    if (!(hA < std::fabs(yaw) * kRadToDeg)) {
                        const Gear::Vec3 R = rotateCW(S, -yaw, kZ);  // 0x103016D0
                        const f32 pitch = vecAngleUnsigned(R, D) * kRadToDeg;
                        if (!(vA < pitch)) {
                            sAng = vecAngleUnsigned(S, D) * kRadToDeg;
                            ok = true;
                        }
                    }

                    if (!ok && !force) continue;
                } else {
                    sAng = vecAngleUnsigned(S, D) * kRadToDeg;
                    if (!(hA >= sAng) && !force) continue;
                }

                // The line of sight (0x1003C1C0 .. 0x1003C1F0): a ray from P along D in world 0, one
                // hit, query mask 1, the player's body (its actor's puppet's kind 0, vt+0x94(0): either
                // person's), the template's exclusions and its own object ignored; a hit hides it
                bool visible = true;
                if (t->lineOfSight()) {
                    physics::Interface& phys = *g_physics_Interface;
                    physics::Ray* ray = phys.rayNew();
                    physics::QueryParams* params = phys.queryParamsNew();

                    ray->set(&P, &D);
                    if (HumanPuppet* puppet = actor->puppet())
                        if (const Puppet* first = puppet->puppetOfKind(0)) params->ignoreObject(first->object);
                    for (i32 i = 0, n = t->ignoredCount(); i < n; i++) params->ignoreObject(t->ignored(i));
                    params->queryMaskSet(1, 0);
                    physics::World* world = phys.worldGet(0);  // 0x1003CAA0
                    ray->commit();
                    params->commit();
                    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);
                    phys.queriesRun(0);
                    visible = !result || result->countGet() == 0;
                    if (result) phys.resultRelease(result);
                    phys.queryParamsRelease(params);
                    phys.rayRelease(ray);
                }

                if (!t->object) continue;
                if (!(visible || force)) continue;
                if (!t->acceptFinal(player)) continue;

                // Into the candidates: the templates of one object at one point (0.01) are one
                bool isNew = true;
                for (Candidate& e : cands) {
                    if (e.object != t->object) continue;
                    bool same = true;
                    for (InteractiveTemplate* u : e.templates) {
                        const Gear::Vec3 Tt = t->point(), Tu = u->point();
                        if (std::fabs(Tu.x - Tt.x) > 0.01f || std::fabs(Tu.y - Tt.y) > 0.01f ||
                            std::fabs(Tu.z - Tt.z) > 0.01f)
                            same = false;
                    }

                    if (same) {
                        e.templates.push_back(t);
                        isNew = false;
                    }
                }

                if (cands.empty() || isNew) {
                    Candidate e;  // 0x102B4C30
                    e.distance = std::sqrt(d2);
                    e.angle = sAng;
                    e.range = r;
                    e.allowed = hA;
                    e.templates.push_back(t);
                    e.object = t->object;
                    cands.push_back(e);
                }
            }
        }

        if (cands.empty()) {
            noCandidate(p);
        } else {
            int best = -1;
            f32 bestScore = 0.0f;
            for (size_t i = 0; i < cands.size(); i++) {
                const Candidate& e = cands[i];
                const f32 angR = 0.0f < e.allowed ? e.angle / e.allowed : 1.0f;
                const f32 distR = 0.0f < e.range ? e.distance / e.range : 1.0f;
                const f32 cA = curveAt(m_CurveCoef_Angle, angR);
                const f32 cAA = curveAt(m_CurveCoef_AllowedAngle, e.allowed);
                const f32 c1 = cAA * cA;
                const f32 cD = curveAt(m_CurveCoef_Distance, distR);
                const f32 score = cD + c1;

                if (score > bestScore) {
                    bestScore = score;
                    best = int(i);
                }
            }

            if (best != -1) pick(cands[size_t(best)], p);
            for (InteractiveTemplate* u : selections_[size_t(p)].templates)
                if (u) u->select(true, player);  // every frame
        }
    }
}

void InteractiveObjectsManager::pick(const Candidate& e, int p) {
    // 0x102B4E10 (the player looked up by the PlayerManager's slot p: the compacted index of the
    // update stands for it, the same in single player)
    PlayerManager* pm = PlayerManager::instance();
    Player* pl = pm ? pm->slot(p) : nullptr;
    if (!pl || !pl->actor) return;  // FUN_1019A350
    Candidate& cur = selections_[size_t(p)];

    if (cur.templates == e.templates) {
        cur.angle = e.angle;
        cur.distance = e.distance;
        cur.allowed = e.allowed;
        cur.range = e.range;
        if (promptShown_) {
            InteractiveTemplate* busy = firstBusy(p);
            if (!busy_) {
                if (busy) {
                    busy_ = true;
                    for (InteractiveTemplate* u : cur.templates)
                        if (u != busy) {
                            u->promptShow(false);
                            u->promptSecondary(false);
                        }
                }
            } else if (!busy) {
                promptShown_ = busy_ = false;
                for (InteractiveTemplate* u : cur.templates) {
                    if (!promptShown_) {
                        u->promptShow(true);
                        u->promptSecondary(false);
                        promptShown_ = true;
                    } else {
                        u->promptSecondary(true);
                    }
                }
            }
        }

        return;
    }

    // A new selection
    if (cur.object)
        for (InteractiveTemplate* u : cur.templates) {
            u->promptShow(false);
            u->promptSecondary(false);
            u->select(false, nullptr);
        }
    cur = e;  // 0x102B50C0
    promptShown_ = false;
    busy_ = firstBusy(p) != nullptr;
    for (InteractiveTemplate* u : cur.templates) {
        if (!promptShown_) {
            u->select(true, players_[size_t(p)]);
            if (!busy_) {
                u->promptShow(true);
                u->promptSecondary(false);
            }

            promptShown_ = true;
        } else if (!busy_) {
            u->select(true, players_[size_t(p)]);
            u->promptSecondary(true);
        }
    }
}

void InteractiveObjectsManager::noCandidate(int p) {
    // 0x102B5170
    Candidate& cur = selections_[size_t(p)];
    if (cur.object) {
        busy_ = firstBusy(p) != nullptr;
        for (InteractiveTemplate* u : cur.templates) {
            if (!u) continue;
            if (!busy_) {
                u->promptShow(false);
                u->promptSecondary(false);
            }

            u->select(false, nullptr);
        }
    }

    cur = Candidate{};
    promptShown_ = busy_ = false;  // (u16 +0x110)
}

}  // namespace Rabbids
