#pragma once

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// What the level places on the minimap: six small classes of the gamecode (the five registered ones are
// ai::Models; none of them has a table slot of its own):
//   MiniMap_Sector    rabbids::MiniMap_Sector (registration 0x101EFBB0): a zone of the minimap, reflected values only;
//   MiniMap_AreaText  rabbids::MiniMap_AreaText (0x101F1EA0): an exit's name on the minimap;
//   MiniMap_Danger    rabbids::MiniMap_Danger (0x101F0CA0): a danger's circle (the gas tanks, the mines, the C4);
//   NavGeometryGhost  rabbids::NavGeometryGhost (0x1010C0D0): a floor's plan, the floor a point is on;
//   SonarActor        no class of the DLL's (constructor 0x101F0F30): a sonar-visible thing's entry, embedded in what
//                     it marks (a zombie's actor, a SonarActorMdl);
//   SonarActorMdl     rabbids::SonarActorMdl (0x101F1570): an object the sonar finds, by its SonarActor.
// Was: minimap_sector.h, minimap_area_text.h, minimap_danger.h, nav_geometry_ghost.h, sonar_actor.h,
// sonar_actor_mdl.h.
// Specified by docs/gameplay/minimap.md 2 (the level's objects), 3 and 4 (the sonar's entries), 6 (the scripts).

namespace Rabbids {

class PlayerManager;

// rabbids::MiniMap_Sector (hash 0x87DCD0FD, 0x50 bytes, registration 0x101EFBB0 over 0x615C5E7A,
// factory 0x101EFB70, vtable 0x1033C298): a zone of the minimap's (LD_ZDE_MiniMap_n_NavAreaID), its
// reflected values only: m_defaultVisible (+0x30), m_graphVisual (+0x34, an object reference) and
// m_heightOffset (+0x3C). Its vtable keeps the base's reset, init, start and update (0x101FFEF0,
// 0x1019F8A0): nothing reads it on PC [V: no reader of its class (0x87DCD0FD) or its fields in the
// DLL besides its registration]. docs/gameplay/minimap.md 2.
class MiniMap_Sector final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_Sector";
    static constexpr u32 kHash = 0x87DCD0FD;

    explicit MiniMap_Sector(const reflx::View& values);

    bool defaultVisible() const { return defaultVisible_; }  // m_defaultVisible (+0x30)
    u32 graphVisual() const { return graphVisual_; }         // m_graphVisual (+0x34)
    f32 heightOffset() const { return heightOffset_; }       // m_heightOffset (+0x3C)

private:
    bool defaultVisible_ = false;
    u32 graphVisual_ = 0;
    f32 heightOffset_ = 0;
};

// rabbids::MiniMap_AreaText (hash 0x3E429644, 0x50 bytes, registration 0x101F1EA0 over 0x615C5E7A,
// factory 0x101F1E60, vtable 0x1033C5C8): an exit's name on the minimap (LD_MiniMap_AreaText_*:
// "Brick Lane Markets", "Victoria Memorial", ...), which the minimap shows as one of its four exits
// (dps_minimap_sortie1..4 and their texts, 0x101E86E0) once its macro map link is open or its hub
// analysed. Applied, it's on the players list's area texts (rabbids::PlayerManager's minimap
// lists). docs/gameplay/minimap.md 2, 6.
class MiniMap_AreaText final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_AreaText";
    static constexpr u32 kHash = 0x3E429644;

    explicit MiniMap_AreaText(const reflx::View& values);

    // 0x101F1A70: (with the players list) out of its area texts (0x101F1CD0)
    ~MiniMap_AreaText() override;

    // 0x101F1EA0's methods (vt+0x28): ApplyOn_CB (0x101F1A40 -> 0x101F1B20) and ApplyOff_CB
    // (0x101F1A10 -> 0x101F1AF0)
    static void methodsRegister();

    // vt+0x18 (0x101F1DF0): ApplyOn_CB and ApplyOff_CB hooked on its AI modifier's apply events
    // (0x14FFFF, 0x15FFFF; 0x1000B280); (with the players list) on its area texts (0x101F1BD0)
    void start() override;

    // 0x101F1B20 (ApplyOn_CB) / 0x101F1AF0 (ApplyOff_CB): on, off the players list's area texts
    void applyOn();
    void applyOff();

    // 0x101F1B50: shown: mb_Visible; else the macro map's (application 24, 0x102AABF0(0x18)) link
    // m_MacroMapLink open (+0x6B8 + 8 × link; past 9 closed; true without the macro map) and its
    // hub (m_CCTV_Hub, whose object's scanner pickable, 0x1001B0F0) analysed (0x101E0570; true
    // without a hub or a pickable)
    bool shown() const;

    i32 macroMapLink() const { return m_MacroMapLink; }                       // m_MacroMapLink (+0x30)
    i32 areaText() const { return m_AreaText; }                               // m_AreaText (+0x34)
    i32 textAlign() const { return m_TextAlign; }  // m_TextAlign (+0x38): 0 left, 1 right, else centre
    bool useSpecificFloor() const { return m_Use_Specific_MiniMap_Floor; }  // m_Use_Specific_MiniMap_Floor (+0x44)
    i32 specificFloor() const { return m_Specific_MiniMap_Floor_ID; }  // m_Specific_MiniMap_Floor_ID (+0x48)

private:
    i32 m_MacroMapLink = 0;  // +0x30 m_MacroMapLink (an enum's value)
    i32 m_AreaText = 0;  // +0x34 m_AreaText (the MiniMap's m_AreaTextNameToOasis's names)
    i32 m_TextAlign = 0;  // +0x38 m_TextAlign
    u32 m_CCTV_Hub = 0;  // +0x3C m_CCTV_Hub (an object reference)
    bool m_Use_Specific_MiniMap_Floor = false;  // +0x44 m_Use_Specific_MiniMap_Floor
    i32 m_Specific_MiniMap_Floor_ID = 0;  // +0x48 m_Specific_MiniMap_Floor_ID
    bool visible_ = false;  // +0x4C mb_Visible
};

// rabbids::MiniMap_Danger (hash 0x452DC1DA, 0x40 bytes, registration 0x101F0CA0 over 0x615C5E7A,
// factory 0x101F0C70, vtable 0x1033C478): a danger's circle on the minimap (the gas tanks' prefabs,
// PFB_GPE_GazTank). Applied, it's on the players list's dangers (rabbids::PlayerManager's minimap
// lists), which the minimap draws (0x101E8BB0). docs/gameplay/minimap.md 2.
class MiniMap_Danger final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_Danger";
    static constexpr u32 kHash = 0x452DC1DA;

    explicit MiniMap_Danger(const reflx::View& values);

    // 0x101F0930: (with the players list) out of its dangers (0x101F0AD0)
    ~MiniMap_Danger() override;

    // 0x101F0CA0's methods (vt+0x28): ApplyOn_CB (0x101F0900 -> 0x101F09C0) and ApplyOff_CB
    // (0x101F08D0 -> 0x101F0990)
    static void methodsRegister();

    // vt+0x10 (0x101F0C60): the icon's state 3 (+0x3C), not gone (+0x38)
    void reset() override;

    // vt+0x18 (0x101F0BA0): ApplyOn_CB and ApplyOff_CB hooked on its AI modifier's apply events
    // (0x14FFFF, 0x15FFFF; 0x1000B280); (with the players list) on its dangers (0x101F09F0); with
    // m_RadiusComputationType 0, its zone's (OBJ_MDFGet(object, 0x13)) radius when it's a sphere
    // (ZDE_TypeGet 0: ZDE_SizeGet) as m_CircleRadius
    void start() override;

    // 0x101F09C0 (ApplyOn_CB): unless gone, on the players list's dangers
    void applyOn();

    // 0x101F0990 (ApplyOff_CB): off them
    void applyOff();

    // The icon's states (frames of the minimap's danger clip, 0x101E8BB0): 3 the ordinary circle, 7 alerted
    static constexpr i32 kIconStateOrdinary = 3;
    static constexpr i32 kIconStateAlerted = 7;

    // 0x101F0EA0 (a destructible's alert): the icon's state, 7 alerted, else 3
    void alertSet(bool on) { iconState_ = on ? kIconStateAlerted : kIconStateOrdinary; }

    // 0x101F0EC0 (a destructible's destruction): gone (+0x38): its ApplyOn_CB no longer lists it
    void goneSet() { gone_ = true; }

    // 0x101F0ED0 (a destructible's, with its explosion's curve, +0xE8): m_RadiusComputationType 2,
    // m_CircleRadius the curve's last x (MTH_FloatCurveMaxXGet); false without the curve
    bool radiusFromCurve(MathCurve* curve);

    // m_RadiusComputationType (+0x30): 0 the data's own radius or its zone's (start), 2 a curve's end (above)
    static constexpr i32 kRadiusFromZone = 0;
    static constexpr i32 kRadiusFromCurve = 2;

    i32 radiusType() const { return m_RadiusComputationType; }  // m_RadiusComputationType (+0x30)
    f32 radius() const { return m_CircleRadius; }  // m_CircleRadius (+0x34)
    bool gone() const { return gone_; }  // +0x38
    i32 iconState() const { return iconState_; }  // +0x3C

private:
    i32 m_RadiusComputationType = 0;  // +0x30 m_RadiusComputationType
    f32 m_CircleRadius = 0;  // +0x34 m_CircleRadius
    bool gone_ = false;  // +0x38
    i32 iconState_ = kIconStateOrdinary;  // +0x3C
};

// rabbids::NavGeometryGhost (hash 0x9F7F4ACE, 0x48 bytes, registration 0x1010C0D0 over 0x615C5E7A,
// factory 0x1010C090, vtable 0x1032B9B8): a floor of the minimap, the floor plan's mesh the level
// places at the floor's height (LD_Minimap_SafehouseLevelMinus1 and the like: a blue map with its
// outlines, LD_AI_MiniMap_Manager_*.mat), not rendered at load. Its zone (or box) is the floor's
// volume: the players list's floors (rabbids::PlayerManager's minimap lists) give a point the
// floor whose ghost holds it, and render the ghosts of the player's floor (0x102DBD20); its
// viewports leave it to the minimap's views. docs/gameplay/minimap.md 2.
class NavGeometryGhost final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::NavGeometryGhost";
    static constexpr u32 kHash = 0x9F7F4ACE;

    explicit NavGeometryGhost(const reflx::View& values);

    // 0x1010BF60: (with the players list) its floor out (0x102DCAD0)
    ~NavGeometryGhost() override;

    // vt+0x18 (0x1010BFF0): its object in the viewports 0x300010 under the mask 0x300070
    // (OBJ_SetViewportVisibility: the minimap's views' 0x100000 and 0x200000 and 0x10 on, the TV's
    // 0x20 and 0x40 off); (with the players list) its floor added (0x102DC3B0); with a hub
    // (m_CCTV_Hub) whose object has a scanner pickable, its object kept on the hub's (0x101E0380)
    void start() override;

    i32 layer() const { return m_pathFindLayer; }  // m_pathFindLayer (+0x30)
    i32 floor() const { return m_FloorID; }  // m_FloorID (+0x34)
    bool visible() const { return visible_; }  // mb_Visible (+0x38)

    // 0x1010BFE0: mb_Visible
    void visibleSet(bool on) { visible_ = on; }

    // m_CCTV_Hub (+0x3C): the hub's object, as the world runs it (null without one)
    OBJ* hub() const;

private:
    i32 m_pathFindLayer = 0;  // +0x30 m_pathFindLayer
    i32 m_FloorID = 0;  // +0x34 m_FloorID
    bool visible_ = false;  // +0x38 mb_Visible
    u32 m_CCTV_Hub = 0;  // +0x3C m_CCTV_Hub (an object reference)
};

// What the minimap's sonar finds (0x1C bytes, no vtable or RTTI, so the name is ours; constructor 0x101F0F30,
// reset 0x101F12E0): a sonar-visible thing's entry, embedded in what it marks (a
// rabbids::SonarActorMdl's +0x30, the zombie actor's +0xEB8), which the players list keeps by its
// address while it's registered (the PlayerManager's +0x1154, 0x101F0F60). The sonar
// (rabbids::MiniMap, 0x101ECBE0) reads the object, the position and the flags of each, and the
// byte its owner keeps past it (+0x20: [I] none of the mirrored owners sets it).
// docs/gameplay/minimap.md 4.
struct SonarActor {
    OBJRef* object = nullptr;  // +0x00: what it marks (a reference)

    // +0x04: detectable now (the owner's update: the zombie's while alive and its puppet not in
    // mode 6, 0x1009AFF0; a SonarActorMdl's always once registered, 0x101F1490)
    bool detectable = false;
    Gear::Vec3 position{};  // +0x08: where its object was at its owner's last update
    i32 cycle = 0;  // +0x14: the sonar cycle (the minimap's +0x1EC) that last found it
    bool registered = false;  // +0x18: in the players list's
    bool ownerFlag = false;  // +0x20 (the owner's): found without a sonar running

    // [I] The players list it was put on: an entry that goes while still listed (its object no longer
    // resolving when it's taken out by object, 0x101F1150, or another players list being the one at
    // hand) leaves it by its address, where the DLL's list keeps a stale address (docs/deviations.md T220)
    mutable PlayerManager* listedIn = nullptr;

    SonarActor() = default;
    SonarActor(const SonarActor& other)
        : object(other.object), detectable(other.detectable), position(other.position), cycle(other.cycle),
          registered(other.registered), ownerFlag(other.ownerFlag) {}
    SonarActor& operator=(const SonarActor&) = delete;
    ~SonarActor();

    // 0x101F10D0: the reference to `owner` taken, then (with the players list) added to it unless
    // it's there already (0x101F0F60: an entry of the same object), registered
    void registerAs(OBJ* owner);

    // 0x101F12C0: (with the players list) out of it (0x101F1150: the first entry of the same
    // object), not registered
    void unregister();

    // 0x101F12E0: the reference released, every field back to the constructor's
    void reset();
};

// rabbids::SonarActorMdl (hash 0x307F8C2F, 0x58 bytes, registration 0x101F1570 over 0x615C5E7A,
// factory 0x101F1540, vtable 0x1033C528): an object the minimap's sonar finds, by its sonar entry
// (+0x30, Rabbids/Gameplay/MiniMapElements.h) registered while it's applied. No object of the PC
// data carries one [V: no .ai names its class]; the zombies' actors embed their own entry.
// docs/gameplay/minimap.md 4.
class SonarActorMdl final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SonarActorMdl";
    static constexpr u32 kHash = 0x307F8C2F;

    explicit SonarActorMdl(const reflx::View& values);

    // 0x101F13D0: registered, out of the players list's (0x101F12C0); the reference released
    ~SonarActorMdl() override;

    // 0x101F1570's methods (vt+0x28): ApplyOn_CB (0x101F13A0 -> 0x101F1450) and ApplyOff_CB
    // (0x101F1370 -> 0x101F1440)
    static void methodsRegister();

    // vt+0x10 (0x101F1500): ApplyOn_CB and ApplyOff_CB hooked on its AI modifier's apply events
    // (0x14FFFF, 0x15FFFF; 0x1000B280); its entry reset (0x101F12E0)
    void reset() override;

    // vt+0x14 (0x101F1470): its entry registered as its object (0x101F10D0)
    void init() override;

    // vt+0x1C (0x101F1490): registered, its entry at its object's position (OBJ_PosGet), detectable
    void update(f32 dt) override;

    void applyOn();  // 0x101F1450: registered as its object
    void applyOff();  // 0x101F1440: out of the players list's (0x101F12C0)

private:
    SonarActor sonar_;  // +0x30
};

}  // namespace Rabbids
