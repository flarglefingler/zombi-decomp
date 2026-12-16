#include "Rabbids/Audio/SoundPlayers.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cmath>
#include <algorithm>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

// SoundPlayers (source): the gamecode's sound helpers and the small sound objects.
// SND_DistancePlayer feeds the sound system's global parameter 20 with the player's distance (and its script
// method Exec_ComputeStartStop); SoundKitPlayer and the SoundInstanceList functions are the helper that plays
// the items of an object's sound kits (used by puppets, doors, impacts and SoundAction); SoundAction (registered,
// file-local) plays the sound signals of an action kit; SoundAreaForManager gives its object's sound field to
// the SoundManager; SoundBankObject tells the characters manager which object holds the survivors' sound banks.
// docs/formats/sound.md, The gamecode's interface; docs/player.md, How the player plays a sound.
//
// Was: snd_distance_player.cpp, sound_kit_player.cpp, sound_action.cpp, sound_area_for_manager.cpp,
// sound_bank_object.cpp. Each class keeps the comments of its old file below, with the addresses and markers.

namespace Rabbids {

namespace {
// Component types of an object's modifiers (OBJ_MDFGet / OBJ_MDFGetByID's `type`)
constexpr i64 kSoundKit = 0x16;         // a sound kit's component type
constexpr i64 kSoundField = 0x17;       // a sound field's component type (SoundAreaForManager's object)
constexpr i64 kActionKitComponent = 0xF;  // an action kit's component class (15, AiFunctionTable.h)

// SND_DistancePlayer::update (0x10250DC0): the players' four slots, and the state a player must have
constexpr u32 kPlayerSlots = 4;
constexpr i32 kPlayerStateSelectable = 0;  // Player::state (+0x18): 1 is skipped by the selection (0x102DB610)

// slib::ai instanceOwnerSet's `mode` (vt+0x90, 0xC32AF0): 0xFF follows with all modes. 0x1024D780 also tests
// a signal's channel against it (`!= 0xFF`): only another channel is passed on as the mode
constexpr i32 kFollowModeAll = 0xFF;

// SND_Play's flags as the DLL passes them: every bit (0xFFFFFFFF)
constexpr u32 kPlayFlagsAll = 0xFFFFFFFFu;

// SoundAction::update (0x1024D780): the action kit's sound signals
constexpr i64 kSoundSignalList = 2000;  // the signal list consumed (ACT_CurSignal* take it as their list id)
constexpr i64 kSignalTypeSound = 1;     // ACT_CurSignalTypeGet: 0 an id, 1 a sound (exe 0x7F9CD0)

// A crossed signal's flags (ACT_CurSignalFlagsGet, exe 0x7F88F0: 1 in, 2 out, 4 cut), and the masks the DLL tests
// (`& 5`, `& 6`, `& 1` in 0x1024D780)
constexpr u32 kSignalIn = 1;
constexpr u32 kSignalOut = 2;
constexpr u32 kSignalCut = 4;
constexpr u32 kSignalPlayOneShotMask = kSignalIn | kSignalCut;  // a one-shot sound starts on these
constexpr u32 kSignalStopMask = kSignalOut | kSignalCut;        // a stop-on-out sound stops on these
}  // namespace

SND_DistancePlayer::SND_DistancePlayer(const reflx::View&) {}

void SND_DistancePlayer::update(f32) {
    // 0x10250DC0: the first active player's actor (0x102DB610) object's position, the origin
    // (DAT_1039A3B0) without one; the distance to this object's position as a float (SQRTPS)
    Gear::Vec3 player{};
    PlayerManager* playerManager = PlayerManager::instance();

    for (u32 slot = 0; playerManager && slot < kPlayerSlots; ++slot) {
        const Player* gamePlayer = playerManager->player(slot);

        if (gamePlayer && gamePlayer->state == kPlayerStateSelectable && gamePlayer->actor) {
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
i32 computeStartStop(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_ComputeStartStop (0x10250D10 -> 0x10250D40) {m_Start} (class 0x2E0E9CE0, one integer): the SCR
    // stock's word 0, else the trigger's struct (0x10250C90); 0 without parameters; always 0 otherwise
    i32 start = 0;

    if (const auto stock = methodStock(params); !stock.empty()) {
        start = i32(stockWord(stock, 0));
    } else {
        const reflx::View* view = methodParams(params);
        if (!view) return 0;

        start = view->i32Field("m_Start").value_or(view->boolField("m_Start").value_or(false) ? 1 : 0);
    }

    if (auto* player = dynamic_cast<SND_DistancePlayer*>(instance)) player->startStop(start);

    return 0;
}

reflx::Method g_methods[] = {
    {"Exec_ComputeStartStop", 0, 0, &computeStartStop},  // 0x10250D10
};
}  // namespace

void SND_DistancePlayer::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

bool soundListPlaying(const SoundInstanceList& list) {
    bool playing = false;

    for (i32 id : list.instances) playing |= g_AIFunctionTable->SND_InstanceIsPlaying(id) != 0;

    return playing;
}

void soundListStop(SoundInstanceList& list) {
    for (i32 id : list.instances) {
        if (list.item != -1 && g_AIFunctionTable->SND_InstanceIsPlaying(id) != 0)
            g_AIFunctionTable->SND_InstanceStop(id);
    }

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
    if (follow && instance) g_slib_ai->instanceOwnerSet(instance, follow, 1, 1, kFollowModeAll);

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

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    for (i64 id = 0; id < aiTable.OBJ_MdfCountGetByType(object, kSoundKit); id++) {
        if (MDF* kit = aiTable.OBJ_MDFGetByID(object, kSoundKit, id)) kits_.push_back(kit);
    }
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
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    if (kitRank < 0 || size_t(kitRank) >= kits_.size()) return -1;

    MDF* kit = kits_[size_t(kitRank)];
    if (!kit) return -1;

    if (switchVariable >= 0 && switchValue >= 0) g_slib_ai->switchSet(kit, switchVariable, switchValue);

    OBJ* follow = owner ? owner : aiTable.MDF_OwnerGet(kit);

    // (the debug display of the item and the switch, STR_DisplayViewport_W, when a debug flag is set)
    if (list.untracked()) return i32(aiTable.SND_Play(kit, item, follow, flags));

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
        kit_ = g_AIFunctionTable->OBJ_MDFGet(object, kActionKitComponent, 0);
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

    const auto& aiTable = *g_AIFunctionTable;
    const i64 count = aiTable.ACT_CurNumSignalsGet(kit_, kSoundSignalList);

    for (i64 signalIndex = 0; signalIndex < count; ++signalIndex) {
        if (aiTable.ACT_CurSignalTypeGet(kit_, kSoundSignalList, signalIndex) != kSignalTypeSound) continue;

        const i32 item = i32(aiTable.ACT_CurSignalSoundIdGet(kit_, kSoundSignalList, signalIndex));
        const u32 flags = u32(aiTable.ACT_CurSignalFlagsGet(kit_, kSoundSignalList, signalIndex));

        // The signal's sound played into `list`, then the instance following the object on the signal's channel
        auto playSignalSound = [&](SoundInstanceList& list) {
            const i32 rank = i32(aiTable.ACT_CurSignalSoundModifierRankGet(kit_, kSoundSignalList, signalIndex));
            const u32 bank = u32(aiTable.ACT_CurSignalSoundBankGet(kit_, kSoundSignalList, signalIndex));
            const i32 instance = sounds_.play(list, item, object, rank, false, kPlayFlagsAll, -1, -1, bank);
            const i32 channel = i32(aiTable.ACT_CurSignalSoundChannelGet(kit_, kSoundSignalList, signalIndex));

            if (instance > 0 && channel != kFollowModeAll) g_slib_ai->instanceOwnerSet(instance, object, 1, 1, channel);
        };

        if (!aiTable.ACT_CurSignalSoundIsStopOnOut(kit_, kSoundSignalList, signalIndex)) {
            if (flags & kSignalPlayOneShotMask) playSignalSound(oneShot_);
            continue;
        }

        const auto found =
            std::find_if(active_.begin(), active_.end(), [item](const auto& list) { return list.item == item; });

        if (flags & kSignalStopMask) {
            if (found != active_.end()) {
                soundListStop(*found);
                active_.erase(found);
            }
        } else if ((flags & kSignalIn) && found == active_.end()) {
            // A list of one slot, 0, and item 0, as the DLL builds it (0x1024D780: FUN_1000eea0 (0, 1, ...))
            active_.push_back({{0}, 0});
            playSignalSound(active_.back());
        }
    }
}

}  // namespace

void soundActionRegister() { registerClass<SoundAction>(); }

void SoundAreaForManager::init() {
    // 0x102A5F50
    MDF* field = g_AIFunctionTable->OBJ_MDFGet(object, kSoundField, 0);

    // [I] The DLL calls the manager without a test; a session without Mng_Sound.obj skips it
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->sound())
        aiManager->sound()->fieldAdd(field, object);

    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);  // 0x1000B280
}

void SoundAreaForManager::beforeDestroy(ai::Model* model) {
    // 0x102A5F00: with the manager and its sound (AI manager +0x40), the object's sound field (class 0x17) out of the
    // manager's list (0x102A50B0), then the AI modifier's world callbacks (engine interface vt+0x58)
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->sound()) {
        MDF* field = g_AIFunctionTable->OBJ_MDFGet(model->object, kSoundField, 0);
        aiManager->sound()->fieldRemove(field);
    }

    g_ai_EngineInterface->worldCallbacksRemove(model->modifier);
}

void SoundBankObject::init() {
    // 0x102BDD50: through the game's managers (DAT_1038D7B4 +0x8C, the characters manager; [I]
    // found as the one in the world), 0x102BD710 sets its +0xF4
    // Multiple banks coexist in co-op. Only the local survivor's belongs on the player puppets.
    if (OBJ* own = CoopLink::localVoiceBank(); own && object && own->saveKeyGet() != object->saveKeyGet()) return;
    if (CharactersCyclingManager* charactersManager = CharactersCyclingManager::instance()) {
        charactersManager->setSoundBankObject(this);
        if (CoopLink::active() && object)
            Gear::trace(Gear::Channel::Coop, "coop local voice bank=%08X\n", object->saveKeyGet());
    }
}

}  // namespace Rabbids
