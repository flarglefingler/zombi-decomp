// What --survivor-look, --arms and --survivor-visuals print of the survivors' look: the table links, skins, materials and visuals.
// Was: the old headlessMain's visibleMaterial, visibleExtra, survivorLookCheck, armsCheck and survivorVisualsCheck.

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

std::pair<u32, u32> HeadlessRun::visibleMaterial(OBJ* o, u32 sub) {
    if (!o) return std::pair<u32, u32>{0, 0};
    auto* v = dynamic_cast<LyN::K3D::VisualModifier*>(LyN::Objects::GameObject::from(o)->modifier(3, 0));
    if (!v) return std::pair<u32, u32>{0, 0};
    const LyN::K3D::VisualItem it = v->item();
    u32 key = 0;
    for (const auto& anim : it.matAnims)
        if (anim.sub == sub && !anim.layers.empty()) {
            key = anim.layers[0].mtaKey;
            break;
        }

    return std::pair<u32, u32>{key, it.instanceColor};
}

u32 HeadlessRun::visibleExtra(OBJ* o) {
    if (!o) return 0;
    auto* v = dynamic_cast<LyN::K3D::VisualModifier*>(LyN::Objects::GameObject::from(o)->modifier(3, 0));
    if (!v) return 0;
    const LyN::K3D::VisualItem it = v->item();
    return u32(std::lround(it.extra[0] * 255)) | (u32(std::lround(it.extra[1] * 255)) << 8) |
           (u32(std::lround(it.extra[2] * 255)) << 16);
}

void HeadlessRun::survivorLookCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!survivorLook) return;
    const SurvivorLook s = player.survivorLook();
    if (!s.first && !s.third) return;
    const auto armsMaterial = visibleMaterial(s.arms, 0), headMaterial = visibleMaterial(s.head, 0),
               upperMaterial = visibleMaterial(s.upper, 0), lowerMaterial = visibleMaterial(s.lower, 0),
               upperCloth = visibleMaterial(s.upper, 1), lowerCloth = visibleMaterial(s.lower, 1),
               corpseHeadMaterial = visibleMaterial(s.corpseHead, 0),
               corpseUpperMaterial = visibleMaterial(s.corpseUpper, 0),
               corpseUpperCloth = visibleMaterial(s.corpseUpper, 1);
    const Gear::Vec3 corpsePos = s.corpse ? s.corpse->posGet() : Gear::Vec3{};

    // The first-person puppet's table links (bone hash/id=object:tint), its own skin picks and
    // what 0x1027A0C0 would colour its body parts with
    std::string firstParts;
    if (s.first)
        if (const auto* table =
                dynamic_cast<const LyN::Tables::Modifier*>(LyN::Objects::GameObject::from(s.first)->modifier(7, 0)))
            table->linksVisit([&](u32 channel, u32 id, const LyN::Objects::GameObject& o) {
                auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(o.modifier(3, 0));
                firstParts += Gear::format("%s%08X/%u=%s:%08X", firstParts.empty() ? "" : ",", channel, id,
                                           lib.nameOf(o.key()).c_str(), v ? v->item().instanceColor : 0u);
            });

    char line[2000];
    std::snprintf(
        line, sizeof line,
        "survivor %u family %d outfit %d first %s arms %s armsDraw %08X/%08X first-skin %d/%d head-mat %d rgba %08X parts %s third %s head %s head-id %d accessory %d %s skin %d/%d material %08X/%08X/%08X tint %08X/%08X/%08X cloth %08X/%08X voice %d %08X bound %08X corpse %s body %s head %s accessory %s upper %s lower %s head-id %d skin %d/%d material %08X/%08X cloth %08X bag %s visible %d level %d torch %s visible %d at %.3f,%.3f,%.3f",
        s.index, s.family, s.outfit, objName(s.first).c_str(), objName(s.arms).c_str(), armsMaterial.first,
        armsMaterial.second, s.firstSkinSet, s.firstSkinColor, s.firstSkinHead, s.firstSkinRgba,
        firstParts.empty() ? "-" : firstParts.c_str(), objName(s.third).c_str(), objName(s.head).c_str(), s.headId,
        s.accessoryId, objName(s.accessory).c_str(), s.skinSet, s.skinColor, headMaterial.first, upperMaterial.first,
        lowerMaterial.first, headMaterial.second, upperMaterial.second, lowerMaterial.second, upperCloth.first,
        lowerCloth.first, s.voiceIndex, s.voiceBank, s.boundVoiceObject,
        s.corpse ? (s.corpseInfected ? "zombie" : "human") : "-", objName(s.corpse).c_str(),
        objName(s.corpseHead).c_str(), objName(s.corpseAccessory).c_str(), objName(s.corpseUpper).c_str(),
        objName(s.corpseLower).c_str(), s.corpseHeadId, s.corpseSkinSet, s.corpseSkinColor, corpseHeadMaterial.first,
        corpseUpperMaterial.first, corpseUpperCloth.first, objName(s.corpseBag).c_str(), s.corpseBagVisible ? 1 : 0,
        s.corpseBagLevel, objName(s.corpseTorch).c_str(), s.corpseTorchVisible ? 1 : 0, corpsePos.x, corpsePos.y,
        corpsePos.z);
    if (line != lastSurvivorLook) std::printf("%6u %7.3f look %s\n", f, f * dt, line);
    lastSurvivorLook = line;
}

void HeadlessRun::armsCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!armsLog) return;
    const PlayerState p = player.state();
    const LyN::Objects::GameObject* puppet = player.puppetObject();
    const auto* kit =
        puppet ? static_cast<const LyN::Actions::Modifier*>(puppet->modifier(LyN::Actions::kComponent, 0)) : nullptr;

    if (!kit) return;

    // The weapon's kit the merge reads: its object's action kit of ID 5
    constexpr i32 kWeaponKitId = 5;
    constexpr u32 kFirstWeaponAction = 20, kLastWeaponAction = 100;
    const LyN::Objects::GameObject* weapon = p.weaponObject ? LyN::Objects::GameObject::from(p.weaponObject) : nullptr;
    const auto* weaponKit =
        weapon
            ? static_cast<const LyN::Actions::Modifier*>(weapon->modifierById(LyN::Actions::kComponent, kWeaponKitId))
            : nullptr;
    u32 own = 0, held = 0;

    for (u32 i = kFirstWeaponAction; i <= kLastWeaponAction; i++) {
        const LyN::Actions::Action* action = kit->table().actions[i];
        if (kit->kit() && action == kit->kit()->action(i)) own++;
        if (weaponKit && action == weaponKit->table().actions[i]) held++;
    }

    // The depth range's bit on every visual of an object
    constexpr u32 kDepthRange = 0x100;
    auto ranged = [&](const LyN::Objects::GameObject& o, u32& on, u32& all) {
        for (const auto& m : o.modifiers())
            if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get())) {
                all++;
                if (v->drawMask() & kDepthRange) on++;
            }
    };

    u32 armsOn = 0, armsAll = 0, weaponOn = 0, weaponAll = 0;
    if (const auto* table = dynamic_cast<const LyN::Tables::Modifier*>(puppet->modifier(7, 0)))
        table->linksVisit([&](u32, u32, const LyN::Objects::GameObject& o) {
            // (the weapon's puppet hangs on the same table: counted apart)
            if (!p.weaponPuppetObject || &o != LyN::Objects::GameObject::from(p.weaponPuppetObject))
                ranged(o, armsOn, armsAll);
        });
    ranged(*puppet, armsOn, armsAll);
    if (p.weaponPuppetObject) ranged(*LyN::Objects::GameObject::from(p.weaponPuppetObject), weaponOn, weaponAll);

    const u32 slots = kLastWeaponAction - kFirstWeaponAction + 1;
    const std::string line = Gear::format("weapon %s kit own %u/%u held %u/%u range arms %u/%u weapon %u/%u hand-ik %s",
                                          weapon ? lib.nameOf(weapon->key()).c_str() : "-", own, slots, held, slots,
                                          armsOn, armsAll, weaponOn, weaponAll,
                                          !p.handIkRuns         ? "none"
                                          : p.handIkGap < 1e-3f ? "runs on-target"
                                                                : "runs off-target");

    if (line != lastArms) std::printf("%6u %7.3f arms %s\n", f, f * dt, line.c_str());
    lastArms = line;
}

void HeadlessRun::survivorVisualsCheck(u32 f) {
    LyN::BigFile::Library& lib = *library_;
    PlayerSession& player = *player_;
    const f32& dt = dt_;

    if (!survivorVisuals || f % u32(every) != 0) return;
    const SurvivorLook s = player.survivorLook();
    auto state = [&](const char* label, OBJ* object) {
        if (!object) return;
        const LyN::Objects::GameObject* o = LyN::Objects::GameObject::from(object);
        const Gear::Vec3 p = object->posGet();
        std::string sectors;

        for (u8 i = 0; i < o->sectors.count; ++i) sectors += (i ? "," : "") + std::to_string(o->sectors.sector[i]);
        const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(o->modifier(3, 0));
        const LyN::K3D::VisualItem it = v ? v->item() : LyN::K3D::VisualItem{};
        std::printf(
            "%6u %7.3f visual %s %s serial %u control %08X at %.3f,%.3f,%.3f owner %s sectors %s dynamic %u sh %u\n", f,
            f * dt, label, objName(object).c_str(), o->serial, o->control, p.x, p.y, p.z,
            o->tableLink && o->tableLink->owner ? lib.nameOf(o->tableLink->owner->key()).c_str() : "-", sectors.c_str(),
            it.dynamicState, it.shData && it.shData->hasHit ? 1u : 0u);
    };

    state("first", s.first);
    state("arms", s.arms);
    state("third", s.third);
    state("head", s.head);
    state("accessory", s.accessory);
    state("upper", s.upper);
    state("lower", s.lower);
    state("corpse", s.corpse);
    state("corpseHead", s.corpseHead);
    state("corpseAccessory", s.corpseAccessory);

    if (s.cine) {
        // The cinematic survivor's modifiers in their order (component classes; a copy the
        // preview inserted, 0x631CF0's flag 0x10, isn't marked), its head and its backpack
        const LyN::Objects::GameObject* c = LyN::Objects::GameObject::from(s.cine);
        std::string classes;
        for (const auto& m : c->modifiers()) classes += Gear::format("%s%u", classes.empty() ? "" : ",", m->type());
        std::printf("%6u %7.3f cine %s control %08X modifiers %s head-id %d bag %s visible %d level %d\n", f, f * dt,
                    objName(s.cine).c_str(), c->control, classes.c_str(), s.cineHeadId, objName(s.cineBag).c_str(),
                    s.cineBagVisible ? 1 : 0, s.cineBagLevel);
        state("cine", s.cine);
        state("cineHead", s.cineHead);
        state("cineAccessory", s.cineAccessory);
        state("cineBag", s.cineBag);
        state("cineUpper", s.cineUpper);
        state("cineLower", s.cineLower);
    }

    for (const auto& object : player.objects().all()) {
        const LyN::Objects::GameObject* o = object.get();
        if (!o->duplicated || o->destroyed) continue;
        const std::string name = lib.nameOf(o->key());
        if (name.find("_FirstPlayer.obj") != std::string::npos || name.find("_SecondPlayer.obj") != std::string::npos)
            state("liveHead", object.get());
    }
}

}  // namespace Host::Tools
