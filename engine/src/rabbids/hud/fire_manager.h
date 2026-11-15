#pragma once

#include <string>

#include "abi/ai_model.h"
#include "abi/fire.h"
#include "rabbids/reflx/reflection.h"

// rabbids::FireManager (hash 0x2AD92AA1, size 0x58, registration 0x102F3760, constructor
// 0x102F31B0, vtable 0x10350338; the AI of FireGlobalMng.obj in the kit world _kit_fixe): the
// listener of the movies' fscommand2 (its +0x30, vtable 0x103503B8), which it registers with
// FIRe's interface when it's made, and what those commands left for the gamecode to poll
// (0x102F33F0): the notebook's page and flip, and one-shot flags (ClearCross, which the HUD's
// update reads; docs/formats/fire.md 7.1). Its constructor makes it the global DAT_10397118.
namespace rabbids {

class FireManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::FireManager";

    // 0x102F31B0: the listener registered (vt+0xA0) when there's an interface; the commands'
    // fields cleared. (Its reflected fields aren't read: nothing here uses them.)
    explicit FireManager(const reflx::View& values);

    // 0x102F33B0 -> 0x102F3300: the listener out of the interface (0x102F3370: vt+0xA4)
    ~FireManager() override;

    // DAT_10397118 (the constructor's)
    static FireManager* instance();

    // 0x102F33F0: what a command left: "NotebookPage" and "NotebookIsFlipping" their last values
    // (+0x40, +0x44); "AutoflipBegin", "FlipProceeded", "CreditsFinished" and "ClearCross"
    // whether they came since the last call (+0x48, +0x4C, +0x50, +0x54, cleared as they're
    // read); −1 for another name
    i32 commandGet(const std::string& name);

private:
    // The listener (+0x30; its +0x34 the slot, +0x38 the interface), whose vt+4 (0x102F3580)
    // keeps the commands in the manager's fields by the first argument (its +0x10...+0x24 are the
    // manager's +0x40...+0x54)
    struct Listener final : FIRe::zd_Listener {
        explicit Listener(FireManager& m) : manager(m) {}
        void zd_FsCommand(u16 player, u16 count, const char* const* args) override;
        FireManager& manager;
        FIRe::FIRe_Interface* iface = nullptr;  // +8
    };

    Listener listener_{*this};
    i32 notebookPage_ = 0;        // +0x40
    i32 notebookIsFlipping_ = 0;  // +0x44
    i32 autoflipBegin_ = 0;       // +0x48
    i32 flipProceeded_ = 0;       // +0x4C
    i32 creditsFinished_ = 0;     // +0x50
    i32 clearCross_ = 0;          // +0x54
};

}  // namespace rabbids
