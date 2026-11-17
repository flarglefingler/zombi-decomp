#include "Rabbids/Flow/Loading/LoadingManager.h"

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Effects/WeatherManager.h"

namespace Rabbids {

namespace {
// The mode the loader's own state is taken with (0x101B1E50): the same one a streaming request carries
constexpr i32 kLoadModeLoaderState = 3;

// The loader's slot whose state is the one in the world (loading::Interface vt+0x20(0), 0x101B1E50)
constexpr i32 kLoaderCurrentSlot = 0;

// The tools' log (--flow) entry of this file: the loading manager took a state as loaded (FlowEvent::kLoading
// with a 2, no object; the DynLoading entries are 1 asked and 0 dropped, LoadingKinds.cpp)
constexpr i32 kLogStateLoaded = 2;

// The loader's status, idle when there is no loader
loading::Status loaderStatus() { return g_loading_Interface ? g_loading_Interface->statusGet() : loading::kIdle; }
}  // namespace

LoadingManager::LoadingManager(const reflx::View& values) {
    // 0x101B1C70 (the fields), the universe's m_LoadingManager
    rebirthWogByMission_ = KeyByMission(values.structField("m_RebirthWogByMission"));
    rebirthMapId_ = enumValue(values, "m_RebirthMapId");
    outgameWog_ = values.keyField("m_OutgameWog").value_or(0);
}

void LoadingManager::loadedTake() {
    // 0x101B1E50
    const u32 loaderState = g_loading_Interface ? g_loading_Interface->stateGet(kLoaderCurrentSlot) : 0;
    wanted_ = loaderState;
    wantedMode_ = kLoadModeLoaderState;
    loaded_ = loaderState;
    handedMode_ = wantedMode_;
}

void LoadingManager::giveUp(u32 state) {
    // 0x101B1E90
    if (wanted_ == 0 || wanted_ != state || (loaded_ != 0 && loaded_ == wanted_)) return;
    if (handed_ != 0 && handed_ == state) {
        const loading::Status currentStatus = loaderStatus();
        if (currentStatus != loading::kCommitting && currentStatus != loading::kCommitted) {
            if (g_loading_Interface) g_loading_Interface->cancel(false);  // vt+0x14(0)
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

    // `state` is not the wanted one with its load asked / with only its preload asked
    const bool notWantedToLoad = wanted_ != state || !load_ || loadedIsWanted;
    const bool notWantedToPreload = wanted_ == 0 || wanted_ != state || load_ || loadedIsWanted;

    if (wanted_ == 0 || (notWantedToLoad && notWantedToPreload)) {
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

        // `state` is not the wanted one with its load asked / with only its preload asked
        const bool notWantedToLoad = wanted_ != state || !load_ || loadedIsWanted;
        const bool notWantedToPreload = wanted_ == 0 || wanted_ != state || load_ || loadedIsWanted;

        if (wanted_ == 0 || (notWantedToLoad && notWantedToPreload)) giveUp(wanted_);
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
    const loading::Status currentStatus = loaderStatus();

    return currentStatus == loading::kLoaded || currentStatus == loading::kCommitted;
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
    const loading::Status currentStatus = loaderStatus();
    if (handed_ == 0 && currentStatus == loading::kIdle) return false;
    return currentStatus == loading::kCommitting || currentStatus == loading::kCommitted;
}

void LoadingManager::cancel(bool force) {
    // 0x101B1F90
    if (g_loading_Interface) g_loading_Interface->cancel(!force);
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
    if (g_loading_Interface) g_loading_Interface->request(keys.data(), u32(keys.size()));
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

    if (handed_ == 0 && loaderStatus() == loading::kIdle && !toLoad) return;

    // Another state handed and not committing yet: cancelled
    if ((handed_ != 0 || loaderStatus() != loading::kIdle) && !committing() && (handed_ == 0 || handed_ != wanted_) &&
        handed_ != 0) {
        cancel(hold);
        if (hold) return;
    }

    if (handed_ == 0) {
        if (loaderStatus() == loading::kIdle && toLoad) {
            hand(wanted_, wantedMode_);
            if (hold) return;
        }

        if (handed_ == 0) return;
    }

    const bool wasLoaded = wantedLoaded;
    const bool commitAllowed = wantedLoaded || load_;
    if (loaderStatus() == loading::kLoaded && commitAllowed) {
        if (g_loading_Interface) g_loading_Interface->commitAllow();  // vt+0xC
        if (hold) return;
    }

    if (handed_ != 0 && loaderStatus() == loading::kCommitted) {
        if (loaded_ != handed_)
            flowLogAdd({FlowEvent::kLoading, kLogStateLoaded, 0, i32(handed_)});  // (the tools' log)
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
            if (WeatherManager* weather = WeatherManager::instance()) weather->areaLoaded();
            if (EnemyManager* enemies = EnemyManager::instance()) enemies->zonesRebuild();
        }
    }
}

}  // namespace Rabbids
