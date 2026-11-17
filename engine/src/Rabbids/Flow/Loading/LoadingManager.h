#pragma once

#include <vector>

#include "Gear/Types.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Reflection/Reflection.h"

// LoadingManager (header): the gamecode's side of the streaming. It keeps which level state (.wog) the game
// wants loaded, which one the exe's loader holds and which one is in the world, and walks the loader through
// them (request, hand over, allow the commit, take the result); the kits of the session ride along with every
// request. DynLoading and SynchroLoading (LoadingKinds.h) and the game flow ask it; the universe updates it.
// Not folded from other files: the class has always been one file. Spec: docs/gameplay/flow/streaming.md.
//
// rabbids::LoadingManager (the universe's +0x58, `LM`; its reflection the universe's
// m_LoadingManager: m_RebirthWogByMission, m_RebirthMapId, m_OutgameWog; constructor 0x101B1C70):
// what the gamecode asks the exe's loader (loading::Interface, Abi/Loading.h) for, one state at a
// time: a state wanted (+0x1C) with its mode (+0x2C), the one handed to the loader (+0x20, its mode
// +0x30), the one loaded (+0x24, its mode +0x34), whether the wanted one is to be loaded or only
// preloaded (+0x28) and whether the commit is followed by WOR_Reinit (+0x29), the session's kits
// (+0x38) and their two flags (+0x48: to load with the next request, +0x49: in the loader's load).
// docs/gameplay/flow/streaming.md; keys are the level states' (.wog), 0 none.
namespace Rabbids {

class LoadingManager {
public:
    explicit LoadingManager(const reflx::View& values);

    // 0x101B1E50: the loader's current state (loading::Interface vt+0x20(0)) taken as wanted and
    // loaded, with mode 3 (+0x1C, +0x24, +0x2C = +0x30 = 3)
    void loadedTake();

    // 0x101B23C0: `state` wanted to be preloaded with `mode` (loaded already: only 0x101B1E90; else,
    // unless it's the one wanted with its load asked, or the loaded one, the wanted one given up
    // (0x101B1E90) and this one wanted, +0x28 cleared, 0x101B2100(1))
    void preload(u32 state, i32 mode);

    // 0x101B2310: `state` wanted to be loaded with `mode`; `keep`: no WOR_Reinit after its commit
    // (+0x29 = !keep). Loaded already: 0x101B1E90, and without `keep` WOR_Reinit
    void request(u32 state, i32 mode, bool keep);

    // 0x101B24D0: `state` is the loaded one
    bool isLoaded(u32 state) const;

    // 0x101B2540: `state` is the wanted one, preloaded only (+0x28 clear), not the loaded one, and the
    // loader holds it loaded (status 2) or committed (4)
    bool isPreloaded(u32 state) const;

    // 0x101B25C0: `state` is wanted, preloaded only, not the loaded one
    bool isWantedPreload(u32 state) const;

    // 0x101B2500: `state` is wanted to be loaded, not the loaded one
    bool isWantedLoad(u32 state) const;

    // 0x101B1E30: no kits waiting (+0x48) or loading (+0x49)
    bool idle() const { return !kitsPending_ && !kitsLoading_; }

    // 0x101B24A0: the session's kits for the next request (+0x38, 0x101B1D40), +0x48 set (and +0x49
    // cleared: the u16 write)
    void kitsSet(const std::vector<u32>& kits);

    // 0x101B24C0 (the universe's update): 0x101B2100(1)
    void update() { step(true); }

    // m_RebirthWogByMission, m_OutgameWog
    const KeyByMission& rebirthWogByMission() const { return rebirthWogByMission_; }
    i32 rebirthMapId() const { return rebirthMapId_; }  // 0x101B22C0, LM+4
    u32 outgameWog() const { return outgameWog_; }
    u32 loaded() const { return loaded_; }  // +0x24
    i32 loadedMode() const { return loadedMode_; }  // +0x34 (the universe's +0x8C)
    u32 wanted() const { return wanted_; }  // +0x1C

    // +0x29: the wanted state's commit followed by WOR_Reinit (a whole-session load: the request without
    // `keep`), which rabbids::DynLoading waits out (the universe's +0x81)
    bool reinitAfter() const { return reinit_; }

    // 0x101B1FD0: the loader has a load (+0x20 or its status) and it's committing (3) or committed (4):
    // a door's streaming gate waits (0x10153CD0)
    bool committing() const;

private:
    // 0x101B2100: the wanted state handed to the loader when it's free, the commit allowed, the
    // loaded state taken at the loader's commit. `hold`: stop after the first thing done (the original's
    // flag: request() passes its `keep`, the update passes true); also the cancel's `force` (cancel(hold))
    void step(bool hold);

    // 0x101B1E90: the wanted state given up when it's `state` and not the loaded one (the loader's
    // load cancelled when it's that one and not yet committing): the loaded one wanted again
    void giveUp(u32 state);

    // 0x101B1F90: the loader's load cancelled (vt+0x14(!force)), none handed (+0x20, +0x30), the kits
    // pending again if they were loading
    void cancel(bool force);

    // 0x101B2040: the loader asked for the state and the kits (vt+0x10), +0x20 = the state, +0x30
    // the mode, the kits loading (+0x49 = +0x48, +0x48 = 0)
    void hand(u32 state, i32 mode);

    u32 wanted_ = 0;       // +0x1C
    u32 handed_ = 0;       // +0x20
    u32 loaded_ = 0;       // +0x24
    bool load_ = false;    // +0x28: the wanted state's load asked for (else its preload)
    bool reinit_ = false;  // +0x29: WOR_Reinit after the commit
    i32 wantedMode_ = 0;   // +0x2C
    i32 handedMode_ = 0;   // +0x30
    i32 loadedMode_ = 0;   // +0x34
    std::vector<u32> kits_;     // +0x38
    bool kitsPending_ = false;  // +0x48
    bool kitsLoading_ = false;  // +0x49
    KeyByMission rebirthWogByMission_;
    i32 rebirthMapId_ = 0;
    u32 outgameWog_ = 0;
};

}  // namespace Rabbids
