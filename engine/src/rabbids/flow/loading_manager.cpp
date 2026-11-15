#include "rabbids/flow/loading_manager.h"

#include "rabbids/flow/flow_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/managers/weather_manager.h"

namespace rabbids {

namespace {
loading::zd_Status status() { return g_loading_Interface ? g_loading_Interface->zd_StatusGet() : loading::kIdle; }
}  // namespace

LoadingManager::LoadingManager(const reflx::View& values) {
    // 0x101B1C70 (the fields), the universe's m_LoadingManager
    rebirthWogByMission_ = KeyByMission(values.structField("m_RebirthWogByMission"));
    rebirthMapId_ = zd_EnumValue(values, "m_RebirthMapId");
    outgameWog_ = values.keyField("m_OutgameWog").value_or(0);
}

void LoadingManager::loadedTake() {
    // 0x101B1E50
    const u32 s = g_loading_Interface ? g_loading_Interface->zd_StateGet(0) : 0;
    wanted_ = s;
    wantedMode_ = 3;
    loaded_ = s;
    handedMode_ = wantedMode_;
}

void LoadingManager::giveUp(u32 state) {
    // 0x101B1E90
    if (wanted_ == 0 || wanted_ != state || (loaded_ != 0 && loaded_ == wanted_)) return;
    if (handed_ != 0 && handed_ == state) {
        const loading::zd_Status s = status();
        if (s != loading::kCommitting && s != loading::kCommitted) {
            if (g_loading_Interface) g_loading_Interface->zd_Cancel(false);  // vt+0x14(0)
            handed_ = 0;
            kitsPending_ = kitsPending_ || kitsLoading_;
            handedMode_ = 0;
            kitsLoading_ = false;
        }
    }

    wanted_ = loaded_;
    wantedMode_ = loadedMode_;
}

void LoadingManager::preload(u32 state, i32 mode) {
    // 0x101B23C0
    if (loaded_ != 0 && loaded_ == state) {
        giveUp(wanted_);
        return;
    }

    const bool loadedIsWanted = loaded_ != 0 && loaded_ == wanted_;
    const bool a = wanted_ != state || !load_ || loadedIsWanted;
    const bool b = wanted_ == 0 || wanted_ != state || load_ || loadedIsWanted;

    if (wanted_ == 0 || (a && b)) {
        giveUp(wanted_);
        wanted_ = state;
        wantedMode_ = mode;
        load_ = false;
        reinit_ = false;  // (the u16 write over +0x28 and +0x29)
        step(true);
    }
}

void LoadingManager::request(u32 state, i32 mode, bool keep) {
    // 0x101B2310
    if (loaded_ == 0 || loaded_ != state) {
        const bool loadedIsWanted = loaded_ != 0 && loaded_ == wanted_;
        const bool a = wanted_ != state || !load_ || loadedIsWanted;
        const bool b = wanted_ == 0 || wanted_ != state || load_ || loadedIsWanted;

        if (wanted_ == 0 || (a && b)) giveUp(wanted_);
        wanted_ = state;
        wantedMode_ = mode;
        load_ = true;
        reinit_ = !keep;
        step(keep);

        return;
    }

    giveUp(wanted_);
    if (!keep) g_AIFunctionTable->WOR_Reinit();
}

bool LoadingManager::isLoaded(u32 state) const { return loaded_ != 0 && loaded_ == state; }

bool LoadingManager::isPreloaded(u32 state) const {
    // 0x101B2540
    if (wanted_ == 0 || load_ || (loaded_ != 0 && loaded_ == wanted_)) return false;
    if (handed_ == 0 || handed_ != state) return false;
    const loading::zd_Status s = status();

    return s == loading::kLoaded || s == loading::kCommitted;
}

bool LoadingManager::isWantedPreload(u32 state) const {
    // 0x101B25C0
    return wanted_ != 0 && wanted_ == state && !load_ && (loaded_ == 0 || loaded_ != wanted_);
}

bool LoadingManager::isWantedLoad(u32 state) const {
    // 0x101B2500
    return wanted_ != 0 && wanted_ == state && load_ && (loaded_ == 0 || loaded_ != wanted_);
}

void LoadingManager::kitsSet(const std::vector<u32>& kits) {
    // 0x101B24A0
    kits_ = kits;
    kitsPending_ = true;
    kitsLoading_ = false;
}

bool LoadingManager::committing() const {
    // 0x101B1FD0
    const loading::zd_Status s = status();
    if (handed_ == 0 && s == loading::kIdle) return false;
    return s == loading::kCommitting || s == loading::kCommitted;
}

void LoadingManager::cancel(bool force) {
    // 0x101B1F90
    if (g_loading_Interface) g_loading_Interface->zd_Cancel(!force);
    handed_ = 0;
    kitsPending_ = kitsPending_ || kitsLoading_;
    handedMode_ = 0;
    kitsLoading_ = false;
}

void LoadingManager::hand(u32 state, i32 mode) {
    // 0x101B2040: the state first, then the kits
    std::vector<u32> keys;
    keys.push_back(state);
    keys.insert(keys.end(), kits_.begin(), kits_.end());
    if (g_loading_Interface) g_loading_Interface->zd_Request(keys.data(), u32(keys.size()));
    handed_ = state;
    handedMode_ = mode;
    kitsLoading_ = kitsPending_;
    kitsPending_ = false;
}

void LoadingManager::step(bool hold) {
    // 0x101B2100
    if (wanted_ == 0) return;
    bool wantedLoaded = loaded_ != 0 && loaded_ == wanted_;
    const bool kitsIdle = !kitsPending_ && !kitsLoading_;
    const bool toLoad = !wantedLoaded || !kitsIdle;

    if (handed_ == 0 && status() == loading::kIdle && !toLoad) return;

    // Another state handed and not committing yet: cancelled
    if ((handed_ != 0 || status() != loading::kIdle) && !committing() && (handed_ == 0 || handed_ != wanted_) &&
        handed_ != 0) {
        cancel(hold);
        if (hold) return;
    }

    if (handed_ == 0) {
        if (status() == loading::kIdle && toLoad) {
            hand(wanted_, wantedMode_);
            if (hold) return;
        }

        if (handed_ == 0) return;
    }

    const bool wasLoaded = wantedLoaded;
    const bool commit = wantedLoaded || load_;
    if (status() == loading::kLoaded && commit) {
        if (g_loading_Interface) g_loading_Interface->zd_CommitAllow();  // vt+0xC
        if (hold) return;
    }

    if (handed_ != 0 && status() == loading::kCommitted) {
        if (loaded_ != handed_) zd_FlowLogAdd({zd_FlowEvent::kLoading, 2, 0, i32(handed_)});  // (the tools' log)
        loaded_ = handed_;
        loadedMode_ = handedMode_;
        handed_ = 0;
        handedMode_ = 0;
        kitsLoading_ = false;
        if (!wasLoaded) {
            if (reinit_) {
                g_AIFunctionTable->WOR_Reinit();
                return;
            }

            // 0x10284D70: the weather's lists rebuilt over the new area and its state applied again
            // (0x102B8750), the enemy manager's zones (list 7, 0x10292A50); [I] the message manager's
            // (the AI manager's +0x94, 0x102BFD80) isn't mirrored (T191)
            if (WeatherManager* weather = WeatherManager::instance()) weather->zd_AreaLoaded();
            if (EnemyManager* enemies = EnemyManager::instance()) enemies->zonesRebuild();
        }
    }
}

}  // namespace rabbids
