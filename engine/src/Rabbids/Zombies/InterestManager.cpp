#include "Rabbids/Zombies/InterestManager.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/Random.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Reflection/Tuning.h"

// InterestManager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   interest_manager.cpp               (no class of its own)
//   interest_point.cpp                 (no class of its own)

namespace Rabbids {

namespace {
// 0x10140FB0: the object's first AI instance that is a rabbids::Entity
Entity* entityOf(OBJ* o) {
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, i);
        if (!m) return nullptr;
        if (auto* e = dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(m))) return e;
    }
}

// 0x102DB610: valid players (a slot with a state of 0 and an actor)
bool anyPlayer() {
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return false;
    for (int i = 0; i < 4; i++)
        if (Player* p = pm->slot(i); p && p->state == 0 && p->actor) return true;

    return false;
}
}  // namespace

InterestManager::InterestManager(const reflx::View& values) {
    // 0x10294EA0 (0x10296F70's field)
    m_DisplayInhibitionZones = values.boolField("m_DisplayInhibitionZones").value_or(false);
}

InterestManager::~InterestManager() {
    if (AIManager* m = AIManager::instance(); m && m->interest() == this) m->interestSet(nullptr);
}

void InterestManager::init() {
    if (AIManager* m = AIManager::instance()) m->interestSet(this);
}

void InterestManager::reset() {
    // 0x10296EB0
    stimuli_.clear();
    points_.clear();
    zones_.clear();
}

void InterestManager::pointAdd(OBJ* object, Gear::Vec3 position, i32 tickets, f32 radius) {
    // 0x102953D0, with 0x10295B80's test
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!object) return;
    OBJRef* ref = ai.OBJ_ObjRefGet(object);
    if (!ref) return;
    for (const Stimulus& p : points_)
        if (p.emitter == ref) return;
    Stimulus s;  // 0x10295060
    s.position = position;
    s.life = -1.0f;
    s.radius = radius;
    s.pathRadius = radius;
    s.priority = 0;
    s.follow = false;
    s.emitter = ref;
    s.type = 0x1000;
    s.onlyFor = nullptr;
    s.tickets = tickets;
    points_.push_back(std::move(s));
}

InterestPoint* InterestManager::pointNearest(const Gear::Vec3& at, Gear::Vec3* position, const OBJRef* exclude) const {
    // 0x10295C80
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    InterestPoint* best = nullptr;
    f32 bestDistance = 3.402822e+38f;

    for (const Stimulus& p : points_) {
        OBJ* object = ai.SCR_ObjRefResolve(p.emitter);
        if (!object || p.emitter == exclude) continue;
        InterestPoint* point = instanceOf<InterestPoint>(object);  // 0x10093290
        if (!point || !(0 < point->tickets())) continue;
        Gear::Vec3 d{at.x - p.position.x, at.y - p.position.y, at.z - p.position.z};
        const f32 distance = ai.MTH_VecNorm(&d);
        if (distance <= p.radius && distance <= bestDistance) {
            *position = p.position;
            best = point;
            bestDistance = distance;
        }
    }

    return best;
}

InterestManager* InterestManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->interest() : nullptr;
}

void InterestManager::emit(Gear::Vec3 position, f32 life, f32 radius, f32 pathRadius, i32 priority, bool follow,
                           OBJ* emitter, u32 type, OBJ* onlyFor) {
    // 0x10295490
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (emitter) {
        if (exists(emitter, type)) return;  // 0x10296000
    } else {
        for (const auto& [k, s] : stimuli_)  // 0x10295F40
            if (s.type == type && s.position.x == position.x && s.position.y == position.y &&
                s.position.z == position.z)
                return;
    }

    const bool trace = Gear::traceOn(Gear::Channel::Interest);  // tools: each stimulus added
    if (trace)
        Gear::trace(Gear::Channel::Interest,
                    "interest type 0x%X at %.3f,%.3f,%.3f life %.2f radius %.2f path %.2f priority %d follow %d\n",
                    type, f64(position.x), f64(position.y), f64(position.z), f64(life), f64(radius), f64(pathRadius),
                    priority, follow ? 1 : 0);
    Stimulus s;  // 0x10295060 (tickets −1)
    s.position = position;
    s.life = life;
    s.radius = radius;
    s.pathRadius = pathRadius;
    s.priority = priority;
    s.follow = follow;
    s.emitter = emitter ? ai.OBJ_ObjRefGet(emitter) : nullptr;
    s.type = type;
    s.onlyFor = onlyFor ? ai.OBJ_ObjRefGet(onlyFor) : nullptr;
    s.tickets = -1;
    stimuli_.emplace(priority, std::move(s));  // 0x10294DD0: after the equal keys
}

bool InterestManager::exists(OBJ* emitter, u32 type) const {
    // 0x10296000: some stimulus (the tree is not empty) of that emitter's handle and type
    if (stimuli_.empty() || !emitter) return false;
    const OBJRef* ref = g_AIFunctionTable->OBJ_ObjRefGet(emitter);
    for (const auto& [k, s] : stimuli_)
        if (s.type == type && s.emitter == ref) return true;

    return false;
}

void InterestManager::remove(OBJ* emitter, u32 type) {
    // 0x10295E80
    if (!emitter || stimuli_.empty()) return;
    const OBJRef* ref = g_AIFunctionTable->OBJ_ObjRefGet(emitter);
    for (auto it = stimuli_.begin(); it != stimuli_.end();) {
        if (it->second.type == type && it->second.emitter == ref)
            it = stimuli_.erase(it);
        else
            ++it;
    }
}

void InterestManager::removeFor(OBJRef* zombie) {
    // 0x102959F0
    for (auto it = stimuli_.begin(); it != stimuli_.end();) {
        if (it->second.onlyFor == zombie)
            it = stimuli_.erase(it);
        else
            ++it;
    }
}

void InterestManager::managerUpdate(f32 dt) {
    // 0x10296070
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (auto it = stimuli_.begin(); it != stimuli_.end();) {
        Stimulus& s = it->second;
        bool keep = true;
        if (s.emitter) {
            OBJ* o = ai.SCR_ObjRefResolve(s.emitter);
            keep = o != nullptr;
            if (o) {
                // An entity's while alive (its +0x1B4; [I] an actor's health here)
                if (const Entity* e = entityOf(o))
                    if (const auto* a = dynamic_cast<const Actor*>(e)) keep = keep && a->alive();
                if (s.follow) ai.OBJ_PosGet(o, &s.position);
            }
        }

        if (-1.0f < s.life) {
            f32 l = s.life - dt;
            if (0.0f <= -l) l = 0.0f;
            s.life = l;
            keep = keep && 0.0f < l;
        }

        if (!keep) {
            it = stimuli_.erase(it);
            continue;
        }

        for (auto c = s.cache.begin(); c != s.cache.end();) {
            const bool gone = ai.SCR_ObjRefResolve(c->zombie) == nullptr;
            const f32 t = c->timer;
            c->timer = t - dt;
            if (gone || t - dt <= 0.0f)
                c = s.cache.erase(c);
            else
                ++c;
        }

        ++it;
    }

    // The inhibition zones: followed, aged (none here)
    for (auto z = zones_.begin(); z != zones_.end();) {
        if (z->follow)
            if (OBJ* o = ai.SCR_ObjRefResolve(z->emitter)) ai.OBJ_PosGet(o, &z->position);
        if (-1.0f < z->life) {
            z->life = z->life - dt;
            if (z->life < 0.0f) {
                z = zones_.erase(z);
                continue;
            }
        }

        ++z;
    }
}

u32 InterestManager::inhibitionMask(u32 capacity, Gear::Vec3 p) const {
    // 0x10295AD0
#pragma clang fp contract(off)
    for (const Zone& z : zones_) {
        const f32 x = z.position.x - p.x, y = z.position.y - p.y, h = z.position.z - p.z;
        if (y * y + x * x + h * h <= z.radius * z.radius) capacity &= ~z.mask;
    }

    return capacity;
}

void InterestManager::select(u32 capacity, OBJRef* zombie, ActorDetector& detector, Gear::Vec3 zpos, f32 smell,
                             f32 audition) {
    // 0x102955A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (capacity == 0 || stimuli_.empty() || !anyPlayer()) return;
    navigation::Path* path = nullptr;  // made once, on the first path test
    Stimulus* best = nullptr;
    f32 bestD = 3.402822e+38f;
    i32 priority = 0;

    for (auto& [key, s] : stimuli_) {
        if (!(capacity & s.type) || s.priority < priority) continue;
        if (!((!s.onlyFor && s.emitter != zombie) || s.onlyFor == zombie)) continue;
        if (s.tickets != -1 && s.tickets <= 0) continue;
        if (s.emitter && detector.ignored(s.emitter, s.type)) continue;  // 0x10295BF0
        Gear::Vec3 v{zpos.x - s.position.x, zpos.y - s.position.y, zpos.z - s.position.z};
        const f32 d = ai.MTH_VecNorm(&v);
        f32 w = smell;

        if (!(s.type & 1)) w = (s.type & 0x10) ? audition : 1.0f;
        const bool inSight = d <= s.radius;
        const bool inPath = d <= s.pathRadius;
        const bool always = (s.type & 0x2000) != 0;

        if (!(inSight || inPath || always) || !(d / w <= bestD)) continue;
        bool ok = false;
        auto c =
            std::find_if(s.cache.begin(), s.cache.end(), [&](const Stimulus::Cache& e) { return e.zombie == zombie; });

        if (c == s.cache.end()) {
            f32 k = 0.5f;
            if (always) {
                ok = true;
            } else {
                if (inSight) {
                    // A ray from the zombie's feet to 0.1 m above the stimulus, mask 0x801, the
                    // emitter's bodies left out (0x1003C1C0 .. 0x1003CAA0(0 hits, world 0))
                    physics::Interface& phys = *g_physics_Interface;
                    physics::QueryParams* q = phys.queryParamsNew();
                    physics::Ray* r = phys.rayNew();
                    const Gear::Vec3 delta{s.position.x - zpos.x, s.position.y - zpos.y,
                                           (s.position.z - zpos.z) + 0.1f};

                    r->set(&zpos, &delta);
                    q->queryMaskSet(0x801, 0);
                    if (OBJ* e = ai.SCR_ObjRefResolve(s.emitter)) q->ignoreObject(e);
                    r->commit();
                    q->commit();
                    physics::Result* res = phys.castRayWorld(0, phys.worldGet(0), r, 0, q);
                    phys.queriesRun(0);
                    ok = !(res && res->hasHit());  // vt+0x10
                    if (res) phys.resultRelease(res);
                    phys.rayRelease(r);
                    phys.queryParamsRelease(q);
                }

                if (!ok && inPath) {
                    k = 2.0f;
                    navigation::PathRequest req;  // 0x10093AF0
                    req.start = zpos;
                    req.dest = s.position;
                    req.layer = detector.pathFindLayer();
                    req.areaMask = detector.pathAreaMask();
                    req.linkTypeLow = detector.pathLinkTypes() | 1u;
                    if (!path && g_navigation_Interface) path = g_navigation_Interface->pathNew();
                    if (path && path->compute(&req) == 0) ok = path->lengthGet() < s.pathRadius;
                }
            }

            s.cache.push_back({zombie, (g_zd_RandomTable.next() * 0.20000005f + 0.9f) * k, ok});  // 0x102951D0
        } else {
            ok = c->ok;
        }

        if (ok) {
            priority = s.priority;
            bestD = d;
            best = &s;
        }
    }

    if (best) {
        // The emitter's entity (0x1001AF10) and the type (0x10258A50); the position, heard, the
        // type and the priority
        if (OBJ* o = ai.SCR_ObjRefResolve(best->emitter))
            if (Entity* e = entityOf(o)) detector.stimulusEntitySet(e, best->type);
        detector.stimulusSet(best->position, best->type, best->priority);
    }

    if (path) path->release();
}

void InterestManager::radiiDrive(OBJ* emitter, u32 type, f32 radius, f32 pathRadius, f32 divisor) {
    // 0x10296360
#pragma clang fp contract(off)
    if (stimuli_.empty() || !emitter) return;
    const OBJRef* ref = g_AIFunctionTable->OBJ_ObjRefGet(emitter);
    for (auto& [k, s] : stimuli_) {
        if (s.type != type || s.emitter != ref) continue;
        f32 r = s.radius - (s.radius - radius) * (1.0f / divisor);
        if (0.0f <= -r) r = 0.0f;
        s.radius = r;
        f32 p = s.pathRadius - (s.pathRadius - pathRadius) * (1.0f / divisor);
        if (0.0f <= -p) p = 0.0f;
        s.pathRadius = p;

        return;
    }
}

InterestPoint::InterestPoint(const reflx::View& values) : Entity(values.base("rabbids::Entity"), kClassName) {
    // 0x10297050's fields
    const Tuning t(values, kClassName);
    m_Type = t.i("m_Type");
    attractiveRadius_ = t.f("m_AttractiveRadius");
    nbTickets_ = t.i("m_NbTickets");
    waitingTime_ = t.f("m_WaitingTime");
    stance_ = t.i("Stance");
    animation_ = t.i("Animation");
}

void InterestPoint::init() {
    // 0x102965E0
    typeSet(0x22);
    tickets_ = nbTickets_;
    if (InterestManager* manager = InterestManager::instance())
        manager->pointAdd(object, object->posGet(), nbTickets_, attractiveRadius_);
}

void InterestPoint::teardown() {
    // 0x10295E60: InterestManager 0x10295E80(its object, 0x1000)
    if (InterestManager* manager = InterestManager::instance()) manager->remove(object, 0x1000);
}

}  // namespace Rabbids
