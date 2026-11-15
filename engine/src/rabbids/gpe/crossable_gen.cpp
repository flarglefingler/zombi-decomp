#include "rabbids/gpe/crossable_gen.h"

#include <map>
#include <cmath>

#include "abi/physics.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {

f32 distanceSquared(core::Vec3 a, core::Vec3 b) {
    const f32 x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return (x * x + y * y) + z * z;
}

// 0x1014C1B0: the links by client id (DAT_10372704, a map made on first use)
std::map<u64, Crossable_Gen*>& registry() {
    static std::map<u64, Crossable_Gen*> links;
    return links;
}

// 0x1014C220: the point put on the ground: a ray from 1 m above it straight down to 100 m below
// it against world 0 (query mask 2), the first hit's position; the point itself without a hit
core::Vec3 groundSnap(core::Vec3 p) {
#pragma clang fp contract(off)
    const core::Vec3 origin{p.x, p.y, p.z + 1.0f};
    const core::Vec3 delta{p.x - p.x, p.y - p.y, (p.z - 100.0f) - origin.z};
    if (delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f) return p;  // (the original's out is left as it was)
    physics::Interface& physics = *g_physics_Interface;
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* ray = physics.zd_RayNew();                     // vt+0xBC
    ray->zd_Set(&origin, &delta);                                   // vt+8
    params->zd_QueryMaskSet(2, 0);
    physics::zd_World* world = physics.zd_WorldGet(0);  // vt+0x1C
    ray->zd_Commit();                                   // vt+0x10
    params->zd_Commit();                                // vt+8
    physics::zd_Result* result = physics.zd_CastRayWorld(0, world, ray, 1, params);  // vt+0x84
    physics.zd_QueriesRun(0);                           // vt+0xFC
    core::Vec3 out = p;
    if (result && result->zd_CountGet() != 0)
        if (const physics::zd_CastHit* hit = result->zd_HitGet(0)) out = hit->position;  // +0x1C
    if (result) physics.zd_ResultRelease(result);  // vt+0xB8
    physics.zd_QueryParamsRelease(params);         // vt+0xF8
    physics.zd_RayRelease(ray);                    // vt+0xC0
    return out;
}

// The apply events' hooks (0x1014B590, 0x1014B560: the instance from the AI modifier)
void callbackApplyOn(ai::Model* m) {
    if (auto* link = dynamic_cast<Crossable_Gen*>(m)) link->applyOn();
}

void callbackApplyOff(ai::Model* m) {
    if (auto* link = dynamic_cast<Crossable_Gen*>(m)) link->applyOff();
}

}  // namespace

Crossable_Gen::Crossable_Gen(const reflx::View& values) {
    Tuning t(values, kClassName);
    type_ = t.i("m_NavLink_Type");
    uniDirectional_ = t.b("m_NavLink_IsUniDirectional");
    layer_ = u8(t.u("m_NavLink_LayerVal"));
    for (size_t i = 0; i < 2; i++)
        if (const auto s = values.keyElement("m_NavLink_Surface", i)) surface_[i] = *s;
    canEditDistance_ = t.b("m_NavLink_CanEditDistance");
    distance_ = t.f("m_NavLink_Distance");
    crossOverHorizon_ = t.b("m_NavLink_CrossOverHorizon");
    invertDirection_ = t.b("m_NavLink_InvertDirection");
    enable_ = t.b("m_NavLink_Enable");
    // 0x1014B6E0: the descriptor's type 1, nothing built; the client id from the navigation
    desc_.type = 1;
    if (g_navigation_Interface) clientId_ = g_navigation_Interface->zd_LinkIdNext();  // vt+0x34
}

Crossable_Gen::~Crossable_Gen() {
    // 0x1014B830: removed (vt+0x54's 0x1014BF20), the crosser released, the NET's lists freed
    remove();
}

void Crossable_Gen::zd_Reset() {
    // 0x1014C970
    remove();
    g_AIFunctionTable->OBJ_ControlSet(object, 0x40000, 0);
}

void Crossable_Gen::zd_Start() {
    // 0x1014C8F0: the NET (class 5) kept; ApplyOn_CB / ApplyOff_CB hooked on its own AI modifier's
    // apply events 0x14FFFF / 0x15FFFF (0x1000B280); built unless it is. A reinit freed the last
    // start's hooks (the modifier's init, 0x63EBC0 -> 0x63E8F0).
    net_ = g_AIFunctionTable->OBJ_MDFGet(object, 5, 0);

    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);

    if (!built_) build();
}

void Crossable_Gen::applyOn() {
    // 0x1014BA00 (ApplyOn_CB, 0x1014B590): its object applies again: the link built unless it is
    if (!built_) build();  // vt+0x58
}

void Crossable_Gen::applyOff() {
    // 0x1014B9F0 (ApplyOff_CB, 0x1014B560): its object stops applying: the link removed
    remove();  // vt+0x54
}

void Crossable_Gen::build() {
    // 0x1014BAA0
#pragma clang fp contract(off)
    remove();
    const core::Vec3 p = placed_ ? placedPosition_ : object->zd_PosGet();  // vt+0x18
    core::Vec3 dir;
    if (placed_)
        dir = placedSight_;
    else
        dir = crossOverHorizon_ ? object->zd_SightGet() : object->zd_XAxisGet();  // vt+0x2C / vt+0x24
    // h: the direction × m_NavLink_Distance, or the direction itself unless the distance may be
    // edited or the link is on the sound layer (7)
    core::Vec3 h{dir.x * distance_, dir.y * distance_, dir.z * distance_};
    if (!canEditDistance_ && layer_ != 7) h = dir;
    core::Vec3 a, b;
    if (!invertDirection_) {
        a = groundSnap({p.x - h.x, p.y - h.y, p.z - h.z});
        b = groundSnap({h.x + p.x, h.y + p.y, h.z + p.z});
    } else {
        a = groundSnap({h.x + p.x, h.y + p.y, h.z + p.z});
        b = groundSnap({p.x - h.x, p.y - h.y, p.z - h.z});
    }
    desc_.type = u32(type_);                    // +0x6C
    desc_.uniDirectional = uniDirectional_;     // +0x70
    desc_.layer = layer_;                       // +0x74
    desc_.extremities[0].surfaceType = surface_[0];  // +0x78
    desc_.extremities[0].position = a;               // +0x7C
    desc_.extremities[0].normal = {0, 0, 1};         // +0x94 (DAT_1035C0E8)
    desc_.extremities[1].surfaceType = surface_[1];  // +0xA0
    desc_.extremities[1].position = b;               // +0xA4
    desc_.extremities[1].normal = {0, 0, 1};         // +0xBC
    desc_.id = clientId_;                       // +0x60
    if (!g_navigation_Interface || !g_navigation_Interface->zd_LinkCreate(&desc_)) return;  // vt+0x10
    built_ = true;
    g_navigation_Interface->zd_LinkEnable(clientId_, enable_);  // vt+0x20
    registry()[clientId_] = this;
    // 0x1014BAA0: each NET node whose object has custom bit 1 (all nodes if fewer than 3) goes
    // on the nearer end's list, preserving rank order.
    if (net_) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        const i64 count = ai.NET_GetNodeCount(net_);
        for (i64 i = 0; i < count; i++) {
            zd_OBJ* n = ai.NET_NodeGetObj(net_, i);
            if (!n || ((ai.OBJ_CustomBitsGet(n) & 1) == 0 && count >= 3)) continue;
            core::Vec3 pos{};
            ai.NET_NodeGetPos(net_, i, &pos);
            const int end = distanceSquared(pos, b) <= distanceSquared(pos, a) ? 1 : 0;
            netEndRanks_[end].push_back(i32(i));
        }
    }
}

void Crossable_Gen::remove() {
    // 0x1014BF20: the descriptor reset (id 0, kind 0, type 1), the NET's lists emptied; when built,
    // the link removed (vt+0x18) and unregistered
    desc_ = {};
    desc_.type = 1;
    netEndRanks_[0].clear();
    netEndRanks_[1].clear();
    if (!built_) return;
    if (g_navigation_Interface) g_navigation_Interface->zd_LinkRemove(clientId_);
    registry().erase(clientId_);
    built_ = false;
}

std::vector<zd_OBJ*> Crossable_Gen::nodePath(core::Vec3 start, core::Vec3 destination) const {
    // 0x1014C3D0: a request crossing from one side to the other. The first candidate rank on
    // each side is passed to NET_ShortPathDijkstra; its ranks become node objects.
    if (!net_ || netEndRanks_[0].empty() || netEndRanks_[1].empty()) return {};
    const int sideStart = distanceSquared(start, end(1)) <= distanceSquared(start, end(0)) ? 1 : 0;
    const int sideEnd = distanceSquared(destination, end(1)) <= distanceSquared(destination, end(0)) ? 1 : 0;
    if (sideStart == sideEnd) return {};
    i32 ranks[100]{};
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.NET_ShortPathDijkstra(net_, ranks, 100, 0, netEndRanks_[sideStart].front(),
                                             netEndRanks_[sideEnd].front());
    if (n <= 0 || n > 100) return {};
    std::vector<zd_OBJ*> objects;
    objects.reserve(size_t(n));
    for (i64 i = n; i-- > 0;)
        if (zd_OBJ* object = ai.NET_NodeGetObj(net_, ranks[i])) objects.push_back(object);
    return objects;
}

void Crossable_Gen::placeSet(core::Vec3 position, core::Vec3 sight) {
    // 0x1014C120
    placed_ = true;
    placedPosition_ = position;
    placedSight_ = sight;
    build();  // vt+0x58
}

void Crossable_Gen::typeSet(i32 type) {
    // 0x1014BA20
    if (type_ == type) return;
    type_ = type;
    build();
}

void Crossable_Gen::flagsSet(u16 flags) {
    // 0x1014BA40
    flags = crosserObject() ? u16(flags | 8) : u16(flags & 0xFFF7);
    if (flags_ == flags) return;
    flags_ = flags;
    if (g_navigation_Interface) g_navigation_Interface->zd_LinkStateSet(clientId_, flags);  // vt+0x28
}

void Crossable_Gen::uniDirectionalSet(bool on) {
    // 0x1014C760
    if (uniDirectional_ == on) return;
    uniDirectional_ = on;
    build();
}

void Crossable_Gen::crosserSet(zd_OBJ* o) {
    // 0x1014C780
    crosser_ = o ? g_AIFunctionTable->OBJ_ObjRefGet(o) : nullptr;  // 0x1000B810
    const u16 flags = crosserObject() ? u16(flags_ | 8) : u16(flags_ & 0xFFF7);
    if (flags_ == flags) return;
    flags_ = flags;
    if (g_navigation_Interface) g_navigation_Interface->zd_LinkStateSet(clientId_, flags);
}

zd_OBJ* Crossable_Gen::crosserObject() const {
    // 0x1014C670 / 0x1014C780 / 0x1014BA40 read the handle at +0x104 the same way: valid (its count
    // above 0) and holding an object. A crosser destroyed meanwhile (an explosive zombie killed
    // on the link vanishes) leaves it invalid, and the link is free again
    return crosser_ ? g_AIFunctionTable->SCR_ObjRefResolve(crosser_) : nullptr;
}

Crossable_Gen* Crossable_Gen::byClientId(u64 id) {
    const auto it = registry().find(id);
    return it == registry().end() ? nullptr : it->second;
}

}  // namespace rabbids
