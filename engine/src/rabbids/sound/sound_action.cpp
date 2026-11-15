#include <algorithm>

#include "rabbids/class_registration.h"
#include "rabbids/sound/sound_kit_player.h"

namespace rabbids {

namespace {

// 0x1024E090, hash 0x758B5AB8: plays sound signals from a colocated action kit.
// The NPC's gamecode and its action-sound instance are separate modifiers.
class SoundAction final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SoundAction";
    explicit SoundAction(const reflx::View&) {}
    void zd_Init() override {
        // 0x1024DCE0
        kit_ = g_AIFunctionTable->OBJ_MDFGet(object, 0xF, 0);
        sounds_.init(object);
        stop();
    }
    void zd_Start() override {
        // 0x1024DD90, stop on apply-off and destruction.
        auto& engine = *g_ai_EngineInterface;
        engine.zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, stopCallback);
        engine.zd_CallbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, stopCallback);
    }
    void zd_Update(f32) override;

private:
    static void stopCallback(ai::Model* model) { static_cast<SoundAction*>(model)->stop(); }
    void stop() {
        for (auto& list : active_) soundListStop(list);
        active_.clear();
    }
    zd_MDF* kit_ = nullptr;
    zd_SoundKitPlayer sounds_;
    zd_SoundInstanceList oneShot_{{-1}, -1};
    std::vector<zd_SoundInstanceList> active_;
};

void SoundAction::zd_Update(f32) {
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
        auto play = [&](zd_SoundInstanceList& list) {
            const i32 rank = i32(ai.ACT_CurSignalSoundModifierRankGet(kit_, kSounds, i));
            const u32 bank = u32(ai.ACT_CurSignalSoundBankGet(kit_, kSounds, i));
            const i32 instance = sounds_.play(list, item, object, rank, false, 0xFFFFFFFFu, -1, -1, bank);
            const i32 channel = i32(ai.ACT_CurSignalSoundChannelGet(kit_, kSounds, i));
            if (instance > 0 && channel != 0xFF)
                g_slib_ai->zd_InstanceOwnerSet(instance, object, 1, 1, channel);
        };
        if (!ai.ACT_CurSignalSoundIsStopOnOut(kit_, kSounds, i)) {
            if (flags & 5) play(oneShot_);
            continue;
        }
        const auto found = std::find_if(active_.begin(), active_.end(), [item](const auto& list) {
            return list.item == item;
        });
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

void zd_SoundActionRegister() {
    registerClass<SoundAction>();
}

}  // namespace rabbids
