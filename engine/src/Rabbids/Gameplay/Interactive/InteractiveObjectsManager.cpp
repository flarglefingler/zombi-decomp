#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// InteractiveObjectsManager (source): rabbids::InteractiveObjectsManager (hash 0xAA513631, size 0x118, registration
// 0x102B69D0, constructor 0x102B4AB0, vtable 0x1034B3F0): the AIManager's selector of the interactive templates. Its
// frame update (0x102B5630) tests every registered template against each player, scores the candidates with its
// three curves and picks the best one (pick 0x102B4E10, noCandidate 0x102B5170).
// Built with -ffp-contract=off, which InteractiveObjects.cpp is not (the two files stay apart for that).
// Was: interactive_objects_manager.cpp (the manager's source; the object's half is InteractiveObjects.cpp).
// Specified in docs/player.md (Interactions).

namespace Rabbids {

namespace {

constexpr f32 kRadToDeg = 57.295776f;  // 0x10321958
constexpr Gear::Vec3 kZ{0, 0, 1};      // DAT_1035C0E8

constexpr int kPlayerSlots = 4;  // the PlayerManager's slots (0x102DB580), and the manager's selections

// The object's custom bits the selection reads
// A template whose object has the first is skipped (docs/player.md, Interactions); the second skips it too, with a
// ScannerPickable that is not analysed (0x1001B0F0, 0x101E0570)
constexpr i64 kCustomBitNotInteractive = 0x10;
constexpr i64 kCustomBitScannerPickable = 2;

// The templates of one object at one point (each coordinate within it) are one candidate (docs/player.md)
constexpr f32 kSamePointTolerance = 0.01f;

Gear::Vec3 column(const Gear::Mat4& matrix, int columnIndex) {
    return {matrix.at(0, columnIndex), matrix.at(1, columnIndex), matrix.at(2, columnIndex)};
}

// FUN_10006C80 / FUN_100110E0: first if second − first >= 0 else second; first if first − second >= 0 else second
f32 minOf(f32 first, f32 second) { return 0.0f <= second - first ? first : second; }
f32 maxOf(f32 first, f32 second) { return 0.0f <= first - second ? first : second; }

Gear::Vec3 normalized(Gear::Vec3 vector) {
    const f32 length = std::sqrt(Gear::dot(vector, vector));

    return length == 0.0f ? vector : vector * (1.0f / length);
}

f32 curveAt(MathCurve* curve, f32 x) {
    // MTH_FloatCurve (no null check in the DLL; [I] a missing curve reads 0)
    return curve ? g_AIFunctionTable->MTH_FloatCurve(curve, x) : 0.0f;
}

using Candidate = InteractiveObjectsManager::Candidate;

// The player's point: the eye (the camera's view object) projected onto the actor's
// vertical axis through its position (0x10300F50)
Gear::Vec3 playerPointOf(Player* player, PlayableActor* actor) {
    Gear::Vec3 playerPoint{};
    Gear::Mat4 actorMatrix;
    actor->object->matrixGetM44(&actorMatrix);
    if (!player->camera()) {
        playerPoint = actor->object->posGet();  // FUN_1019A150
    } else {
        const Gear::Vec3 eye = player->camera()->object->posGet();
        const Gear::Vec3 actorPosition = actor->object->posGet();
        const Gear::Vec3 actorUp = column(actorMatrix, 2);

        playerPoint = projectOnLine(eye, actorPosition, actorPosition + actorUp);
    }

    return playerPoint;
}

// The aim box (vt+0x74): the target moves to the box's point nearest half a metre along the sight
void aimBoxTarget(const InteractiveTemplate* interactiveTemplate, const Gear::Vec3& playerPoint,
                  const Gear::Vec3& templatePoint, const Gear::Vec3& flatDirection, const Gear::Vec3& viewSight,
                  f32 distanceSquared, f32 rangeSquared, Gear::Vec3& toTarget) {
    Gear::Vec3 boxLow, boxHigh;
    if (!(interactiveTemplate->aimBox(&boxLow, &boxHigh) && std::fabs(flatDirection.z) <= 1e-7f)) return;

    // 0x102FF6F0: Y the direction, Z up, X = Y × Z
    const Gear::Vec3 boxForward = normalized(flatDirection);
    Gear::Vec3 boxUp = normalized(kZ);
    Gear::Vec3 boxRight = Gear::cross(boxForward, boxUp);

    if (std::fabs(boxRight.x) <= 1e-7f && std::fabs(boxRight.y) <= 1e-7f && std::fabs(boxRight.z) <= 1e-7f) {
        boxUp.y += 1.0f;
        boxRight = Gear::cross(boxForward, boxUp);
    }

    boxRight = normalized(boxRight);
    boxUp = Gear::cross(boxRight, boxForward);
    Gear::Vec3 inBox = (playerPoint + viewSight * 0.5f) - templatePoint;
    inBox = {Gear::dot(inBox, boxRight), Gear::dot(inBox, boxForward), Gear::dot(inBox, boxUp)};
    if (interactiveTemplate->aimBoxShrinks()) {
        f32 shrinkRatio = distanceSquared / rangeSquared;
        if (1.0f - shrinkRatio < 0.0f) shrinkRatio = 1.0f;

        const f32 shrink = 1.0f - shrinkRatio;
        boxLow = boxLow * shrink;
        boxHigh = boxHigh * shrink;
    }

    const Gear::Vec3 boxMin{minOf(boxLow.x, boxHigh.x), minOf(boxLow.y, boxHigh.y), minOf(boxLow.z, boxHigh.z)};
    const Gear::Vec3 boxMax{maxOf(boxLow.x, boxHigh.x), maxOf(boxLow.y, boxHigh.y), maxOf(boxLow.z, boxHigh.z)};
    inBox = {maxOf(inBox.x, boxMin.x), maxOf(inBox.y, boxMin.y), maxOf(inBox.z, boxMin.z)};
    inBox = {minOf(inBox.x, boxMax.x), minOf(inBox.y, boxMax.y), minOf(inBox.z, boxMax.z)};
    const Gear::Vec3 boxOffset{(boxForward.x * inBox.y + boxRight.x * inBox.x) + boxUp.x * inBox.z,
                               (boxForward.y * inBox.y + boxRight.y * inBox.x) + boxUp.y * inBox.z,
                               (boxForward.z * inBox.y + boxRight.z * inBox.x) + boxUp.z * inBox.z};

    toTarget = (boxOffset + templatePoint) - playerPoint;
}

// The sight: the allowed yaw, then the pitch once turned onto D's heading; or one angle
// (P is playerPoint, T templatePoint, D toTarget, S viewSight). False: the template is out of the sight.
bool sightAccepted(const InteractiveTemplate* interactiveTemplate, const Gear::Vec3& viewSight,
                   const Gear::Vec3& toTarget, bool force, f32 allowedYaw, f32& sightAngle) {
    const f32 allowedPitch = interactiveTemplate->allowedVerticalAngle();
    if (0.0f < allowedPitch) {
        const f32 yaw = vecAngle({viewSight.x, viewSight.y, 0}, {toTarget.x, toTarget.y, 0}, kZ);
        bool inSight = false;
        if (!(allowedYaw < std::fabs(yaw) * kRadToDeg)) {
            const Gear::Vec3 turned = rotateCW(viewSight, -yaw, kZ);  // 0x103016D0
            const f32 pitch = vecAngleUnsigned(turned, toTarget) * kRadToDeg;
            if (!(allowedPitch < pitch)) {
                sightAngle = vecAngleUnsigned(viewSight, toTarget) * kRadToDeg;
                inSight = true;
            }
        }

        if (!inSight && !force) return false;
    } else {
        sightAngle = vecAngleUnsigned(viewSight, toTarget) * kRadToDeg;
        if (!(allowedYaw >= sightAngle) && !force) return false;
    }

    return true;
}

// The line of sight (0x1003C1C0 .. 0x1003C1F0): a ray from P along D in world 0, one
// hit, query mask 1, the player's body (its actor's puppet's kind 0, vt+0x94(0): either
// person's), the template's exclusions and its own object ignored; a hit hides it
bool lineOfSightClear(const InteractiveTemplate* interactiveTemplate, PlayableActor* actor, Gear::Vec3& playerPoint,
                      Gear::Vec3& toTarget) {
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::Ray* ray = physicsInterface.rayNew();
    physics::QueryParams* params = physicsInterface.queryParamsNew();

    ray->set(&playerPoint, &toTarget);
    if (HumanPuppet* puppet = actor->puppet())
        if (const Puppet* first = puppet->puppetOfKind(0)) params->ignoreObject(first->object);
    for (i32 i = 0, count = interactiveTemplate->ignoredCount(); i < count; i++)
        params->ignoreObject(interactiveTemplate->ignored(i));
    params->queryMaskSet(1, 0);
    physics::World* world = physicsInterface.worldGet(0);  // 0x1003CAA0
    ray->commit();
    params->commit();
    physics::Result* result = physicsInterface.castRayWorld(0, world, ray, 1, params);
    physicsInterface.queriesRun(0);
    const bool visible = !result || result->countGet() == 0;
    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(params);
    physicsInterface.rayRelease(ray);

    return visible;
}

// Into the candidates: the templates of one object at one point (0.01) are one
void candidateAdd(std::vector<Candidate>& candidates, InteractiveTemplate* interactiveTemplate, f32 distanceSquared,
                  f32 sightAngle, f32 range, f32 allowedYaw) {
    bool isNew = true;
    for (Candidate& existing : candidates) {
        if (existing.object != interactiveTemplate->object) continue;

        bool samePoint = true;
        for (InteractiveTemplate* member : existing.templates) {
            const Gear::Vec3 newPoint = interactiveTemplate->point();
            const Gear::Vec3 memberPoint = member->point();
            if (std::fabs(memberPoint.x - newPoint.x) > kSamePointTolerance ||
                std::fabs(memberPoint.y - newPoint.y) > kSamePointTolerance ||
                std::fabs(memberPoint.z - newPoint.z) > kSamePointTolerance)
                samePoint = false;
        }

        if (samePoint) {
            existing.templates.push_back(interactiveTemplate);
            isNew = false;
        }
    }

    if (candidates.empty() || isNew) {
        Candidate candidate;  // 0x102B4C30
        candidate.distance = std::sqrt(distanceSquared);
        candidate.angle = sightAngle;
        candidate.range = range;
        candidate.allowed = allowedYaw;
        candidate.templates.push_back(interactiveTemplate);
        candidate.object = interactiveTemplate->object;
        candidates.push_back(candidate);
    }
}

// The per-player half of 0x102B5630: every enabled template of the list tested against the player's point, the
// ones that pass appended to `candidates`
void candidatesGather(const std::vector<InteractiveTemplate*>& templates, Player* player, PlayableActor* actor,
                      std::vector<Candidate>& candidates) {
    Gear::Vec3 playerPoint = playerPointOf(player, actor);

    for (size_t templateIndex = 0; templateIndex < templates.size(); templateIndex++) {
        InteractiveTemplate* interactiveTemplate = templates[templateIndex];
        if (!interactiveTemplate || !interactiveTemplate->enabled()) continue;
        if (interactiveTemplate->object &&
            (g_AIFunctionTable->OBJ_CustomBitsGet(interactiveTemplate->object) & kCustomBitNotInteractive))
            continue;

        interactiveTemplate->refresh(player);
        if (!interactiveTemplate->canInteract(player)) continue;

        // Custom bit 2 with a rabbids::ScannerPickable not analysed (0x1001B0F0, 0x101E0570):
        // skipped (one without stays a candidate)
        if (interactiveTemplate->object &&
            (g_AIFunctionTable->OBJ_CustomBitsGet(interactiveTemplate->object) & kCustomBitScannerPickable))
            if (const ScannerPickable* pickable = instanceOf<ScannerPickable>(interactiveTemplate->object);
                pickable && !pickable->analysed())
                continue;

        const f32 range = interactiveTemplate->range();
        const Gear::Vec3 templatePoint = interactiveTemplate->point();
        const bool force = interactiveTemplate->forced();
        const f32 distanceSquared = ((templatePoint.y - playerPoint.y) * (templatePoint.y - playerPoint.y) +
                                     (templatePoint.x - playerPoint.x) * (templatePoint.x - playerPoint.x)) +
                                    (templatePoint.z - playerPoint.z) * (templatePoint.z - playerPoint.z);
        const f32 rangeSquared = range * range;

        if (!(rangeSquared >= distanceSquared) && !force) continue;

        const Gear::Vec3 templateDirection = interactiveTemplate->direction();
        const Gear::Vec3 flatDirection{templateDirection.x, templateDirection.y, 0};
        const Gear::Vec3 flatToPlayer{playerPoint.x - templatePoint.x, playerPoint.y - templatePoint.y, 0};
        const f32 coneAngle = vecAngleUnsigned(flatDirection, flatToPlayer) * kRadToDeg;

        if (!(interactiveTemplate->angle() * 0.5f >= coneAngle) && !force) continue;

        Gear::Vec3 toTarget{templatePoint.x - playerPoint.x, templatePoint.y - playerPoint.y,
                            templatePoint.z - playerPoint.z};
        if (!player->camera()) continue;

        Gear::Mat4 viewMatrix;
        player->camera()->object->matrixGetM44(&viewMatrix);
        const Gear::Vec3 viewSight = column(viewMatrix, 1);  // the view object's sight

        aimBoxTarget(interactiveTemplate, playerPoint, templatePoint, flatDirection, viewSight, distanceSquared,
                     rangeSquared, toTarget);

        f32 sightAngle = 0;
        const f32 allowedYaw = interactiveTemplate->allowedAngle();
        if (!sightAccepted(interactiveTemplate, viewSight, toTarget, force, allowedYaw, sightAngle)) continue;

        bool visible = true;
        if (interactiveTemplate->lineOfSight())
            visible = lineOfSightClear(interactiveTemplate, actor, playerPoint, toTarget);

        if (!interactiveTemplate->object) continue;
        if (!(visible || force)) continue;
        if (!interactiveTemplate->acceptFinal(player)) continue;

        candidateAdd(candidates, interactiveTemplate, distanceSquared, sightAngle, range, allowedYaw);
    }
}

}  // namespace

InteractiveObjectsManager::InteractiveObjectsManager(const reflx::View& values) {
    Tuning tuning(values, kClassName);
    m_CurveCoef_Angle = curveGet(tuning.readKey("m_CurveCoef_Angle"));
    m_CurveCoef_Distance = curveGet(tuning.readKey("m_CurveCoef_Distance"));
    m_CurveCoef_AllowedAngle = curveGet(tuning.readKey("m_CurveCoef_AllowedAngle"));
}

InteractiveObjectsManager::~InteractiveObjectsManager() {
    // 0x102B4DA0 -> 0x102B4C80: out of the AIManager
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->interactiveObjects() == this)
        aiManager->interactiveObjectsSet(nullptr);
}

void InteractiveObjectsManager::init() {
    // vt+0x0C (0x102B66E0): the AIManager's +0x7C; the selections and the template list emptied
    if (AIManager* aiManager = AIManager::instance()) aiManager->interactiveObjectsSet(this);
    for (Candidate& selection : selections_) selection = Candidate{};
    templates_.clear();
}

void InteractiveObjectsManager::registerTemplate(InteractiveTemplate* interactiveTemplate) {
    templates_.push_back(interactiveTemplate);
}

void InteractiveObjectsManager::unregisterTemplate(InteractiveTemplate* interactiveTemplate, bool alsoSelections) {
    // 0x102B5520
    for (size_t i = 0; i < templates_.size();) {
        if (templates_[i] != interactiveTemplate) {
            i++;
            continue;
        }

        if (!alsoSelections && interactiveTemplate) interactiveTemplate->select(false, nullptr);  // vt+0x54(0, 0)
        templates_.erase(templates_.begin() + i);
    }

    if (alsoSelections)
        for (Candidate& selection : selections_) std::erase(selection.templates, interactiveTemplate);
}

bool InteractiveObjectsManager::registered(const InteractiveTemplate* interactiveTemplate) const {
    return std::find(templates_.begin(), templates_.end(), interactiveTemplate) != templates_.end();
}

std::vector<InteractiveTemplate*> InteractiveObjectsManager::templatesOfType(u32 type) const {
    std::vector<InteractiveTemplate*> matching;
    for (InteractiveTemplate* interactiveTemplate : templates_)
        if (interactiveTemplate && interactiveTemplate->type() == type) matching.push_back(interactiveTemplate);

    return matching;
}

InteractiveTemplate* InteractiveObjectsManager::firstBusy(int playerIndex) const {
    // 0x102B5430: the first template of the selection whose vt+0xE0 is above −1
    for (InteractiveTemplate* interactiveTemplate : selections_[size_t(playerIndex)].templates)
        if (interactiveTemplate && -1.0f < interactiveTemplate->busyValue()) return interactiveTemplate;

    return nullptr;
}

void InteractiveObjectsManager::playersCollect() {
    // 0x102DB580: the PlayerManager's slots with a player, in order
    playerCount_ = 0;
    if (PlayerManager* playerManager = PlayerManager::instance())
        for (int i = 0; i < kPlayerSlots && playerCount_ < kPlayerSlots; i++)
            if (Player* slotPlayer = playerManager->slot(i);
                slotPlayer && !slotPlayer->remote)  // (co-op: not another machine's)
                players_[size_t(playerCount_++)] = slotPlayer;
}

int InteractiveObjectsManager::bestCandidate(const std::vector<Candidate>& candidates) const {
    // 0x102B5630's scoring: Distance(distance / range) + AllowedAngle(allowed) × Angle(angle / allowed),
    // the best above 0
    int best = -1;
    f32 bestScore = 0.0f;
    for (size_t i = 0; i < candidates.size(); i++) {
        const Candidate& candidate = candidates[i];
        const f32 angleRatio = 0.0f < candidate.allowed ? candidate.angle / candidate.allowed : 1.0f;
        const f32 distanceRatio = 0.0f < candidate.range ? candidate.distance / candidate.range : 1.0f;
        const f32 angleCurve = curveAt(m_CurveCoef_Angle, angleRatio);
        const f32 allowedAngleCurve = curveAt(m_CurveCoef_AllowedAngle, candidate.allowed);
        const f32 angleScore = allowedAngleCurve * angleCurve;
        const f32 distanceCurve = curveAt(m_CurveCoef_Distance, distanceRatio);
        const f32 score = distanceCurve + angleScore;

        if (score > bestScore) {
            bestScore = score;
            best = int(i);
        }
    }

    return best;
}

void InteractiveObjectsManager::managerUpdate(f32) {
    // 0x102B5630
    if (templates_.empty()) return;

    playersCollect();

    for (int playerIndex = 0; playerIndex < playerCount_; playerIndex++) {
        Player* player = players_[size_t(playerIndex)];
        if (!player || player->state == 1) continue;  // the selection left as it is

        std::vector<Candidate> candidates;
        PlayableActor* actor = player->actor;  // (+0x44 -> vt+0x12C returns the actor itself)
        if (actor && actor->canSelectInteraction())  // 0x100DD070
            candidatesGather(templates_, player, actor, candidates);

        if (candidates.empty()) {
            noCandidate(playerIndex);
        } else {
            const int best = bestCandidate(candidates);

            if (best != -1) pick(candidates[size_t(best)], playerIndex);
            for (InteractiveTemplate* selectedTemplate : selections_[size_t(playerIndex)].templates)
                if (selectedTemplate) selectedTemplate->select(true, player);  // every frame
        }
    }
}

void InteractiveObjectsManager::pick(const Candidate& candidate, int playerIndex) {
    // 0x102B4E10 (the player looked up by the PlayerManager's slot p: the compacted index of the
    // update stands for it, the same in single player)
    PlayerManager* playerManager = PlayerManager::instance();
    Player* player = playerManager ? playerManager->slot(playerIndex) : nullptr;
    if (!player || !player->actor) return;  // FUN_1019A350

    Candidate& current = selections_[size_t(playerIndex)];

    if (current.templates == candidate.templates) {
        current.angle = candidate.angle;
        current.distance = candidate.distance;
        current.allowed = candidate.allowed;
        current.range = candidate.range;
        if (promptShown_) {
            InteractiveTemplate* busy = firstBusy(playerIndex);
            if (!busy_) {
                if (busy) {
                    busy_ = true;
                    for (InteractiveTemplate* interactiveTemplate : current.templates)
                        if (interactiveTemplate != busy) {
                            interactiveTemplate->promptShow(false);
                            interactiveTemplate->promptSecondary(false);
                        }
                }
            } else if (!busy) {
                promptShown_ = busy_ = false;
                for (InteractiveTemplate* interactiveTemplate : current.templates) {
                    if (!promptShown_) {
                        interactiveTemplate->promptShow(true);
                        interactiveTemplate->promptSecondary(false);
                        promptShown_ = true;
                    } else {
                        interactiveTemplate->promptSecondary(true);
                    }
                }
            }
        }

        return;
    }

    // A new selection
    if (current.object)
        for (InteractiveTemplate* interactiveTemplate : current.templates) {
            interactiveTemplate->promptShow(false);
            interactiveTemplate->promptSecondary(false);
            interactiveTemplate->select(false, nullptr);
        }

    current = candidate;  // 0x102B50C0
    promptShown_ = false;
    busy_ = firstBusy(playerIndex) != nullptr;
    for (InteractiveTemplate* interactiveTemplate : current.templates) {
        if (!promptShown_) {
            interactiveTemplate->select(true, players_[size_t(playerIndex)]);
            if (!busy_) {
                interactiveTemplate->promptShow(true);
                interactiveTemplate->promptSecondary(false);
            }

            promptShown_ = true;
        } else if (!busy_) {
            interactiveTemplate->select(true, players_[size_t(playerIndex)]);
            interactiveTemplate->promptSecondary(true);
        }
    }
}

void InteractiveObjectsManager::noCandidate(int playerIndex) {
    // 0x102B5170
    Candidate& current = selections_[size_t(playerIndex)];
    if (current.object) {
        busy_ = firstBusy(playerIndex) != nullptr;
        for (InteractiveTemplate* interactiveTemplate : current.templates) {
            if (!interactiveTemplate) continue;

            if (!busy_) {
                interactiveTemplate->promptShow(false);
                interactiveTemplate->promptSecondary(false);
            }

            interactiveTemplate->select(false, nullptr);
        }
    }

    current = Candidate{};
    promptShown_ = busy_ = false;  // (u16 +0x110)
}

}  // namespace Rabbids
