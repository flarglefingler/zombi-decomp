// What ZOMBI --headless prints of the survivors' look (the table links, skins, materials and visuals), one check per
// option, each a member of HeadlessRun that the frame loop calls after a frame:
//   --survivor-look    one line per survivor with the first-person puppet, the third-person body parts, the skin and
//                      material picks, the corpse and its bag and torch; printed when the line changes
//   --arms             the weapon's action kit as the puppet's kit holds it, and the depth range bit of the visuals
//   --survivor-visuals the visual, sectors, owner and dynamic state of each of the survivor's objects, every N frames
// visibleMaterial and visibleExtra read what a visual of an object plays (also used by the --zombies --outfits rows,
// HeadlessZombieLog.cpp).
// Was: the old headlessMain's visibleMaterial, visibleExtra, survivorLookCheck, armsCheck and survivorVisualsCheck
// (player.cpp).

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

// The modifiers asked of an object are the first of their component: the visual (LyN::K3D::kComponentVisual, 3) and
// the table that links the parts together (LyN::Tables::kComponent, 7)
constexpr size_t kFirstModifier = 0;

// The size of the text buffer of the --survivor-look line
constexpr size_t kSurvivorLookLineSize = 2000;

// A colour's channels as a visual item holds them (0..1 each) and as they pack into 0xBBGGRR: the scale and the shifts
constexpr i32 kColourChannelMax = 255;
constexpr u32 kGreenShift = 8;
constexpr u32 kBlueShift = 16;

// The weapon's kit the arms check reads: its object's action kit of ID 5, and the action slots it compares (20 to 100)
constexpr i32 kWeaponKitId = 5;
constexpr u32 kFirstWeaponAction = 20;
constexpr u32 kLastWeaponAction = 100;

// The depth range's bit on every visual of an object (the visual's draw mask)
constexpr u32 kDepthRange = 0x100;

// How close the hand IK's end must be to its target to read "on-target" [I]: the gap (in metres) below which the
// check says so; its source is not traced
constexpr f32 kHandIkOnTargetGap = 1e-3f;

}  // namespace

std::pair<u32, u32> HeadlessRun::visibleMaterial(OBJ* object, u32 sub) {
    if (!object) return std::pair<u32, u32>{0, 0};

    auto* visual = dynamic_cast<LyN::K3D::VisualModifier*>(
        LyN::Objects::GameObject::from(object)->modifier(LyN::K3D::kComponentVisual, kFirstModifier));
    if (!visual) return std::pair<u32, u32>{0, 0};

    // The material animation of the sub-part, its first layer's key (none: 0), and the instance colour
    const LyN::K3D::VisualItem item = visual->item();
    u32 key = 0;
    for (const auto& animation : item.matAnims) {
        if (animation.sub == sub && !animation.layers.empty()) {
            key = animation.layers[0].mtaKey;
            break;
        }
    }

    return std::pair<u32, u32>{key, item.instanceColor};
}

u32 HeadlessRun::visibleExtra(OBJ* object) {
    if (!object) return 0;

    auto* visual = dynamic_cast<LyN::K3D::VisualModifier*>(
        LyN::Objects::GameObject::from(object)->modifier(LyN::K3D::kComponentVisual, kFirstModifier));
    if (!visual) return 0;

    // The extra colour packed as 0xBBGGRR
    const LyN::K3D::VisualItem item = visual->item();
    return u32(std::lround(item.extra[0] * kColourChannelMax)) |
           (u32(std::lround(item.extra[1] * kColourChannelMax)) << kGreenShift) |
           (u32(std::lround(item.extra[2] * kColourChannelMax)) << kBlueShift);
}

void HeadlessRun::survivorLookCheck(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!survivorLook) return;

    const SurvivorLook look = player.survivorLook();
    if (!look.first && !look.third) return;

    // What each part plays: its first material and its instance colour (the parts' cloth is the sub-part 1)
    const auto armsMaterial = visibleMaterial(look.arms, 0);
    const auto headMaterial = visibleMaterial(look.head, 0);
    const auto upperMaterial = visibleMaterial(look.upper, 0);
    const auto lowerMaterial = visibleMaterial(look.lower, 0);
    const auto upperCloth = visibleMaterial(look.upper, 1);
    const auto lowerCloth = visibleMaterial(look.lower, 1);
    const auto corpseHeadMaterial = visibleMaterial(look.corpseHead, 0);
    const auto corpseUpperMaterial = visibleMaterial(look.corpseUpper, 0);
    const auto corpseUpperCloth = visibleMaterial(look.corpseUpper, 1);
    const Gear::Vec3 corpsePos = look.corpse ? look.corpse->posGet() : Gear::Vec3{};

    // The first-person puppet's table links (bone hash/id=object:tint), its own skin picks and
    // what 0x1027A0C0 would colour its body parts with
    std::string firstParts;
    if (look.first) {
        if (const auto* table = dynamic_cast<const LyN::Tables::Modifier*>(
                LyN::Objects::GameObject::from(look.first)->modifier(LyN::Tables::kComponent, kFirstModifier))) {
            table->linksVisit([&](u32 channel, u32 id, const LyN::Objects::GameObject& part) {
                auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(
                    part.modifier(LyN::K3D::kComponentVisual, kFirstModifier));
                firstParts +=
                    Gear::format("%s%08X/%u=%s:%08X", firstParts.empty() ? "" : ",", channel, id,
                                 library.nameOf(part.key()).c_str(), visual ? visual->item().instanceColor : 0u);
            });
        }
    }

    char line[kSurvivorLookLineSize];
    std::snprintf(
        line, sizeof line,
        "survivor %u family %d outfit %d first %s arms %s armsDraw %08X/%08X first-skin %d/%d head-mat %d rgba %08X "
        "parts %s third %s head %s head-id %d accessory %d %s skin %d/%d material %08X/%08X/%08X tint "
        "%08X/%08X/%08X cloth %08X/%08X voice %d %08X bound %08X corpse %s body %s head %s accessory %s upper %s "
        "lower %s head-id %d skin %d/%d material %08X/%08X cloth %08X bag %s visible %d level %d torch %s visible %d "
        "at %.3f,%.3f,%.3f",
        look.index, look.family, look.outfit, objName(look.first).c_str(), objName(look.arms).c_str(),
        armsMaterial.first, armsMaterial.second, look.firstSkinSet, look.firstSkinColor, look.firstSkinHead,
        look.firstSkinRgba, firstParts.empty() ? "-" : firstParts.c_str(), objName(look.third).c_str(),
        objName(look.head).c_str(), look.headId, look.accessoryId, objName(look.accessory).c_str(), look.skinSet,
        look.skinColor, headMaterial.first, upperMaterial.first, lowerMaterial.first, headMaterial.second,
        upperMaterial.second, lowerMaterial.second, upperCloth.first, lowerCloth.first, look.voiceIndex, look.voiceBank,
        look.boundVoiceObject, look.corpse ? (look.corpseInfected ? "zombie" : "human") : "-",
        objName(look.corpse).c_str(), objName(look.corpseHead).c_str(), objName(look.corpseAccessory).c_str(),
        objName(look.corpseUpper).c_str(), objName(look.corpseLower).c_str(), look.corpseHeadId, look.corpseSkinSet,
        look.corpseSkinColor, corpseHeadMaterial.first, corpseUpperMaterial.first, corpseUpperCloth.first,
        objName(look.corpseBag).c_str(), look.corpseBagVisible ? 1 : 0, look.corpseBagLevel,
        objName(look.corpseTorch).c_str(), look.corpseTorchVisible ? 1 : 0, corpsePos.x, corpsePos.y, corpsePos.z);

    if (line != lastSurvivorLook) std::printf("%6u %7.3f look %s\n", frame, frame * dt, line);
    lastSurvivorLook = line;
}

void HeadlessRun::armsCheck(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!armsLog) return;

    const PlayerState playerState = player.state();
    const LyN::Objects::GameObject* puppet = player.puppetObject();
    const auto* kit =
        puppet ? static_cast<const LyN::Actions::Modifier*>(puppet->modifier(LyN::Actions::kComponent, kFirstModifier))
               : nullptr;

    if (!kit) return;

    // The weapon's kit the merge reads: its object's action kit of ID 5
    const LyN::Objects::GameObject* weapon =
        playerState.weaponObject ? LyN::Objects::GameObject::from(playerState.weaponObject) : nullptr;
    const auto* weaponKit =
        weapon
            ? static_cast<const LyN::Actions::Modifier*>(weapon->modifierById(LyN::Actions::kComponent, kWeaponKitId))
            : nullptr;

    // How many of the puppet's weapon actions are its own kit's, and how many are the held weapon's
    u32 own = 0;
    u32 held = 0;
    for (u32 i = kFirstWeaponAction; i <= kLastWeaponAction; i++) {
        const LyN::Actions::Action* action = kit->table().actions[i];
        if (kit->kit() && action == kit->kit()->action(i)) own++;
        if (weaponKit && action == weaponKit->table().actions[i]) held++;
    }

    // The depth range's bit on every visual of an object: how many have it (on) of how many there are (total)
    auto countDepthRange = [&](const LyN::Objects::GameObject& object, u32& on, u32& total) {
        for (const auto& modifier : object.modifiers()) {
            if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get())) {
                total++;
                if (visual->drawMask() & kDepthRange) on++;
            }
        }
    };

    u32 armsOn = 0;
    u32 armsTotal = 0;
    u32 weaponOn = 0;
    u32 weaponTotal = 0;

    if (const auto* table =
            dynamic_cast<const LyN::Tables::Modifier*>(puppet->modifier(LyN::Tables::kComponent, kFirstModifier))) {
        table->linksVisit([&](u32, u32, const LyN::Objects::GameObject& part) {
            // (the weapon's puppet hangs on the same table: counted apart)
            if (!playerState.weaponPuppetObject ||
                &part != LyN::Objects::GameObject::from(playerState.weaponPuppetObject))
                countDepthRange(part, armsOn, armsTotal);
        });
    }

    countDepthRange(*puppet, armsOn, armsTotal);
    if (playerState.weaponPuppetObject) {
        countDepthRange(*LyN::Objects::GameObject::from(playerState.weaponPuppetObject), weaponOn, weaponTotal);
    }

    // The hand IK: whether it runs, and whether its end reaches its target. (A nested ternary on purpose: an if chain
    // or a helper lambda for the text makes the compiler lay the function out differently.)
    const u32 slots = kLastWeaponAction - kFirstWeaponAction + 1;
    const std::string line = Gear::format("weapon %s kit own %u/%u held %u/%u range arms %u/%u weapon %u/%u hand-ik %s",
                                          weapon ? library.nameOf(weapon->key()).c_str() : "-", own, slots, held, slots,
                                          armsOn, armsTotal, weaponOn, weaponTotal,
                                          !playerState.handIkRuns                      ? "none"
                                          : playerState.handIkGap < kHandIkOnTargetGap ? "runs on-target"
                                                                                       : "runs off-target");

    if (line != lastArms) std::printf("%6u %7.3f arms %s\n", frame, frame * dt, line.c_str());
    lastArms = line;
}

void HeadlessRun::survivorVisualsCheck(u32 frame) {
    LyN::BigFile::Library& library = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!survivorVisuals || frame % u32(every) != 0) return;

    const SurvivorLook look = player.survivorLook();

    // One line of an object: its serial, control word, position, the owner of its table link, its sectors, and its
    // visual's dynamic state and whether its spherical harmonics have a hit
    auto printVisual = [&](const char* label, OBJ* object) {
        if (!object) return;

        const LyN::Objects::GameObject* gameObject = LyN::Objects::GameObject::from(object);
        const Gear::Vec3 position = object->posGet();
        std::string sectors;

        for (u8 i = 0; i < gameObject->sectors.count; ++i) {
            sectors += (i ? "," : "") + std::to_string(gameObject->sectors.sector[i]);
        }

        const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(
            gameObject->modifier(LyN::K3D::kComponentVisual, kFirstModifier));
        const LyN::K3D::VisualItem item = visual ? visual->item() : LyN::K3D::VisualItem{};

        std::printf(
            "%6u %7.3f visual %s %s serial %u control %08X at %.3f,%.3f,%.3f owner %s sectors %s dynamic %u sh %u\n",
            frame, frame * dt, label, objName(object).c_str(), gameObject->serial, gameObject->control, position.x,
            position.y, position.z,
            gameObject->tableLink && gameObject->tableLink->owner
                ? library.nameOf(gameObject->tableLink->owner->key()).c_str()
                : "-",
            sectors.c_str(), item.dynamicState, item.shData && item.shData->hasHit ? 1u : 0u);
    };

    printVisual("first", look.first);
    printVisual("arms", look.arms);
    printVisual("third", look.third);
    printVisual("head", look.head);
    printVisual("accessory", look.accessory);
    printVisual("upper", look.upper);
    printVisual("lower", look.lower);
    printVisual("corpse", look.corpse);
    printVisual("corpseHead", look.corpseHead);
    printVisual("corpseAccessory", look.corpseAccessory);

    if (look.cine) {
        // The cinematic survivor's modifiers in their order (component classes; a copy the
        // preview inserted, 0x631CF0's flag 0x10, isn't marked), its head and its backpack
        const LyN::Objects::GameObject* cinematic = LyN::Objects::GameObject::from(look.cine);
        std::string classes;
        for (const auto& modifier : cinematic->modifiers()) {
            classes += Gear::format("%s%u", classes.empty() ? "" : ",", modifier->type());
        }

        std::printf("%6u %7.3f cine %s control %08X modifiers %s head-id %d bag %s visible %d level %d\n", frame,
                    frame * dt, objName(look.cine).c_str(), cinematic->control, classes.c_str(), look.cineHeadId,
                    objName(look.cineBag).c_str(), look.cineBagVisible ? 1 : 0, look.cineBagLevel);
        printVisual("cine", look.cine);
        printVisual("cineHead", look.cineHead);
        printVisual("cineAccessory", look.cineAccessory);
        printVisual("cineBag", look.cineBag);
        printVisual("cineUpper", look.cineUpper);
        printVisual("cineLower", look.cineLower);
    }

    // The heads of the live players: the objects the level duplicated for them
    for (const auto& object : player.objects().all()) {
        const LyN::Objects::GameObject* gameObject = object.get();
        if (!gameObject->duplicated || gameObject->destroyed) continue;

        const std::string name = library.nameOf(gameObject->key());
        if (name.find("_FirstPlayer.obj") != std::string::npos || name.find("_SecondPlayer.obj") != std::string::npos) {
            printVisual("liveHead", object.get());
        }
    }
}

}  // namespace Host::Tools
