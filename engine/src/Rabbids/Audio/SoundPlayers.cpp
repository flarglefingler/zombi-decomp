#include "Rabbids/Audio/SoundPlayers.h"

#include <cmath>
#include <algorithm>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

// SoundPlayers (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   SoundPlayers.cpp            (no class of its own)
//   SoundPlayers.cpp               (no class of its own)
//   SoundPlayers.cpp                   (no class of its own)
//   SoundPlayers.cpp         (no class of its own)
//   SoundPlayers.cpp              (no class of its own)

namespace Rabbids {

SND_DistancePlayer::SND_DistancePlayer(const reflx::View&) {}

void SND_DistancePlayer::update(f32) {
    // 0x10250DC0: the first active player's actor (0x102DB610) object's position, the origin
    // (DAT_1039A3B0) without one; the distance to this object's position as a float (SQRTPS)
    Gear::Vec3 player{};
    PlayerManager* pm = PlayerManager::instance();
    for (u32 slot = 0; pm && slot < 4; ++slot) {
        const Player* gamePlayer = pm->player(slot);
        if (gamePlayer && gamePlayer->state == 0 && gamePlayer->actor) {
            player = gamePlayer->actor->object->posGet();
            break;
        }
    }

    const Gear::Vec3 own = object->posGet();
    const f32 dy = player.y - own.y;
    const f32 dx = player.x - own.x;
    const f32 dz = player.z - own.z;
    const f32 distance = std::sqrt(dy * dy + dx * dx + dz * dz);

    g_slib_ai->instanceParamSet(0, kGlobalParameterId, distance);  // vt+0x88
}

void SND_DistancePlayer::startStop(i32 start) {
    // 0x10250D40
    if (start == 0) g_slib_ai->instanceParamSet(0, kGlobalParameterId, 0.0f);
    g_AIFunctionTable->OBJ_ControlApplySet(object, start);  // sign-extended: the DLL passes the int as an i64
}

namespace {
i32 computeStartStop(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_ComputeStartStop (0x10250D10 -> 0x10250D40) {m_Start} (class 0x2E0E9CE0, one integer): the SCR
    // stock's word 0, else the trigger's struct (0x10250C90); 0 without parameters; always 0 otherwise
    i32 start = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        start = i32(stockWord(stock, 0));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        start = v->i32Field("m_Start").value_or(v->boolField("m_Start").value_or(false) ? 1 : 0);
    }

    if (auto* player = dynamic_cast<SND_DistancePlayer*>(instance)) player->startStop(start);
    return 0;
}

reflx::Method g_methods[] = {
    {"Exec_ComputeStartStop", 0, 0, &computeStartStop},  // 0x10250D10
};
}  // namespace

void SND_DistancePlayer::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

namespace {
constexpr i64 kSoundKit = 0x16;  // a sound kit's component type
}

bool soundListPlaying(const SoundInstanceList& list) {
    bool playing = false;
    for (i32 id : list.instances) playing |= g_AIFunctionTable->SND_InstanceIsPlaying(id) != 0;
    return playing;
}

void soundListStop(SoundInstanceList& list) {
    for (i32 id : list.instances)
        if (list.item != -1 && g_AIFunctionTable->SND_InstanceIsPlaying(id) != 0)
            g_AIFunctionTable->SND_InstanceStop(id);
    list.item = -1;
}

void soundListParamSet(const SoundInstanceList& list, u32 id, f32 value) {
    for (i32 instance : list.instances) g_slib_ai->instanceParamSet(instance, id, value);
}

i32 soundKitItemPlay(MDF* kit, u32 bank, i32 item, OBJ* follow, bool flag1) {
    // 0x1003A4C0
    if (!kit) return 0;
    const SLibSound* sound = g_slib_ai->bankItemGet(g_snk_Interface->kitBankGet(kit, bank), u32(item));
    if (!sound) return 0;
    const i32 instance = g_slib_ai->play(sound, (flag1 ? 1u : 0u) | 2u, kit);
    if (follow && instance) g_slib_ai->instanceOwnerSet(instance, follow, 1, 1, 0xFF);

    return instance;
}

void SoundKitPlayer::listOwnerSet(bool own, OBJ* object, i32 position, i32 orientation, i32 mode) const {
    // 0x10039D40
    for (i32 instance : (own ? own_ : tracked_).instances)
        g_slib_ai->instanceOwnerSet(instance, object, position, orientation, mode);
}

void SoundKitPlayer::init(OBJ* object) {
    // 0x10039B30
    object_ = object;
    reset_ = true;
    own_ = {{-1}, -1};
    kits_.clear();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (i64 id = 0; id < ai.OBJ_MdfCountGetByType(object, kSoundKit); id++)
        if (MDF* kit = ai.OBJ_MDFGetByID(object, kSoundKit, id)) kits_.push_back(kit);
}

i32 SoundKitPlayer::play(SoundInstanceList& list, i32 item, OBJ* owner, i32 kitRank, bool force, i64 flags,
                         i32 switchVariable, i32 switchValue, u32 bank) {
    // 0x10039F00
    i32 result = -1;
    if (list.instances.empty() || list.untracked() || force || !soundListPlaying(list) || list.item != item) {
        // The game plays once for the active viewports (FUN_102DB580, at most 4) whose listener is
        // within the item's audible distance (FUN_10246030) of the sound's object, or once without
        // a viewport. [I] Single player's one viewport listens at the player, whose sounds these are:
        // once.
        result = playKit(list, kitRank, item, owner, flags, switchVariable, switchValue, bank);
        reset_ = true;
        if (result != -1) return result;
    }

    // (the list's first instance; [I] 0 for an empty list, whose first slot the DLL would read)
    return list.instances.empty() ? 0 : list.instances[0];
}

i32 SoundKitPlayer::playKit(SoundInstanceList& list, i32 kitRank, i32 item, OBJ* owner, i64 flags, i32 switchVariable,
                            i32 switchValue, u32 bank) {
    // 0x1003A1C0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (kitRank < 0 || size_t(kitRank) >= kits_.size()) return -1;
    MDF* kit = kits_[size_t(kitRank)];
    if (!kit) return -1;
    if (switchVariable >= 0 && switchValue >= 0) g_slib_ai->switchSet(kit, switchVariable, switchValue);
    OBJ* follow = owner ? owner : ai.MDF_OwnerGet(kit);

    // (the debug display of the item and the switch, STR_DisplayViewport_W, when a debug flag is set)
    if (list.untracked()) return i32(ai.SND_Play(kit, item, follow, flags));
    if (reset_) {
        soundListStop(list);  // 0x1003A440
        list.instances.clear();
        list.item = item;
        reset_ = false;
    }

    // 0x1003A4C0: the kit's bank, its item, played with the kit as the switch owner, following the
    // object. The play flags are 3 | (a stale value & 0xFFFFFF82), a local that's never set
    // (known-bugs.md #29); slib::ai only reads bits 1, 2, 4, 8 and 0x20, so it's 3.
    const i32 instance = soundKitItemPlay(kit, bank, item, follow, true);
    list.instances.push_back(instance);

    return instance;
}

namespace {

// 0x1024E090, hash 0x758B5AB8: plays sound signals from a colocated action kit.
// The NPC's gamecode and its action-sound instance are separate modifiers.
class SoundAction final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundAction";
    explicit SoundAction(const reflx::View&) {}
    void init() override {
        // 0x1024DCE0
        kit_ = g_AIFunctionTable->OBJ_MDFGet(object, 0xF, 0);
        sounds_.init(object);
        stop();
    }

    void start() override {
        // 0x1024DD90, stop on apply-off and destruction.
        auto& engine = *g_ai_EngineInterface;
        engine.callbackAdd(modifier, ai::kCallbackApplyOff, modifier, stopCallback);
        engine.callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, stopCallback);
    }

    void update(f32) override;

private:
    static void stopCallback(ai::Model* model) { static_cast<SoundAction*>(model)->stop(); }
    void stop() {
        for (auto& list : active_) soundListStop(list);
        active_.clear();
    }

    MDF* kit_ = nullptr;
    SoundKitPlayer sounds_;
    SoundInstanceList oneShot_{{-1}, -1};
    std::vector<SoundInstanceList> active_;
};

void SoundAction::update(f32) {
    // 0x1024D780: reap completed signal sounds and consume list 2000.
    std::erase_if(active_, [](auto& list) {
        if (soundListPlaying(list)) return false;
        soundListStop(list);
        return true;
    });

    if (!kit_) return;
    const auto& ai = *g_AIFunctionTable;
    constexpr i64 kSounds = 2000;
    const i64 count = ai.ACT_CurNumSignalsGet(kit_, kSounds);

    for (i64 i = 0; i < count; ++i) {
        if (ai.ACT_CurSignalTypeGet(kit_, kSounds, i) != 1) continue;
        const i32 item = i32(ai.ACT_CurSignalSoundIdGet(kit_, kSounds, i));
        const u32 flags = u32(ai.ACT_CurSignalFlagsGet(kit_, kSounds, i));
        auto play = [&](SoundInstanceList& list) {
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit_, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit_, kSounds, i));
            const i32 instance = sounds_.play(list, item, object, rank, false, 0xFFFFFFFFu, -1, -1, bank);
            const i32 channel = i32(ai.ACT_CurSignalSoundChannelGet(kit_, kSounds, i));

            if (instance > 0 && channel != 0xFF) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, channel);
        };

        if (!ai.ACT_CurSignalSoundIsStopOnOut(kit_, kSounds, i)) {
            if (flags & 5) play(oneShot_);
            continue;
        }

        const auto found =
            std::find_if(active_.begin(), active_.end(), [item](const auto& list) { return list.item == item; });
        if (flags & 6) {
            if (found != active_.end()) {
                soundListStop(*found);
                active_.erase(found);
            }
        } else if ((flags & 1) && found == active_.end()) {
            active_.push_back({{0}, 0});
            play(active_.back());
        }
    }
}

}  // namespace

void soundActionRegister() { registerClass<SoundAction>(); }

void SoundAreaForManager::init() {
    // 0x102A5F50
    MDF* field = g_AIFunctionTable->OBJ_MDFGet(object, 0x17, 0);

    // [I] The DLL calls the manager without a test; a session without Mng_Sound.obj skips it
    if (AIManager* m = AIManager::instance(); m && m->sound()) m->sound()->fieldAdd(field, object);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);  // 0x1000B280
}

void SoundAreaForManager::beforeDestroy(ai::Model* model) {
    // 0x102A5F00: with the manager and its sound (AI manager +0x40), the object's sound field (class 0x17) out of the
    // manager's list (0x102A50B0), then the AI modifier's world callbacks (engine interface vt+0x58)
    if (AIManager* m = AIManager::instance(); m && m->sound()) {
        MDF* field = g_AIFunctionTable->OBJ_MDFGet(model->object, 0x17, 0);
        m->sound()->fieldRemove(field);
    }

    g_ai_EngineInterface->worldCallbacksRemove(model->modifier);
}

void SoundBankObject::init() {
    // 0x102BDD50: through the game's managers (DAT_1038D7B4 +0x8C, the characters manager; [I]
    // found as the one in the world), 0x102BD710 sets its +0xF4
    if (CharactersCyclingManager* m = CharactersCyclingManager::instance()) m->setSoundBankObject(this);
}

}  // namespace Rabbids
