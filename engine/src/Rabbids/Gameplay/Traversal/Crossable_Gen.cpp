#include "Rabbids/Gameplay/Traversal/Crossable_Gen.h"

#include <map>
#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Triggers/Trigger.h"

// rabbids::Crossable_Gen (hash 0x6C64BE19, registration 0x1014CA40, constructor 0x1014B6E0): the navigation link
// the NPCs cross an obstacle, a door or a drop by. This file holds the link's build and removal (its two ends
// snapped to the ground, the descriptor handed to the navigation), the NET nodes each end can use, the crosser's
// weak reference, the registry of links by client id, and the two script methods the data names
// (Exec_NavLinkEnable and Exec_ChangeLinkType). The path follower that crosses it is
// Rabbids/Behaviours/Zombies/ZombiePathMove.h.
// Was: crossable_gen.cpp (the class), crossable_gen_methods.cpp (its script methods).
// Docs: docs/gpe/doors.md 2.1, 5.4; docs/gameplay/zombies.md 6.2; docs/gameplay/flow/scripts.md 2.

namespace Rabbids {

namespace {

// The object's run-time control bit that reset clears (0x1014C970: OBJ_ControlSet(object, 0x40000, 0))
constexpr i32 kObjectControlBit = 0x40000;

// The object's NET modifier, by component class (0x1014C8F0: OBJ_MDFGet(object, 5, 0))
constexpr i32 kNetModifierClass = 5;

// The link's layer for the sound navigation (ID 6 on layer 7: docs/gpe/doors.md 2.1, 5.4); on it the direction is
// scaled by m_NavLink_Distance even when the distance may not be edited (0x1014BAA0)
constexpr i32 kSoundNavigationLayer = 7;

// The state flags (+0x102): bit 8 is set while an object crosses (0x1014BA40, 0x1014C780)
constexpr int kStateCrossing = 8;
constexpr int kStateNotCrossingMask = 0xFFF7;  // every bit but 8

// The NET's node object custom bit that picks a node for an end's list, and the node count under which every node
// is picked (0x1014BAA0)
constexpr i64 kNodeCustomBit = 1;
constexpr i64 kNodeCountFilterMinimum = 3;

// The capacity of the rank list a node path asks the NET's shortest path for (0x1014C3D0)
constexpr i32 kPathRankCapacity = 100;

// The ground snap's ray (0x1014C220): the world's query mask, and how far below the point the ray runs
constexpr u32 kGroundQueryMask = 2;
constexpr f32 kGroundRayDepth = 100.0f;  // from 1 m above the point down to 100 m below it

f32 distanceSquared(Gear::Vec3 first, Gear::Vec3 second) {
    const f32 x = first.x - second.x;
    const f32 y = first.y - second.y;
    const f32 z = first.z - second.z;

    return (x * x + y * y) + z * z;
}

// 0x1014C1B0: the links by client id (DAT_10372704, a map made on first use)
std::map<u64, Crossable_Gen*>& registry() {
    static std::map<u64, Crossable_Gen*> links;
    return links;
}

// 0x1014C220: the point put on the ground: a ray from 1 m above it straight down to 100 m below
// it against world 0 (query mask 2), the first hit's position; the point itself without a hit
Gear::Vec3 groundSnap(Gear::Vec3 point) {
#pragma clang fp contract(off)
    const Gear::Vec3 origin{point.x, point.y, point.z + 1.0f};
    const Gear::Vec3 delta{point.x - point.x, point.y - point.y, (point.z - kGroundRayDepth) - origin.z};
    if (delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f) {
        return point;  // (the original's out is left as it was)
    }

    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* params = physicsInterface.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physicsInterface.rayNew();                     // vt+0xBC

    ray->set(&origin, &delta);  // vt+8
    params->queryMaskSet(kGroundQueryMask, 0);
    physics::World* world = physicsInterface.worldGet(0);  // vt+0x1C
    ray->commit();                                         // vt+0x10
    params->commit();                                      // vt+8
    physics::Result* result = physicsInterface.castRayWorld(0, world, ray, 1, params);  // vt+0x84
    physicsInterface.queriesRun(0);                                                     // vt+0xFC

    Gear::Vec3 out = point;
    if (result && result->countGet() != 0) {
        if (const physics::CastHit* hit = result->hitGet(0)) {
            out = hit->position;  // +0x1C
        }
    }

    if (result) physicsInterface.resultRelease(result);  // vt+0xB8
    physicsInterface.queryParamsRelease(params);         // vt+0xF8
    physicsInterface.rayRelease(ray);                    // vt+0xC0

    return out;
}

// The apply events' hooks (0x1014B590, 0x1014B560: the instance from the AI modifier)
void callbackApplyOn(ai::Model* model) {
    if (auto* navLink = dynamic_cast<Crossable_Gen*>(model)) navLink->applyOn();
}

void callbackApplyOff(ai::Model* model) {
    if (auto* navLink = dynamic_cast<Crossable_Gen*>(model)) navLink->applyOff();
}

}  // namespace

Crossable_Gen::Crossable_Gen(const reflx::View& values) {
    Tuning tuning(values, kClassName);
    m_NavLink_Type = tuning.readInt("m_NavLink_Type");
    m_NavLink_IsUniDirectional = tuning.readBool("m_NavLink_IsUniDirectional");
    m_NavLink_LayerVal = u8(tuning.readUint("m_NavLink_LayerVal"));
    for (size_t i = 0; i < 2; i++) {
        if (const auto surface = values.keyElement("m_NavLink_Surface", i)) m_NavLink_Surface[i] = *surface;
    }

    m_NavLink_CanEditDistance = tuning.readBool("m_NavLink_CanEditDistance");
    m_NavLink_Distance = tuning.readFloat("m_NavLink_Distance");
    m_NavLink_CrossOverHorizon = tuning.readBool("m_NavLink_CrossOverHorizon");
    m_NavLink_InvertDirection = tuning.readBool("m_NavLink_InvertDirection");
    m_NavLink_Enable = tuning.readBool("m_NavLink_Enable");

    // 0x1014B6E0: the descriptor's type 1, nothing built; the client id from the navigation
    desc_.type = 1;
    if (g_navigation_Interface) clientId_ = g_navigation_Interface->linkIdNext();  // vt+0x34
}

Crossable_Gen::~Crossable_Gen() {
    // 0x1014B830: removed (vt+0x54's 0x1014BF20), the crosser released, the NET's lists freed
    remove();
}

void Crossable_Gen::reset() {
    // 0x1014C970
    remove();
    g_AIFunctionTable->OBJ_ControlSet(object, kObjectControlBit, 0);
}

void Crossable_Gen::start() {
    // 0x1014C8F0: the NET (class 5) kept; ApplyOn_CB / ApplyOff_CB hooked on its own AI modifier's
    // apply events 0x14FFFF / 0x15FFFF (0x1000B280); built unless it is. A reinit freed the last
    // start's hooks (the modifier's init, 0x63EBC0 -> 0x63E8F0).
    net_ = g_AIFunctionTable->OBJ_MDFGet(object, kNetModifierClass, 0);

    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);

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
    const Gear::Vec3 position = placed_ ? placedPosition_ : object->posGet();  // vt+0x18
    Gear::Vec3 direction;
    if (placed_) {
        direction = placedSight_;
    } else {
        direction = m_NavLink_CrossOverHorizon ? object->sightGet() : object->xAxisGet();  // vt+0x2C / vt+0x24
    }

    // offset: the direction × m_NavLink_Distance, or the direction itself unless the distance may be
    // edited or the link is on the sound layer (7)
    Gear::Vec3 offset{direction.x * m_NavLink_Distance, direction.y * m_NavLink_Distance,
                      direction.z * m_NavLink_Distance};
    if (!m_NavLink_CanEditDistance && m_NavLink_LayerVal != kSoundNavigationLayer) offset = direction;

    Gear::Vec3 firstEnd, secondEnd;
    if (!m_NavLink_InvertDirection) {
        firstEnd = groundSnap({position.x - offset.x, position.y - offset.y, position.z - offset.z});
        secondEnd = groundSnap({offset.x + position.x, offset.y + position.y, offset.z + position.z});
    } else {
        firstEnd = groundSnap({offset.x + position.x, offset.y + position.y, offset.z + position.z});
        secondEnd = groundSnap({position.x - offset.x, position.y - offset.y, position.z - offset.z});
    }

    desc_.type = u32(m_NavLink_Type);                         // +0x6C
    desc_.uniDirectional = m_NavLink_IsUniDirectional;        // +0x70
    desc_.layer = m_NavLink_LayerVal;                         // +0x74
    desc_.extremities[0].surfaceType = m_NavLink_Surface[0];  // +0x78
    desc_.extremities[0].position = firstEnd;                 // +0x7C
    desc_.extremities[0].normal = {0, 0, 1};                  // +0x94 (DAT_1035C0E8)
    desc_.extremities[1].surfaceType = m_NavLink_Surface[1];  // +0xA0
    desc_.extremities[1].position = secondEnd;                // +0xA4
    desc_.extremities[1].normal = {0, 0, 1};                  // +0xBC
    desc_.id = clientId_;                                     // +0x60
    if (!g_navigation_Interface || !g_navigation_Interface->linkCreate(&desc_)) return;  // vt+0x10

    built_ = true;
    g_navigation_Interface->linkEnable(clientId_, m_NavLink_Enable);  // vt+0x20
    registry()[clientId_] = this;

    // 0x1014BAA0: each NET node whose object has custom bit 1 (all nodes if fewer than 3) goes
    // on the nearer end's list, preserving rank order.
    if (net_) {
        const ai::AIFunctionTable& table = *g_AIFunctionTable;
        const i64 count = table.NET_GetNodeCount(net_);
        for (i64 i = 0; i < count; i++) {
            OBJ* nodeObject = table.NET_NodeGetObj(net_, i);
            const bool skipped = !nodeObject || ((table.OBJ_CustomBitsGet(nodeObject) & kNodeCustomBit) == 0 &&
                                                 count >= kNodeCountFilterMinimum);

            if (skipped) continue;

            Gear::Vec3 nodePosition{};
            table.NET_NodeGetPos(net_, i, &nodePosition);
            const int nearerEnd =
                distanceSquared(nodePosition, secondEnd) <= distanceSquared(nodePosition, firstEnd) ? 1 : 0;
            netEndRanks_[nearerEnd].push_back(i32(i));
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

    if (g_navigation_Interface) g_navigation_Interface->linkRemove(clientId_);
    registry().erase(clientId_);
    built_ = false;
}

std::vector<OBJ*> Crossable_Gen::nodePath(Gear::Vec3 start, Gear::Vec3 destination) const {
    // 0x1014C3D0: a request crossing from one side to the other. The first candidate rank on
    // each side is passed to NET_ShortPathDijkstra; its ranks become node objects.
    if (!net_ || netEndRanks_[0].empty() || netEndRanks_[1].empty()) return {};

    const int sideStart = distanceSquared(start, end(1)) <= distanceSquared(start, end(0)) ? 1 : 0;
    const int sideEnd = distanceSquared(destination, end(1)) <= distanceSquared(destination, end(0)) ? 1 : 0;
    if (sideStart == sideEnd) return {};

    i32 ranks[kPathRankCapacity]{};
    const ai::AIFunctionTable& table = *g_AIFunctionTable;
    const i64 rankCount = table.NET_ShortPathDijkstra(net_, ranks, kPathRankCapacity, 0,
                                                      netEndRanks_[sideStart].front(), netEndRanks_[sideEnd].front());

    if (rankCount <= 0 || rankCount > kPathRankCapacity) return {};

    std::vector<OBJ*> objects;
    objects.reserve(size_t(rankCount));
    for (i64 i = rankCount; i-- > 0;) {
        if (OBJ* nodeObject = table.NET_NodeGetObj(net_, ranks[i])) objects.push_back(nodeObject);
    }

    return objects;
}

void Crossable_Gen::placeSet(Gear::Vec3 position, Gear::Vec3 sight) {
    // 0x1014C120
    placed_ = true;
    placedPosition_ = position;
    placedSight_ = sight;
    build();  // vt+0x58
}

void Crossable_Gen::typeSet(i32 type) {
    // 0x1014BA20
    if (m_NavLink_Type == type) return;

    m_NavLink_Type = type;
    build();
}

void Crossable_Gen::flagsSet(u16 flags) {
    // 0x1014BA40
    flags = crosserObject() ? u16(flags | kStateCrossing) : u16(flags & kStateNotCrossingMask);
    if (flags_ == flags) return;

    flags_ = flags;
    if (g_navigation_Interface) g_navigation_Interface->linkStateSet(clientId_, flags);  // vt+0x28
}

void Crossable_Gen::uniDirectionalSet(bool on) {
    // 0x1014C760
    if (m_NavLink_IsUniDirectional == on) return;

    m_NavLink_IsUniDirectional = on;
    build();
}

void Crossable_Gen::crosserSet(OBJ* newCrosser) {
    // 0x1014C780
    crosser_ = newCrosser ? g_AIFunctionTable->OBJ_ObjRefGet(newCrosser) : nullptr;  // 0x1000B810
    const u16 flags = crosserObject() ? u16(flags_ | kStateCrossing) : u16(flags_ & kStateNotCrossingMask);
    if (flags_ == flags) return;

    flags_ = flags;
    if (g_navigation_Interface) g_navigation_Interface->linkStateSet(clientId_, flags);
}

OBJ* Crossable_Gen::crosserObject() const {
    // 0x1014C670 / 0x1014C780 / 0x1014BA40 read the handle at +0x104 the same way: valid (its count
    // above 0) and holding an object. A crosser destroyed meanwhile (an explosive zombie killed
    // on the link vanishes) leaves it invalid, and the link is free again
    return crosser_ ? g_AIFunctionTable->SCR_ObjRefResolve(crosser_) : nullptr;
}

Crossable_Gen* Crossable_Gen::byClientId(u64 id) {
    const auto it = registry().find(id);
    return it == registry().end() ? nullptr : it->second;
}

// rabbids::Crossable_Gen's script methods (registration 0x1014CA40, right after the class): what the
// level scripts do to a navigation link (docs/gameplay/flow/scripts.md 2; docs/gameplay/zombies.md
// 6.2). Each thunk (0x1014B5F0...) calls its body on the instance (+0x1C back to the class).
bool Crossable_Gen::linkEnableSet(bool on) {
    // 0x1014C6A0 (vt+0x60): without a client id (-1) nothing; else the navigation's link enabled or not
    // (vt+0x20) and its result. m_NavLink_Enable (+0x4E) is not written, so a later rebuild (0x1014BAA0)
    // enables the link by that value again.
    constexpr u64 kNoClient = 0xFFFFFFFFull;  // the navigation's "no link" id, the 32-bit -1
    if (clientId_ == kNoClient || !g_navigation_Interface) return false;

    return g_navigation_Interface->linkEnable(clientId_, on);
}

namespace {
Crossable_Gen* navLinkOf(ai::Model* instance) { return dynamic_cast<Crossable_Gen*>(instance); }

i32 navLinkEnable(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_NavLinkEnable (0x1014B5F0 -> 0x1014C060) {isEnable}: the SCR stock's word 0, else the
    // trigger's struct (0x1014B4E0); 0 without parameters; else vt+0x60's result
    Crossable_Gen* navLink = navLinkOf(instance);
    bool enable = false;
    if (const auto stock = methodStock(params); !stock.empty()) {
        enable = stockWord(stock, 0) != 0;
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        enable = view->boolField("isEnable").value_or(view->i32Field("isEnable").value_or(0) != 0);
    }

    return navLink && navLink->linkEnableSet(enable) ? 1 : 0;
}

i32 changeLinkType(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_ChangeLinkType (0x1014B5C0 -> 0x1014C010) {newType}: the SCR stock's word 0, else the trigger's
    // struct (0x1014B460); 0 without parameters; else m_NavLink_Type (+0x30) set, the link rebuilt (vt+0x58)
    // when it changed; 1
    Crossable_Gen* navLink = navLinkOf(instance);
    i32 type = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        type = i32(stockWord(stock, 0));
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        type = view->i32Field("newType").value_or(0);
    }

    if (navLink) navLink->typeSet(type);  // 0x1014BA20
    return 1;
}

// The registration's order (0x1014CA40), of the mirrored ones. [I] Exec_NavLinkEnableSwitch (0x1014B620),
// Exec_SwitchLinkDirection (0x1014B650), Test_IsEnable (0x1014B6B0) and Test_IsDisable (0x1014B680) are
// registered by the DLL too, but no trigger of the data names them
reflx::Method g_methods[] = {
    {"Exec_NavLinkEnable", 0, 0, &navLinkEnable},    // 0x1014B5F0
    {"Exec_ChangeLinkType", 0, 0, &changeLinkType},  // 0x1014B5C0
};
}  // namespace

void Crossable_Gen::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace Rabbids
