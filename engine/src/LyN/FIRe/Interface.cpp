#include "FIRe/Interface.h"

#include <cstdio>
#include <cctype>
#include <cstring>

#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/Manager.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/DisplayList/TextField.h"

// Interface (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Interface.cpp                     (no class of its own)
//   Fscommand2.cpp                    (no class of its own)

namespace LyN::FIRe {

namespace {
constexpr u32 kFlag80 = 0x80, kActive = 0x10, kDrawn = 0x100;  // the players' +0x18
constexpr u32 kMovieFlag2 = 2, kMovieRuns = 4;                    // the movies' word (+0x30 -> +8)
}  // namespace

Interface::Interface(Manager& manager) : manager_(manager) {
    manager_.setFsCommandSink([this](u16 player, const std::vector<std::string>& args) { fsCommand(player, args); });
}

Interface::~Interface() { manager_.setFsCommandSink({}); }

// 0x6E5540 -> 0x6E5580: the player by index (the manager's +0x224, count +0x228), its movie's
// event call (0xAB2A80 -> 0xAD27A0 -> ExtendedEvents' dispatch, 0xB0FA70), true when its status
// isn't negative. [I] A movie without a listener of the event takes it too (the status isn't
// traced past 0xAB2A80); one already running a script refuses it (0xAD27A0) isn't mirrored.
bool Interface::eventCall(u32 player, const char* name, u16 count, const char* const* args) {
    Manager::PlayerSlot* p = manager_.player(player);
    std::vector<std::string> strings;
    for (u16 i = 0; i < count; i++) strings.emplace_back(args && args[i] ? args[i] : "");
    const bool sent = p && p->player;
    if (sent) p->player->event(name ? name : "", strings);
    if (eventLog_) eventLog_(player, name ? name : "", strings, sent);

    return sent;
}

// 0x6E52D0 / 0x6E4450 / 0x6E57B0 -> 0x63E710(set, clear) on the player's +0x18
void Interface::playerFlag80Set(u32 player, bool on) {
    if (Manager::PlayerSlot* p = manager_.player(player)) p->flags = on ? p->flags | kFlag80 : p->flags & ~kFlag80;
}

void Interface::playerActiveSet(u32 player, bool on) {
    if (Manager::PlayerSlot* p = manager_.player(player)) p->flags = on ? p->flags | kActive : p->flags & ~kActive;
}

bool Interface::playerActiveGet(u32 player) {
    const Manager::PlayerSlot* p = manager_.player(player);
    return p && (p->flags & kActive);
}

void Interface::playerDrawnSet(u32 player, bool on) {
    if (Manager::PlayerSlot* p = manager_.player(player)) p->flags = on ? p->flags | kDrawn : p->flags & ~kDrawn;
}

bool Interface::playerDrawnGet(u32 player) {
    const Manager::PlayerSlot* p = manager_.player(player);
    return p && (p->flags & kDrawn);
}

// 0x6E44C0 / 0x6E4AE0 / 0x6E5700: the word of the player's movie (shared by the players of one
// movie: HUD.feu's 3 and 4)
void Interface::movieRunSet(u32 player, bool on) {
    Manager::PlayerSlot* p = manager_.player(player);
    if (Manager::MovieSlot* m = p ? manager_.movieOf(*p) : nullptr)
        m->flags = on ? m->flags | kMovieRuns : m->flags & ~kMovieRuns;
}

bool Interface::movieRunGet(u32 player) {
    Manager::PlayerSlot* p = manager_.player(player);
    const Manager::MovieSlot* m = p ? manager_.movieOf(*p) : nullptr;
    return m && (m->flags & kMovieRuns);
}

void Interface::movieFlag2Set(u32 player, bool on) {
    Manager::PlayerSlot* p = manager_.player(player);
    if (Manager::MovieSlot* m = p ? manager_.movieOf(*p) : nullptr)
        m->flags = on ? m->flags | kMovieFlag2 : m->flags & ~kMovieFlag2;
}

// 0x6E4C00: the player's +0x28
bool Interface::playerMovieLoaded(u32 player) {
    const Manager::PlayerSlot* p = manager_.player(player);
    return p && p->player;
}

void Interface::playerDisplaySet(u32 player, i16 display) {
    if (Manager::PlayerSlot* p = manager_.player(player)) p->display = display;  // 0x629770
}

i32 Interface::movieElementCreate(u32 player, const char* name) {
    Manager::PlayerSlot* p = manager_.player(player);
    return p ? manager_.elementCreate(*p, name ? name : "") : -1;  // 0x6E45E0
}

namespace {

// 0x6E48A0 then the element's checks (0xAB46F0...: its entry's object and its movie alive): the
// object and its player's runtime, or none
struct Target {
    DisplayObject* object = nullptr;
    ActionScript::Runtime* rt = nullptr;
};

Target target(Manager& manager, u32 player, i32 element) {
    Manager::PlayerSlot* p = manager.player(player);
    if (!p) return {};
    DisplayObject* o = manager.elementObject(*p, element);
    ActionScript::Runtime* rt = p->player ? p->player->runtime() : nullptr;
    if (!o || !rt) return {};

    return {o, rt};
}

// FIRe's native property setter (0xAC0CC0 -> 0xAD49E0 -> 0xAFDAE0). [I] The scripts' display
// property setter stands in for it (FIRe/ActionScript/StageObject.h): the units are the same (_x in
// pixels, _xscale in percent, _alpha 0-100, _rotation in degrees), its own clamps and caches
// aren't traced (docs/deviations.md T30 (10)).
bool set(const Target& t, const char* property, ActionScript::Value value) {
    return ActionScript::setDisplayProperty(*t.rt, *t.object, property, value);
}

// The tools' log: a value as text
std::string num(f32 v) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", f64(v));
    return b;
}

}  // namespace

bool Interface::logged(u32 player, i32 element, const char* property, const std::string& value, bool taken) {
    if (elementLog_) {
        Manager::PlayerSlot* p = manager_.player(player);
        std::string name = "#" + std::to_string(element);
        if (p && element >= 0 && size_t(element) < p->elements.size()) name = p->elements[size_t(element)].name;
        elementLog_(player, name, property, value, taken);
    }

    return taken;
}

bool Interface::movieElementRemove(u32 player, i32 element) {
    // 0x6E4650 -> 0x628C00: the element destroyed (its vt[0], 0x70D190 -> 0x70D150), which first hides
    // its object (0xAB4E80 with 0: property 7, _visible, as SetVisible, when its entry holds one of a
    // live movie) and then releases its entry (0xAB3B70); its slot freed. A clip whose element goes
    // stays in the movie, hidden (the minimap's icons past those needed: known-bugs #181)
    Manager::PlayerSlot* p = manager_.player(player);
    if (!p || element < 0 || size_t(element) >= p->elements.size() || !p->elements[size_t(element)].used) return false;
    const Target t = target(manager_, player, element);
    if (t.object) logged(player, element, "visible", "0", set(t, "_visible", ActionScript::Value(0.0)));

    return manager_.elementRemove(*p, element);
}

namespace {

bool posXY(const Target& t, f32 x, f32 y) {
    if (!t.object) return false;
    return set(t, "_x", ActionScript::Value(f64(x))) && set(t, "_y", ActionScript::Value(f64(y)));
}

}  // namespace

// 0x6E4F10 -> 0x70DCE0 -> 0xAB46F0: property 0x1A, both coordinates
bool Interface::movieElementSetPosXY(u32 player, i32 element, f32 x, f32 y) {
    return logged(player, element, "x,y", num(x) + "," + num(y), posXY(target(manager_, player, element), x, y));
}

// 0x6E4FD0 -> 0x70DD50 -> 0xAB49B0: property 0x1B, both scales x 100
bool Interface::movieElementSetScale(u32 player, i32 element, f32 x, f32 y) {
    const Target t = target(manager_, player, element);
    const bool ok = t.object && set(t, "_xscale", ActionScript::Value(f64(x) * 100.0)) &&
                    set(t, "_yscale", ActionScript::Value(f64(y) * 100.0));

    return logged(player, element, "scale", num(x) + "," + num(y), ok);
}

// 0x6E5030 -> 0x70DD90 -> 0xAB4B90: property 0x1C, the width and the height
bool Interface::movieElementSetSize(u32 player, i32 element, f32 width, f32 height) {
    const Target t = target(manager_, player, element);
    const bool ok = t.object && set(t, "_width", ActionScript::Value(f64(width))) &&
                    set(t, "_height", ActionScript::Value(f64(height)));
    return logged(player, element, "size", num(width) + "," + num(height), ok);
}

// 0x6E4F70: radians x 57.295776 -> 0x70DD20 -> 0xAB4910: property 10
bool Interface::movieElementSetRotation(u32 player, i32 element, f32 radians) {
    const Target t = target(manager_, player, element);
    const bool ok = t.object && set(t, "_rotation", ActionScript::Value(f64(radians * 57.295776f)));
    return logged(player, element, "rotation", num(radians), ok);
}

// 0x6E5230 -> 0x70DE00 -> 0xAB4E80: property 7
bool Interface::movieElementSetVisible(u32 player, i32 element, bool visible) {
    const Target t = target(manager_, player, element);
    const bool ok = t.object && set(t, "_visible", ActionScript::Value(visible ? 1.0 : 0.0));
    return logged(player, element, "visible", visible ? "1" : "0", ok);
}

// 0x6E4EB0 -> 0x70DCB0 -> 0xAB4200: refused (0xFFFFFFF4) outside 0..1, else property 6 x 100
bool Interface::movieElementSetAlpha(u32 player, i32 element, f32 alpha) {
    const Target t = target(manager_, player, element);
    const f64 a = f64(alpha);
    const bool ok = t.object && a <= 1.0 && a >= 0.0 && set(t, "_alpha", ActionScript::Value(a * 100.0));

    return logged(player, element, "alpha", num(alpha), ok);
}

// 0x6E51E0 -> 0x70DDD0 -> 0xAB4C30 -> 0xAC0D90 -> 0xAD4E50 [V]: refused (status 2, then -1 or, for a
// null text, -12) without a text, an element or a field's host; a clip or any element that isn't a text
// field is status 1 (-15); else the text goes through the field's own text setter (0xB1B770) with the
// field's HTML flag (+0x314 bit 9) as its mode, so an HTML field parses it as HTML and a plain one
// takes it as it is (TextField::setHtmlText is both), then the field is laid out again
bool Interface::movieElementSetText(u32 player, i32 element, const char* text) {
    const Target t = target(manager_, player, element);
    const bool ok = text && t.object && t.object->kind() == DisplayObject::Kind::TextField;
    if (ok) static_cast<TextField*>(t.object)->setHtmlText(text);
    return logged(player, element, "text", text ? text : "", ok);
}

namespace {
// 0xAD4280: a frame from 1 to the clip's count (else refused): stopped (0xAE0530), to frame − 1
// (0xAEC650), playing again when asked (0xAEAFD0). [I] Its frame's scripts run before the call
// returns (as the event call's handlers' do); FIRe's refusal while a script runs (its +0xD44
// count) isn't mirrored.
bool gotoFrame(const Target& t, i32 frame, bool play) {
    if (!t.object || t.object->kind() != DisplayObject::Kind::MovieClip) return false;
    MovieClip& clip = *static_cast<MovieClip*>(t.object);
    if (frame <= 0 || u32(frame) > clip.frameCount()) return false;
    clip.stop();
    clip.gotoFrame(u32(frame - 1));
    if (play) clip.play();
    t.rt->queue().run(*t.rt);

    return true;
}
}  // namespace

bool Interface::movieElementGotoFrame(u32 player, i32 element, i32 frame, bool play) {
    // 0x6E4DD0 -> 0x70D3C0 -> 0xAB4030
    const bool ok = gotoFrame(target(manager_, player, element), frame, play);
    return logged(player, element, "frame", std::to_string(frame) + (play ? " play" : ""), ok);
}

// 0x6E4E40 -> 0x70D3F0 -> 0xAB40C0 -> 0xAD4340. [I] The label's frame, then as a frame
bool Interface::movieElementGotoFrameLabel(u32 player, i32 element, const char* label, bool play) {
    const Target t = target(manager_, player, element);
    if (!t.object || t.object->kind() != DisplayObject::Kind::MovieClip) return false;
    const std::optional<u32> f = static_cast<MovieClip*>(t.object)->labelFrame(label ? label : "");
    return logged(player, element, "label", label ? label : "", f && gotoFrame(t, i32(*f + 1), play));
}

bool Interface::isMovieElementValid(u32 player, i32 element) {
    return target(manager_, player, element).object != nullptr;  // 0x6E4990 -> 0xAB41E0
}

bool Interface::isMovieElementVisible(u32 player, i32 element) {
    const Target t = target(manager_, player, element);  // 0x6E49E0 -> 0xAB3F70: property 7
    return t.object && t.object->visible();
}

namespace {
bool elementPair(const Target& t, const char* first, const char* second, f32* a, f32* b) {
    if (!t.object || !a || !b) return false;
    ActionScript::Value va, vb;
    if (!ActionScript::getDisplayProperty(*t.rt, *t.object, first, va) ||
        !ActionScript::getDisplayProperty(*t.rt, *t.object, second, vb))
        return false;
    *a = f32(t.rt->toNumber(va));
    *b = f32(t.rt->toNumber(vb));

    return true;
}
}  // namespace

bool Interface::movieElementSizeGet(u32 player, i32 element, f32* width, f32* height) {
    return elementPair(target(manager_, player, element), "_width", "_height", width, height);
}

bool Interface::movieElementScaleGet(u32 player, i32 element, f32* x, f32* y) {
    // 0x6E4D30 -> 0xAB3E30: properties 2 and 3 (_xscale, _yscale) x 0.01
    if (!elementPair(target(manager_, player, element), "_xscale", "_yscale", x, y)) return false;
    *x *= 0.01f;
    *y *= 0.01f;

    return true;
}

bool Interface::movieElementPosGet(u32 player, i32 element, f32* x, f32* y) {
    return elementPair(target(manager_, player, element), "_x", "_y", x, y);
}

// 0x6E5490: a registered listener (its +4 not −1) is refused with 2, a full table with 3; else
// the first free slot (the interface's free list, +0x28 / +0x2C [I: lowest first])
i32 Interface::listenerAdd(::FIRe::Listener* listener) {
    if (listener->slot != -1) return 2;
    for (size_t i = 0; i < listeners_.size(); i++)
        if (!listeners_[i]) {
            listeners_[i] = listener;
            listener->slot = i32(i);
            return 0;
        }

    return 3;
}

// 0x6E5890
bool Interface::listenerRemove(::FIRe::Listener* listener) {
    if (listener->slot == -1) return true;
    listeners_[size_t(listener->slot)] = nullptr;
    listener->slot = -1;
    return false;
}

// 0x6E5350: each listener in slot order (the ones with a slot) gets the player's index (its
// +0x14), the count and the arguments as strings
void Interface::fsCommand(u16 player, const std::vector<std::string>& args) {
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    for (::FIRe::Listener* l : listeners_)
        if (l && l->slot != -1) l->fsCommand(player, u16(argv.size()), argv.data());
}

namespace {

// 0xD05E28: Flash Lite's commands, as the table holds them (lower case but for getmaxvolumeLevel)
constexpr const char* kNames[58] = {
    "escape",
    "extendbacklightduration",
    "fullscreen",
    "get",
    "getactionscripttime",
    "getbatterylevel",
    "getcallerinfo",
    "getdateday",
    "getdatemonth",
    "getdateweekday",
    "getdateyear",
    "getdevice",
    "getdeviceid",
    "getframetime",
    "getfreeplayermemory",
    "getjpegdecodingtime",
    "getkeypressduration",
    "getlanguage",
    "getlocalelongdate",
    "getlocaleshortdate",
    "getlocaletime",
    "getmaxbatterylevel",
    "getmaxsignallevel",
    "getmaxvolumeLevel",
    "getmobilecarriercode",
    "getmobilenetworkcode",
    "getnetworkconnectionname",
    "getnetworkconnectstatus",
    "getnetworkgeneration",
    "getnetworkname",
    "getnetworkrequeststatus",
    "getnetworkstatus",
    "getplatform",
    "getpowersource",
    "getrenderingtime",
    "getsignallevel",
    "getsoftkeylocation",
    "gettimehours",
    "gettimeminutes",
    "gettimeseconds",
    "gettimezoneoffset",
    "gettotalplayermemory",
    "getvars",
    "getvolumelevel",
    "quit",
    "resetsoftkeys",
    "retrievefocus",
    "savefocus",
    "send",
    "set",
    "setfocusrectcolor",
    "setinputtexttype",
    "setquality",
    "setsoftkeys",
    "setvars",
    "startvibrate",
    "stopvibrate",
    "unescape",
};

}  // namespace

i32 fsCommand2Id(const std::string& name) {
    // the exe's binary search compares through a case-folding table (0xD08FA8): ASCII letters either way
    for (i32 i = 0; i < 58; i++) {
        const char* t = kNames[i];
        size_t k = 0;
        for (; k < name.size() && t[k]; k++)
            if (std::tolower(static_cast<unsigned char>(name[k])) != std::tolower(static_cast<unsigned char>(t[k])))
                break;
        if (k == name.size() && !t[k]) return i;
    }

    return kFsCommand2Unknown;
}

bool fsCommand2Fixed(i32 id, i32& answer) {
    switch (id) {
        // 0xB00FC0's cases that return -1 before anything else (no battery, signal, network or
        // volume to report), and those that fall to the end with the answer -1 unset
        case 0x05:
        case 0x15:
        case 0x16:
        case 0x17:
        case 0x1B:
        case 0x1C:
        case 0x1E:
        case 0x1F:
        case 0x21:
        case 0x23:
        case 0x24:
        case 0x2B:
        case 0x02:
        case 0x0B:
        case 0x0C:
        case 0x11:
        case 0x29:
        case 0x2C:
        case 0x2D:
        case 0x34:
            answer = -1;
            return true;
        case 0x0E:  // getfreeplayermemory
            answer = 0;
            return true;
        default:
            return false;
    }
}

}  // namespace LyN::FIRe
