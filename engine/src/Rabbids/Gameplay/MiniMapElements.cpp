#include "Rabbids/Gameplay/MiniMapElements.h"

#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"

// The minimap's level objects (the classes are in the header): the registered classes' constructors from their
// reflected fields, the apply hooks of the three that follow their AI modifier's apply events (MiniMap_AreaText,
// MiniMap_Danger, SonarActorMdl: each with its two hooks and its ApplyOn_CB / ApplyOff_CB script methods), the
// players list's minimap lists they enter and leave (rabbids::PlayerManager) and the sonar entry's registration.
// The parts, in order: MiniMap_Sector (0x101EFB70), MiniMap_AreaText (0x101F1E60), MiniMap_Danger (0x101F0C70),
// NavGeometryGhost (0x1010C090), SonarActor (0x101F0F30), SonarActorMdl (0x101F1540).
// Was: minimap_sector.cpp, minimap_area_text.cpp, minimap_danger.cpp, nav_geometry_ghost.cpp, sonar_actor.cpp,
// sonar_actor_mdl.cpp.
// Specified by docs/gameplay/minimap.md 2 (the level's objects), 3 and 4 (the sonar's entries), 6 (the scripts);
// docs/deviations.md T220 (the sonar entry's players list).

namespace Rabbids {

namespace {

// OBJ_MDFGet's modifier kind of an object's zone (ZDE) (0x101F0BA0: OBJ_MDFGet(object, 0x13))
constexpr i32 kZoneModifierKind = 0x13;

// A floor's plan (NavGeometryGhost::start, 0x1010BFF0: OBJ_SetViewportVisibility(object, 0x300010, 0x300070)): the
// viewports it is shown in, and the mask they are set under (the minimap's views' 0x100000 and 0x200000 and 0x10 on,
// the TV's 0x20 and 0x40 off)
constexpr u32 kGhostViewports = 0x300010;
constexpr u32 kGhostViewportMask = 0x300070;

}  // namespace

MiniMap_Sector::MiniMap_Sector(const reflx::View& values) {
    // 0x101EFB70 with the reflected fields (0x101EFBB0)
    Tuning tuning(values, kClassName);
    defaultVisible_ = tuning.readBool("m_defaultVisible");
    graphVisual_ = tuning.readKey("m_graphVisual");
    heightOffset_ = tuning.readFloat("m_heightOffset");
}

namespace {

// The hooks' and the methods' (0x101F1A40, 0x101F1A10)
void areaTextCallbackApplyOn(ai::Model* model) {
    if (auto* areaText = dynamic_cast<MiniMap_AreaText*>(model)) {
        areaText->applyOn();
    }
}

void areaTextCallbackApplyOff(ai::Model* model) {
    if (auto* areaText = dynamic_cast<MiniMap_AreaText*>(model)) {
        areaText->applyOff();
    }
}

i32 areaTextMethodApplyOn(ai::Model* model, const reflx::MethodParams*) {
    areaTextCallbackApplyOn(model);
    return 1;
}

i32 areaTextMethodApplyOff(ai::Model* model, const reflx::MethodParams*) {
    areaTextCallbackApplyOff(model);
    return 1;
}

reflx::Method areaTextMethods[] = {
    {"ApplyOn_CB", 0, 0, &areaTextMethodApplyOn},    // 0x101F1A40
    {"ApplyOff_CB", 0, 0, &areaTextMethodApplyOff},  // 0x101F1A10
};

}  // namespace

MiniMap_AreaText::MiniMap_AreaText(const reflx::View& values) {
    // 0x101F1E60 with the reflected fields (0x101F1EA0)
    Tuning tuning(values, kClassName);
    m_MacroMapLink = tuning.readInt("m_MacroMapLink");
    m_AreaText = tuning.readInt("m_AreaText");
    m_TextAlign = tuning.readInt("m_TextAlign");
    m_CCTV_Hub = tuning.readKey("m_CCTV_Hub");
    m_Use_Specific_MiniMap_Floor = tuning.readBool("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = tuning.readInt("m_Specific_MiniMap_Floor_ID");
    visible_ = tuning.readBool("mb_Visible");
}

MiniMap_AreaText::~MiniMap_AreaText() {
    // 0x101F1A70
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapAreaTextRemove(object);
    }
}

void MiniMap_AreaText::methodsRegister() { Rabbids::methodsRegister(kClassName, areaTextMethods); }

void MiniMap_AreaText::start() {
    // 0x101F1DF0
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &areaTextCallbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &areaTextCallbackApplyOff);
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapAreaTextAdd(object, this);
    }
}

void MiniMap_AreaText::applyOn() {
    // 0x101F1B20
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapAreaTextAdd(object, this);
    }
}

void MiniMap_AreaText::applyOff() {
    // 0x101F1AF0
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapAreaTextRemove(object);
    }
}

bool MiniMap_AreaText::shown() const {
    // 0x101F1B50
    if (visible_) return true;

    bool linkOpen = true;
    if (const DRCManager* drcManager = DRCManager::instance()) {
        const auto* macroMap = dynamic_cast<const APPMacroMap*>(drcManager->applicationAt(DRCManager::kMacroMap));
        if (macroMap) {
            linkOpen = m_MacroMapLink < APPMacroMap::kLinks && macroMap->linkOpen(m_MacroMapLink);
        }
    }

    bool hubAnalysed = true;
    if (m_CCTV_Hub) {
        if (OBJ* hubObject = g_ai_EngineInterface->levelObjectGet(m_CCTV_Hub)) {
            if (const ScannerPickable* pickable = instanceOf<ScannerPickable>(hubObject)) {
                hubAnalysed = pickable->analysed();
            }
        }
    }

    return linkOpen && hubAnalysed;
}

namespace {

// The hooks' and the methods' (0x101F0900, 0x101F08D0: the instance from the AI modifier, its +0x1C)
void dangerCallbackApplyOn(ai::Model* model) {
    if (auto* danger = dynamic_cast<MiniMap_Danger*>(model)) {
        danger->applyOn();
    }
}

void dangerCallbackApplyOff(ai::Model* model) {
    if (auto* danger = dynamic_cast<MiniMap_Danger*>(model)) {
        danger->applyOff();
    }
}

i32 dangerMethodApplyOn(ai::Model* model, const reflx::MethodParams*) {
    dangerCallbackApplyOn(model);
    return 1;
}

i32 dangerMethodApplyOff(ai::Model* model, const reflx::MethodParams*) {
    dangerCallbackApplyOff(model);
    return 1;
}

reflx::Method dangerMethods[] = {
    {"ApplyOn_CB", 0, 0, &dangerMethodApplyOn},    // 0x101F0900
    {"ApplyOff_CB", 0, 0, &dangerMethodApplyOff},  // 0x101F08D0
};

}  // namespace

MiniMap_Danger::MiniMap_Danger(const reflx::View& values) {
    // 0x101F0C70 with the reflected fields (0x101F0CA0)
    Tuning tuning(values, kClassName);
    m_RadiusComputationType = tuning.readInt("m_RadiusComputationType");
    m_CircleRadius = tuning.readFloat("m_CircleRadius");
}

MiniMap_Danger::~MiniMap_Danger() {
    // 0x101F0930
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapDangerRemove(object);
    }
}

void MiniMap_Danger::methodsRegister() { Rabbids::methodsRegister(kClassName, dangerMethods); }

void MiniMap_Danger::reset() {
    // 0x101F0C60
    iconState_ = kIconStateOrdinary;
    gone_ = false;
}

void MiniMap_Danger::start() {
    // 0x101F0BA0
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &dangerCallbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &dangerCallbackApplyOff);
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapDangerAdd(object, this);
    }

    if (m_RadiusComputationType != kRadiusFromZone) return;

    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    MDF* zone = functions.OBJ_MDFGet(object, kZoneModifierKind, 0);
    if (zone && functions.ZDE_TypeGet(zone) == 0) {
        m_CircleRadius = functions.ZDE_SizeGet(zone);
    }
}

void MiniMap_Danger::applyOn() {
    // 0x101F09C0
    if (gone_) return;

    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapDangerAdd(object, this);
    }
}

void MiniMap_Danger::applyOff() {
    // 0x101F0990
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapDangerRemove(object);
    }
}

bool MiniMap_Danger::radiusFromCurve(MathCurve* curve) {
    // 0x101F0ED0
    if (!curve) return false;

    m_RadiusComputationType = kRadiusFromCurve;
    m_CircleRadius = g_AIFunctionTable->MTH_FloatCurveMaxXGet(curve);

    return true;
}

NavGeometryGhost::NavGeometryGhost(const reflx::View& values) {
    // 0x1010C090 with the reflected fields (0x1010C0D0)
    Tuning tuning(values, kClassName);
    m_pathFindLayer = tuning.readInt("m_pathFindLayer");
    m_FloorID = tuning.readInt("m_FloorID");
    visible_ = tuning.readBool("mb_Visible");
    m_CCTV_Hub = tuning.readKey("m_CCTV_Hub");
}

NavGeometryGhost::~NavGeometryGhost() {
    // 0x1010BF60
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapGhostRemove(object);
    }
}

OBJ* NavGeometryGhost::hub() const { return m_CCTV_Hub ? g_ai_EngineInterface->levelObjectGet(m_CCTV_Hub) : nullptr; }

void NavGeometryGhost::start() {
    // 0x1010BFF0
    g_AIFunctionTable->OBJ_SetViewportVisibility(object, kGhostViewports, kGhostViewportMask);
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->minimapGhostAdd(object, this);
    }

    if (OBJ* hubObject = hub()) {
        if (ScannerPickable* pickable = instanceOf<ScannerPickable>(hubObject)) {
            pickable->relatedMiniMapAdd(object);  // 0x101E0380
        }
    }
}

SonarActor::~SonarActor() {
    if (listedIn) listedIn->sonarActorForget(this);
}

void SonarActor::registerAs(OBJ* owner) {
    // 0x101F10D0
    object = owner ? g_AIFunctionTable->OBJ_ObjRefGet(owner) : nullptr;
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        if (playerManager->sonarActorAdd(this)) listedIn = playerManager;  // 0x101F0F60
        registered = true;
    }
}

void SonarActor::unregister() {
    // 0x101F12C0
    if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->sonarActorRemove(this);  // 0x101F1150
    }

    registered = false;
}

void SonarActor::reset() {
    // 0x101F12E0
    object = nullptr;
    registered = false;
    detectable = false;
    cycle = 0;
    position = {};
}

namespace {

// The hooks' and the methods' (0x101F13A0, 0x101F1370)
void sonarMdlCallbackApplyOn(ai::Model* model) {
    if (auto* sonarMdl = dynamic_cast<SonarActorMdl*>(model)) {
        sonarMdl->applyOn();
    }
}

void sonarMdlCallbackApplyOff(ai::Model* model) {
    if (auto* sonarMdl = dynamic_cast<SonarActorMdl*>(model)) {
        sonarMdl->applyOff();
    }
}

i32 sonarMdlMethodApplyOn(ai::Model* model, const reflx::MethodParams*) {
    sonarMdlCallbackApplyOn(model);
    return 1;
}

i32 sonarMdlMethodApplyOff(ai::Model* model, const reflx::MethodParams*) {
    sonarMdlCallbackApplyOff(model);
    return 1;
}

reflx::Method sonarMdlMethods[] = {
    {"ApplyOn_CB", 0, 0, &sonarMdlMethodApplyOn},    // 0x101F13A0
    {"ApplyOff_CB", 0, 0, &sonarMdlMethodApplyOff},  // 0x101F1370
};

}  // namespace

SonarActorMdl::SonarActorMdl(const reflx::View&) {
    // 0x101F1540 (0x101F0F30: the entry's constructor)
}

SonarActorMdl::~SonarActorMdl() {
    // 0x101F13D0
    if (sonar_.registered) sonar_.unregister();
}

void SonarActorMdl::methodsRegister() { Rabbids::methodsRegister(kClassName, sonarMdlMethods); }

void SonarActorMdl::reset() {
    // 0x101F1500
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &sonarMdlCallbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &sonarMdlCallbackApplyOff);
    sonar_.reset();
}

void SonarActorMdl::init() {
    // 0x101F1470
    sonar_.registerAs(object);
}

void SonarActorMdl::update(f32) {
    // 0x101F1490
    if (!sonar_.registered) return;

    Gear::Vec3 objectPosition{};
    g_AIFunctionTable->OBJ_PosGet(object, &objectPosition);
    sonar_.position = objectPosition;
    sonar_.detectable = true;
}

void SonarActorMdl::applyOn() {
    // 0x101F1450
    sonar_.registerAs(object);
}

void SonarActorMdl::applyOff() {
    // 0x101F1440
    sonar_.unregister();
}

}  // namespace Rabbids
