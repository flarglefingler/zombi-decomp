// rabbids::APPAim's test of a scanner candidate (0x101D8B20) and its tag (0x101D5BD0;
// docs/gameplay/scanner.md 4).
#include <cmath>
#include <vector>

#include "Abi/physics.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Raven/gpe_raven.h"
#include "Rabbids/Gameplay/Scanner/minimap_objective.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

namespace {

constexpr u32 kSpine1 = 0x8F39FA4E;

// 0x101D5BD0: a tag's frame (`minimap` the scanner's cached application, +0x2A0)
i32 tagFrame(const MiniMap* minimap, OBJ* object, const ScannerPickable* p) {
    if (!object) return 2;
    i32 frame = 1;
    if (!p) return frame;
    const i32 t = p->type();

    // A minimap objective's: 0x16 off the minimap's floor (0x101EBAA0(object, 0)), else 0x15
    if (t == ScannerPickable::kMiniMapObjective) return minimap && !minimap->shownOnFloor(object, 0) ? 0x16 : 0x15;
    if (p->scanKnown()) {
        if (APPAim::blockerType(t)) return t == ScannerPickable::kDoor ? 0x12 : 0xA;
        if (t == 0x21) return 0xC;
        if (APPAim::containerType(t)) return 5;
        if (APPAim::itemType(t)) return 3;
        switch (t) {
            case ScannerPickable::kZombie: {
                // The object's puppet's actor (0x10140E70, +0xBC): a previous survivor's zombie (+0xE7A)
                // 7; with something in its loot callback (+0xE5C's vt+0x58) 6; else 4
                const Puppet* zp = instanceOf<Puppet>(object);
                const BunnyActor* a = zp ? dynamic_cast<const BunnyActor*>(zp->entity()) : nullptr;
                if (a && a->playerZombie()) return 7;
                if (!a || !a->loot() || a->loot()->entryCount() < 1) return 4;

                return 6;
            }
            case ScannerPickable::kLoot:
                return 0xB;  // ([I] the loot's 0x1017F750: 0xD)
            case ScannerPickable::kCctvHub:
                return 8;
            case ScannerPickable::kCctvHubAnalysed:
                return 9;
            case 0x4B:
            case 0x4D:
                return 0xF;
            case 0x4C: {
                // 0x101DB2B0: the DRC manager's application 24 (0x102AABF0(0x18)), the macro map's
                // current place's sewer flag (0x102141B0): 0x10 with it, else 0x11
                const DRCManager* drc = DRCManager::instance();
                const APPMacroMap* map = drc ? drc->macroMap() : nullptr;

                return map && map->currentPlaceSewer() ? 0x10 : 0x11;
            }
            case 0x4E:
                return 0x13;
            case ScannerPickable::kDestructible:
                return 0x14;
            default:
                return 2;
        }
    }

    if (t == 0x4B || t == ScannerPickable::kLoot || t == 0x4D) frame = 0xE;
    return frame;
}

}  // namespace

bool APPAim::targetTest(f32 dt, const Target& c, const core::Vec3& camera, const core::Vec3& player, u32* inCircle) {
    // 0x101D8B20
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The three references it resolves first, in this order: the one being scanned (+0x328), the focus
    // (+0x370) and the decreasing one (+0x330, only released). The one being scanned is the one the test
    // favours (its range and circle with their hysteresis, no sight ray, the focus kept), not the focus
    OBJ* scanningObj = scanning_.object();
    OBJ* focusObj = focus_.object();
    OBJ* obj = c.object();

    if (!obj) return false;

    // Rendered, or its custom bit 2
    if (ai.OBJ_IsRender(obj) == 0 && (ai.OBJ_CustomBitsGet(obj) & 2) == 0) return false;
    f32 range = m_scannerDistanceDetection;
    if (scanningObj && scanningObj == obj) range = m_scannerDistanceHysteresis + range;
    f32 range2 = range * range;
    ScannerPickable* p = c.pickable;
    const i32 type = p ? p->type() : 0;
    const MiniMap_Objective* objective = nullptr;

    if (type == ScannerPickable::kMiniMapObjective) {
        // An objective: its marker applied (its object's vt+0x68) and not left out by the lost items
        // (the save manager's +0xBF8 with the missions' +0x26: 0x101BCE00 / 0x102E6C50 / 0x102E6B40)
        objective = instanceOf<MiniMap_Objective>(obj);  // 0x1001AFB0
        if (objective && (ai.OBJ_IsApply(objective->object) == 0 || objective->hiddenByLostItems())) return false;
    }

    // Its point. A zombie's (type 1; the candidate's object is its puppet's, whose rabbids::Puppet
    // 0x10140E70 finds): the puppet's Spine1 (bone 0x8F39FA4E) world matrix (0x10273E30) moved 0.2 m
    // along its horizon (MTH_M44TranslationGet, MTH_M44HorizonGet), at the torso. The others':
    // 0x101E0000 toward the player (an animal's own, 0x1004EA90 / 0x10181990),
    // m_minDistance with m_overrideMinDistance, and a loot callback's
    // animated parts out of the sight ray (0x10093150, 0x10177860)
    core::Vec3 pos;
    std::vector<OBJ*> lootParts;
    Puppet* zombiePuppet = instanceOf<Puppet>(obj);
    const bool zombie = zombiePuppet && p && type == ScannerPickable::kZombie;  // (+0xE)

    if (!zombie) {
        pos = p ? p->point(false, player) : obj->posGet();
        if (const auto* animal = instanceOf<GPE_Raven>(obj)) pos = animal->scanPoint();
        if (p && p->overrideMinDistance()) range2 = p->minDistance() * p->minDistance();
        if (const AI_InteractiveObjectCallback* l = instanceOf<AI_InteractiveObjectCallback>(obj))
            l->partObjectsGet(lootParts);
    } else {
        core::Mat4 m;
        zombiePuppet->boneMatrixGet(kSpine1, &m);
        pos = {m.m[12] + m.m[0] * 0.2f, m.m[13] + m.m[1] * 0.2f, m.m[14] + m.m[2] * 0.2f};
    }

    // Its scan's duration (+0x288)
    progressDuration_ = scanDuration(p);

    // On screen: its distance from the centre; within the validation circle (+0x14C, + its hysteresis
    // for the one being scanned), unless another is being scanned
    core::Vec3 s;
    ai.CAM_View3Dto2D(0, &pos, &s);
    const f32 sy = s.y - 0.5f, sx = s.x - 0.5f;
    const bool behind = s.z < 0.0f;
    const f32 screen = std::sqrt(sy * sy + sx * sx);
    f32 radius = m_targetValidationDistanceMin2D;

    if (scanningObj && scanningObj == obj) radius = m_targetValidationDistanceMin2DHysteresis + radius;
    bool circle = false;
    if (screen < radius) circle = !scanningObj || scanningObj == obj;

    // In reach: within the range (an objective's: outside its circle's radius − 1 for icon 1, else always)
    const core::Vec3 d{pos.x - player.x, pos.y - player.y, pos.z - player.z};
    const f32 dist2 = d.y * d.y + d.x * d.x + d.z * d.z;
    if (type != ScannerPickable::kMiniMapObjective) {
        if (range2 < dist2 || dist2 == range2) return false;
    } else {
        if (!objective) return false;
        if (objective->icon() == 1) {
            const f32 r = objective->circleRadius() - 1.0f;
            const f32 r2 = r * r;
            if (dist2 < r2 || dist2 == r2) return false;
        }
    }

    if (behind) return false;
    if (type != ScannerPickable::kMiniMapObjective && !(scanningObj && scanningObj == obj)) {
        // In sight: a ray of up to 10 hits from the camera to the point, its object, its group's
        // members (OBJ_MDFGet class 4), its m_excludedObjects and the player's other puppets left out;
        // every hit's game material one to look through (the game materials' manager's m_LookThrough,
        // 0x102A9000)
        physics::Interface& phys = *g_physics_Interface;
        physics::QueryParams* q = phys.queryParamsNew();  // 0x1003C1C0
        physics::Ray* r = phys.rayNew();
        const core::Vec3 delta{pos.x - camera.x, pos.y - camera.y, pos.z - camera.z};

        r->set(&camera, &delta);
        q->ignoreObject(obj);

        // (Its group's members, OBJ_MDFGet class 4 with GRP_ObjGetCount / GRP_ObjGetByRank (526 / 525),
        // those not dying: [I] the group natives aren't implemented, docs/deviations.md T90)
        // (the loot callback's parts, then m_excludedObjects)
        for (OBJ* e : lootParts)
            if (e) q->ignoreObject(e);
        if (p)
            for (u32 key : p->excludedObjects())
                if (OBJ* e = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr) q->ignoreObject(e);
        if (player_ && player_->actor)
            if (Puppet* pp = player_->actor->puppet())
                for (int kind : {1, 2})
                    if (Puppet* k = pp->puppetOfKind(kind); k && k->object) q->ignoreObject(k->object);
        physics::World* w = phys.worldGet(0);
        r->commit();

        q->commit();
        physics::Result* res = phys.castRayWorld(0, w, r, 10, q);  // vt+0x84
        phys.queriesRun(0);                                          // vt+0xFC(0)
        rays_++;
        bool visible = true;
        const GMatManager* gm = GMatManager::instance();
        for (i32 i = 0; res && i < res->countGet(); i++) {
            const physics::CastHit* h = res->hitGet(i);
            if (h && gm && gm->lookThrough(h->gameMaterialGet())) continue;
            visible = false;
            break;
        }

        if (res) phys.resultRelease(res);
        phys.queryParamsRelease(q);
        phys.rayRelease(r);
        if (!visible) return false;
    }

    core::Vec3 s2;
    ai.CAM_View3Dto2D(0, &pos, &s2);
    if (s2.z < 0.0f) return false;

    // (A zombie analysed with a virucide gland (m_ZombieVirucideGland): its marker, +0x3B4: [I] the
    // virucide isn't mirrored)
    // Its tag on the HUD (player 4): scanTag_<n>, made with AddScanTagEvent when there are too few,
    // shown at full alpha and scale, at the point, with its frame (0x101D5BD0)
    const i32 frame = tagFrame(minimap_, obj, p);
    tagsUsed_++;
    if (tags_.size() < tagsUsed_) {
        const std::string name = "scanTag_" + std::to_string(tags_.size());
        if (g_FIRe_FIRe_Interface) {
            const char* arg = name.c_str();
            g_FIRe_FIRe_Interface->eventCall(4, "AddScanTagEvent", 1, &arg);
        }

        auto tag = std::make_unique<HudElement>(name, 4);
        tag->elementCreate();  // vt+0x14
        tag->visibleSet(true);
        tag->alphaSetIfChanged(1.0f);
        tag->scaleSet(1.0f, 1.0f);  // vt+8
        tags_.push_back(std::move(tag));
    }

    HudElement& tag = *tags_[tagsUsed_ - 1];
    tag.positionSetRatio(s2.x, s2.y, 2, true);  // 0x10125570
    if (tag.frame() != frame || (tag.flags() & 4)) {
        tag.frameSet(frame);
        tag.flagsSet((tag.flags() & ~4u) | 8u);
    }

    tag.update(dt);  // vt+0x10
    if (!circle) return false;
    if (0.0f < s2.x && s2.x < 1.0f && 0.0f < s2.y && s2.y < 1.0f) (*inCircle)++;

    // The focus (0x101D978A): while one is being scanned, that one at the distance 0 (the others aren't
    // in the circle then), else one nearer the centre than the best so far (+0x38C); while none is, the
    // focus again at its own distance, else one nearer the centre than the best so far. So once a scan
    // is over, a pickable nearer the centre than the focus takes it
    f32 best = screen;
    bool choose = false;
    if (scanningObj) {
        if (scanningObj == obj) {
            best = 0.0f;
            choose = true;
        } else {
            choose = screen < bestScreen_;
        }
    } else if (focusObj && focusObj == obj) {
        choose = true;
    } else {
        choose = screen < bestScreen_;
    }

    if (choose) {
        bestScreen_ = best;
        bestDistance_ = dist2;
        focusSet({ai.OBJ_ObjRefGet(obj), p});  // 0x101DB380
        focusTested_++;
    }

    return true;
}

}  // namespace rabbids
