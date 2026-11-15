#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "abi/fire.h"

// FIRe::FIRe_Implementation (constructor 0x6E4340, vtable 0xC9D7C8): the interface the gamecode
// gets as "FIRe::FIRe_Interface" (abi/fire.h), over the manager's players (fire/manager.h):
// events, the players' and movies' flags, the movie elements, and the eight listeners the
// movies' fscommand2 goes to (0x6E5350). docs/formats/fire.md 3.
namespace fire {

class Manager;

class Interface final : public FIRe::FIRe_Interface {
public:
    explicit Interface(Manager& manager);
    ~Interface();

    bool zd_EventCall(u32 player, const char* name, u16 count, const char* const* args) override;
    void zd_PlayerFlag80Set(u32 player, bool on) override;
    void zd_PlayerActiveSet(u32 player, bool on) override;
    bool zd_PlayerActiveGet(u32 player) override;
    void zd_PlayerDrawnSet(u32 player, bool on) override;
    bool zd_PlayerDrawnGet(u32 player) override;
    void zd_MovieRunSet(u32 player, bool on) override;
    bool zd_MovieRunGet(u32 player) override;
    bool zd_PlayerMovieLoaded(u32 player) override;
    void zd_MovieFlag2Set(u32 player, bool on) override;
    void zd_PlayerDisplaySet(u32 player, i16 display) override;
    i32 zd_MovieElementCreate(u32 player, const char* name) override;
    bool zd_MovieElementRemove(u32 player, i32 element) override;
    bool movieElementSetPosXY(u32 player, i32 element, f32 x, f32 y) override;
    bool movieElementSetScale(u32 player, i32 element, f32 x, f32 y) override;
    bool movieElementSetSize(u32 player, i32 element, f32 width, f32 height) override;
    bool movieElementSetRotation(u32 player, i32 element, f32 radians) override;
    bool movieElementSetVisible(u32 player, i32 element, bool visible) override;
    bool movieElementSetAlpha(u32 player, i32 element, f32 alpha) override;
    bool movieElementSetText(u32 player, i32 element, const char* text) override;
    bool movieElementGotoFrame(u32 player, i32 element, i32 frame, bool play) override;
    bool movieElementGotoFrameLabel(u32 player, i32 element, const char* label, bool play) override;
    bool isMovieElementValid(u32 player, i32 element) override;
    bool isMovieElementVisible(u32 player, i32 element) override;
    bool zd_MovieElementSizeGet(u32 player, i32 element, f32* width, f32* height) override;
    bool zd_MovieElementScaleGet(u32 player, i32 element, f32* x, f32* y) override;
    bool zd_MovieElementPosGet(u32 player, i32 element, f32* x, f32* y) override;
    i32 zd_ListenerAdd(FIRe::zd_Listener* listener) override;
    bool zd_ListenerRemove(FIRe::zd_Listener* listener) override;

    // Tools: every event call as it's made (ZOMBI --headless --hud), with whether the movie took it
    using EventLog =
        std::function<void(u32 player, const std::string& name, const std::vector<std::string>& args, bool sent)>;
    void setEventLog(EventLog log) { eventLog_ = std::move(log); }

    // Tools: every movie element property set as it's made (ZOMBI --headless --hud): the player, the
    // element's _fireDPSId name, the property (x/y, xscale/yscale, width/height, rotation, visible,
    // alpha, text, frame, label), its value and whether FIRe took it
    using ElementLog = std::function<void(u32 player, const std::string& element, const std::string& property,
                                          const std::string& value, bool taken)>;
    void setElementLog(ElementLog log) { elementLog_ = std::move(log); }

private:
    // 0x6E5350: the fscommand2's arguments to every listener
    void fsCommand(u16 player, const std::vector<std::string>& args);

    // The tools' log of a setter's call
    bool logged(u32 player, i32 element, const char* property, const std::string& value, bool taken);

    Manager& manager_;
    std::array<FIRe::zd_Listener*, 8> listeners_{};  // +4...+0x20
    EventLog eventLog_;
    ElementLog elementLog_;
};

}  // namespace fire
