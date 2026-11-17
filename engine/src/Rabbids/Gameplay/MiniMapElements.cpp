#include "Rabbids/Gameplay/MiniMapElements.h"

#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/methods.h"

// MiniMapElements (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   minimap_sector.cpp                  (no class of its own)
//   minimap_area_text.cpp            (no class of its own)
//   minimap_danger.cpp                  (no class of its own)
//   nav_geometry_ghost.cpp          (no class of its own)
//   sonar_actor.cpp                        (no class of its own)
//   sonar_actor_mdl.cpp                (no class of its own)

namespace Rabbids {

MiniMap_Sector::MiniMap_Sector(const reflx::View& values) {
    // 0x101EFB70 with the reflected fields (0x101EFBB0)
    Tuning t(values, kClassName);
    defaultVisible_ = t.b("m_defaultVisible");
    graphVisual_ = t.key("m_graphVisual");
    heightOffset_ = t.f("m_heightOffset");
}

namespace {

// The hooks' and the methods' (0x101F1A40, 0x101F1A10)
void areaTextCallbackApplyOn(ai::Model* m) {
    if (auto* t = dynamic_cast<MiniMap_AreaText*>(m)) t->applyOn();
}

void areaTextCallbackApplyOff(ai::Model* m) {
    if (auto* t = dynamic_cast<MiniMap_AreaText*>(m)) t->applyOff();
}

i32 areaTextMethodApplyOn(ai::Model* m, const reflx::MethodParams*) {
    areaTextCallbackApplyOn(m);
    return 1;
}

i32 areaTextMethodApplyOff(ai::Model* m, const reflx::MethodParams*) {
    areaTextCallbackApplyOff(m);
    return 1;
}

reflx::Method areaTextMethods[] = {
    {"ApplyOn_CB", 0, 0, &areaTextMethodApplyOn},    // 0x101F1A40
    {"ApplyOff_CB", 0, 0, &areaTextMethodApplyOff},  // 0x101F1A10
};

}  // namespace

MiniMap_AreaText::MiniMap_AreaText(const reflx::View& values) {
    // 0x101F1E60 with the reflected fields (0x101F1EA0)
    Tuning t(values, kClassName);
    m_MacroMapLink = t.i("m_MacroMapLink");
    m_AreaText = t.i("m_AreaText");
    m_TextAlign = t.i("m_TextAlign");
    m_CCTV_Hub = t.key("m_CCTV_Hub");
    m_Use_Specific_MiniMap_Floor = t.b("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = t.i("m_Specific_MiniMap_Floor_ID");
    visible_ = t.b("mb_Visible");
}

MiniMap_AreaText::~MiniMap_AreaText() {
    // 0x101F1A70
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextRemove(object);
}

void MiniMap_AreaText::methodsRegister() { Rabbids::methodsRegister(kClassName, areaTextMethods); }

void MiniMap_AreaText::start() {
    // 0x101F1DF0
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &areaTextCallbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &areaTextCallbackApplyOff);
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextAdd(object, this);
}

void MiniMap_AreaText::applyOn() {
    // 0x101F1B20
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextAdd(object, this);
}

void MiniMap_AreaText::applyOff() {
    // 0x101F1AF0
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextRemove(object);
}

bool MiniMap_AreaText::shown() const {
    // 0x101F1B50
    if (visible_) return true;
    bool linkOpen = true;
    if (const DRCManager* drc = DRCManager::instance())
        if (const auto* map = dynamic_cast<const APPMacroMap*>(drc->applicationAt(DRCManager::kMacroMap)))
            linkOpen = m_MacroMapLink < APPMacroMap::kLinks && map->linkOpen(m_MacroMapLink);
    bool hubAnalysed = true;
    if (m_CCTV_Hub)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(m_CCTV_Hub))
            if (const ScannerPickable* p = instanceOf<ScannerPickable>(o)) hubAnalysed = p->analysed();

    return linkOpen && hubAnalysed;
}

namespace {

// The hooks' and the methods' (0x101F0900, 0x101F08D0: the instance from the AI modifier, its +0x1C)
void dangerCallbackApplyOn(ai::Model* m) {
    if (auto* d = dynamic_cast<MiniMap_Danger*>(m)) d->applyOn();
}

void dangerCallbackApplyOff(ai::Model* m) {
    if (auto* d = dynamic_cast<MiniMap_Danger*>(m)) d->applyOff();
}

i32 dangerMethodApplyOn(ai::Model* m, const reflx::MethodParams*) {
    dangerCallbackApplyOn(m);
    return 1;
}

i32 dangerMethodApplyOff(ai::Model* m, const reflx::MethodParams*) {
    dangerCallbackApplyOff(m);
    return 1;
}

reflx::Method dangerMethods[] = {
    {"ApplyOn_CB", 0, 0, &dangerMethodApplyOn},    // 0x101F0900
    {"ApplyOff_CB", 0, 0, &dangerMethodApplyOff},  // 0x101F08D0
};

}  // namespace

MiniMap_Danger::MiniMap_Danger(const reflx::View& values) {
    // 0x101F0C70 with the reflected fields (0x101F0CA0)
    Tuning t(values, kClassName);
    m_RadiusComputationType = t.i("m_RadiusComputationType");
    m_CircleRadius = t.f("m_CircleRadius");
}

MiniMap_Danger::~MiniMap_Danger() {
    // 0x101F0930
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerRemove(object);
}

void MiniMap_Danger::methodsRegister() { Rabbids::methodsRegister(kClassName, dangerMethods); }

void MiniMap_Danger::reset() {
    // 0x101F0C60
    iconState_ = 3;
    gone_ = false;
}

void MiniMap_Danger::start() {
    // 0x101F0BA0
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &dangerCallbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &dangerCallbackApplyOff);
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerAdd(object, this);
    if (m_RadiusComputationType != 0) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* zone = ai.OBJ_MDFGet(object, 0x13, 0);
    if (zone && ai.ZDE_TypeGet(zone) == 0) m_CircleRadius = ai.ZDE_SizeGet(zone);
}

void MiniMap_Danger::applyOn() {
    // 0x101F09C0
    if (gone_) return;
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerAdd(object, this);
}

void MiniMap_Danger::applyOff() {
    // 0x101F0990
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerRemove(object);
}

bool MiniMap_Danger::radiusFromCurve(MathCurve* curve) {
    // 0x101F0ED0
    if (!curve) return false;
    m_RadiusComputationType = 2;
    m_CircleRadius = g_AIFunctionTable->MTH_FloatCurveMaxXGet(curve);

    return true;
}

NavGeometryGhost::NavGeometryGhost(const reflx::View& values) {
    // 0x1010C090 with the reflected fields (0x1010C0D0)
    Tuning t(values, kClassName);
    m_pathFindLayer = t.i("m_pathFindLayer");
    m_FloorID = t.i("m_FloorID");
    visible_ = t.b("mb_Visible");
    m_CCTV_Hub = t.key("m_CCTV_Hub");
}

NavGeometryGhost::~NavGeometryGhost() {
    // 0x1010BF60
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapGhostRemove(object);
}

OBJ* NavGeometryGhost::hub() const { return m_CCTV_Hub ? g_ai_EngineInterface->levelObjectGet(m_CCTV_Hub) : nullptr; }

void NavGeometryGhost::start() {
    // 0x1010BFF0
    g_AIFunctionTable->OBJ_SetViewportVisibility(object, 0x300010, 0x300070);
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapGhostAdd(object, this);
    if (OBJ* h = hub())
        if (ScannerPickable* p = instanceOf<ScannerPickable>(h)) p->relatedMiniMapAdd(object);  // 0x101E0380
}

SonarActor::~SonarActor() {
    if (listedIn) listedIn->sonarActorForget(this);
}

void SonarActor::registerAs(OBJ* owner) {
    // 0x101F10D0
    object = owner ? g_AIFunctionTable->OBJ_ObjRefGet(owner) : nullptr;
    if (PlayerManager* pm = PlayerManager::instance()) {
        if (pm->sonarActorAdd(this)) listedIn = pm;  // 0x101F0F60
        registered = true;
    }
}

void SonarActor::unregister() {
    // 0x101F12C0
    if (PlayerManager* pm = PlayerManager::instance()) pm->sonarActorRemove(this);  // 0x101F1150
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
void sonarMdlCallbackApplyOn(ai::Model* m) {
    if (auto* s = dynamic_cast<SonarActorMdl*>(m)) s->applyOn();
}

void sonarMdlCallbackApplyOff(ai::Model* m) {
    if (auto* s = dynamic_cast<SonarActorMdl*>(m)) s->applyOff();
}

i32 sonarMdlMethodApplyOn(ai::Model* m, const reflx::MethodParams*) {
    sonarMdlCallbackApplyOn(m);
    return 1;
}

i32 sonarMdlMethodApplyOff(ai::Model* m, const reflx::MethodParams*) {
    sonarMdlCallbackApplyOff(m);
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
    Gear::Vec3 p{};
    g_AIFunctionTable->OBJ_PosGet(object, &p);
    sonar_.position = p;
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
