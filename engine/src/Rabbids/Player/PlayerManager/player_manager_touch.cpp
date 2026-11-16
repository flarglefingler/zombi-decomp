// rabbids::PlayerManager's touch: the controller's (+0x2C68..+0x33A8, +0x29) and its 128 zones
// (+0x254): on PC the mouse's left button through the game flow (0x1019EFF0 -> 0x10199460), turned
// into the frame's events by the controller's update (0x10197FE0), with the pointer (vt+0x90:
// 0x101991C0 -> 0x10198190, its "+" in STR's viewport 3) and the zones it's in (0x10199200).
// docs/gameplay/inventory.md 9.4.
#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Managers/ViewportManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace Rabbids {

namespace {

f32 touchLength(const Gear::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// 0x1019A060: the game manager's DRC manager's m_DRCTouch_ClickMaxDistance (+0x50)
f32 clickMaxDistance() {
    const DRCManager* drc = DRCManager::instance();
    return drc ? drc->clickMaxDistance() : 0.0f;
}

// With the game manager, its 0x10288D60 (the inputs not locked by a cinematic)
bool inputsRead() {
    const GameManager* gm = GameManager::instance();
    return !gm || gm->stickRead();
}

}  // namespace

void PlayerManager::touchMouse(f32 x, f32 y, i32 event) {
    // 0x10199460: with the players list, for a controller other than the GamePad's (+0x2C54 != 4)
    if (inputType_ == 4) return;
    Touch& t = touch_;
    const bool owned = player_.controller == this;  // 0x102DB210: the game player of this controller
    const Gear::Vec3 at{x, y, 0};

    if (event == 0) {
        // Pressed: unless a press is pending (0x200), pressed and held (0x600), the press's and the
        // last move's positions here, the time and the depths 0, touching
        if (t.flags & 0x200) return;
        t.flags |= 0x600;
        t.start = at;
        t.last = at;
        t.time = 0;
        t.down = true;
    } else if (event == 1) {
        // Released: held off, released (0x800), not touching; with its game player, a tap (0x100)
        // when the press moved less than the click distance
        t.flags = (t.flags & ~0x400u) | 0x800;
        t.down = false;
        if (!owned) return;
        const Gear::Vec3 d{t.last.x - t.start.x, t.last.y - t.start.y, t.last.z - t.start.z};
        if (touchLength(d) < clickMaxDistance()) t.flags |= 0x100;

        return;
    } else if (event == 8 && t.down && !g_AIFunctionTable->IO_MouseButtonPressed(1)) {
        // [I, T285] The host can consume the release while the play update is paused.
        // Release the pending touch without generating a click on the current UI.
        t.flags = (t.flags & ~0x600u) | 0x800;
        t.down = false;
    } else if (!t.down) {
        // Neither, not touching: a hover (0x2000) when the mouse moved while it isn't held
        // (0x10001BA0: the keyboard input's +0x428 clear)
        if (event == 8 && !mouseHeld_) {
            Gear::Vec3 move{};
            g_AIFunctionTable->IO_MouseMove(&move);
            if (move.x != 0 || move.y != 0) t.flags |= 0x2000;
        }
    } else {
        // Neither, touching: the time; a move (0x21400), past 0.05 from the press 0x40; the move's
        // delta x3 (+0x338C), the last move here
        t.time += g_AIFunctionTable->TIME_GetDT();
        if (event != 8) return;
        t.flags |= 0x21400;
        const Gear::Vec3 d{t.start.x - x, t.start.y - y, t.start.z};
        if (0.05f < touchLength(d)) t.flags |= 0x40;
        t.delta = {(x - t.last.x) * 3.0f, (y - t.last.y) * 3.0f, -t.last.z * 3.0f};
        t.last = at;
    }

    t.position = at;  // +0x2C68
}

u32 PlayerManager::zoneAdd(f32 x0, f32 y0, f32 x1, f32 y1) {
    // 0x10196AF0: the first free zone, a rectangle (shape 0), its centre, its state cleared
    for (u32 i = 0; i < kZones; i++) {
        TouchZone& z = touch_.zones[i];
        if (!z.free) continue;
        z = TouchZone{};
        z.free = false;
        z.shape = 0;
        z.x0 = x0;
        z.y0 = y0;
        z.x1 = x1;
        z.y1 = y1;
        z.centre = {(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0};

        return i;
    }

    // All 128 taken: the caller keeps 0xFFFF as its zone, which nothing is ever in (the mouse then
    // reaches none of the GamePad applications). A controller made afresh with each actor (below)
    // can't run out; this says so if one ever does. [diagnostic, not the exe's; docs/known-bugs.md]
    static u32 reported = 0;
    if (reported++ < 3)
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9009,
                       "rabbids::PlayerManager: all %u touch zones are in use: the mouse won't answer", kZones);

    return 0xFFFF;
}

void PlayerManager::controllerRenew() {
    // 0x102DC1D0 (the actor's making, createPlayer) -> 0x102D90A0 -> 0x1019A870: the game player's
    // controller is a new object (operator new 0x33B0, its zones all free by its constructor, no
    // touch, the action set 0, 0x10196A90(0)) each time an actor is made, and the old one is
    // deleted. The port's controller is the manager itself, so the state of that object is
    // made again here: the touch and its 128 zones. The GamePad applications forget their zones with
    // their own resets (the manager's 0x102AFD30, the inventory's 0x101FF8C0: "forgets them
    // without freeing them", which the old controller's deletion made good), which the world's reinit runs
    // before the next actor; before this, the zones those resets forgot stayed taken for good
    // (nine a reinit, 128 in all: docs/known-bugs.md, the mouse on the GamePad's screen)
    touch_ = Touch{};

    // The constructor (0x10196727) sets the platform sent (+0x2C5C) and the forced resend (+0x2C60)
    // to -1: the new controller's first update (0x101990B0) sends the platform to the movies again
    lastPlatform_ = platformForced_ = -1;
    actionSetSet(0);  // 0x10196A90(0)
}

void PlayerManager::zoneRemove(u32 zone) {
    // 0x10196BE0: its state cleared, free (+0x2A6), its rectangle and centre zero (no bound test)
    if (zone >= kZones) return;
    touch_.zones[zone] = TouchZone{};
}

void PlayerManager::zoneMove(u32 zone, f32 x0, f32 y0, f32 x1, f32 y1) {
    // 0x10197DE0
    if (zone >= kZones) return;
    TouchZone& z = touch_.zones[zone];
    z.x0 = x0;
    z.y0 = y0;
    z.x1 = x1;
    z.y1 = y1;
    z.centre = {(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0};
}

bool PlayerManager::zonePressed(u32 zone) const {
    // 0x101CEFE0
    if (zone >= kZones || touch_.zones[zone].free || !inputsRead()) return false;
    return touch_.zones[zone].pressed;
}

bool PlayerManager::zoneHeld(u32 zone) const {
    // 0x10196F30
    if (zone >= kZones || touch_.zones[zone].free || !inputsRead()) return false;
    return touch_.zones[zone].held;
}

bool PlayerManager::zoneReleased(u32 zone) const {
    // 0x101D3560
    if (zone >= kZones || touch_.zones[zone].free || !inputsRead()) return false;
    return touch_.zones[zone].released;
}

bool PlayerManager::zoneStartInside(u32 zone) const {
    // 0x10196CC0
    if (zone >= kZones) return false;
    const TouchZone& z = touch_.zones[zone];
    return z.x0 < touch_.start.x && touch_.start.x < z.x1 && z.y0 < touch_.start.y && touch_.start.y < z.y1;
}

namespace {
Gear::Vec3 onScreen(const Gear::Vec3& p) {
    // 0x10196D20's: (p - the views manager's main view origin +0x44 / +0x48) / its scale +0x38
    const ViewportManager* views = ViewportManager::instance();
    if (!views) return {p.x, p.y, 0};
    const f32 inverse = 1.0f / views->mainScale();

    return {(p.x - views->mainOrigin(0)) * inverse, (p.y - views->mainOrigin(1)) * inverse, 0};
}
}  // namespace

Gear::Vec3 PlayerManager::touchScreen() const { return onScreen(touch_.position); }    // 0x10196D20
Gear::Vec3 PlayerManager::touchScreenStart() const { return onScreen(touch_.start); }  // 0x10196D90
Gear::Vec3 PlayerManager::touchScreenLast() const { return onScreen(touch_.last); }    // 0x10196E00

void PlayerManager::touchUpdate(f32 dt) {
    // 0x10197FE0's part after the platform and the gyro: last frame's events dropped (& 0xFFFBFF13);
    // in the GamePad applications' set 3 every touch event dropped (& 0xFFECC0E7) and no pointer;
    // else the raw events turned into the frame's, then the pointer (vt+0x90); then the zones
    u32& f = touch_.flags;
    f &= 0xFFFBFF13u;
    if (actionSet_ == 3) {
        f &= 0xFFECC0E7u;
    } else {
        if (f & 0x200) f = (f & ~0x200u) | 0x18;
        if (f & 0x400) f = (f & ~0x400u) | 0x10;
        if (f & 0x800) f = (f & ~0x810u) | 0x20;
        if (f & 0x100) f = (f & ~0x100u) | 4;
        if (f & 0x100000) f = (f & ~0x100000u) | 0x40000;
        if (f & 0x1000) f = (f & ~0x1000u) | 0x40;
        if (f & 0x2000) f = (f & ~0x2000u) | 0x80;
        if (f & 0x20000) f = (f & ~0x20000u) | 0x10000;
        pointerUpdate(dt);
    }

    zonesUpdate();
    // (Then the controller's listeners, vt+0x2C each: listenersUpdate, at the end of readPadActions, which
    // the controller's control read runs before this: [I] their place between the two, T156)
}

namespace {
// The pad's binding of an action for a controller of type 1 (0x102D90A0: each action bound to the
// first Xbox group that lists it; action 0x100 to the pad's button 0x800 whatever the table, its
// binding 0x1034E034)
i32 padGroupOf(const std::vector<std::vector<u32>>& groups, u32 action) {
    for (size_t g = 0; g < groups.size(); g++)
        for (u32 a : groups[g])
            if (a == action) return i32(g);
    return -1;
}
}  // namespace

bool PlayerManager::pointerInputUsed() const {
    // 0x10197080: with a pad (+4), outside a cinematic's lock and in the menus' set (each action's
    // set test), the pad's stick bindings of 0x110, 0x107, 0x108 past 0.45, or its bindings of 0x100
    // (the button 0x800) .. 0x106, 0x109, 0x115 .. 0x11E held. [I] The sets' enabled masks are taken
    // as on (T81)
    io::Interface* io = g_io_Interface;
    if (!io || !io->padExists(player_.pad) || actionSet_ != 1 || !inputsRead()) return false;
    for (u32 action : {0x110u, 0x107u, 0x108u}) {
        const i32 g = padGroupOf(padXbox360_, action);
        if (g != 17 && g != 18) continue;  // (a stick's group: 0x10004EA0's value)
        Gear::Vec3 v{};
        io->padStick(&v, player_.pad, g == 17 ? 0 : 1);
        if (0.45f < touchLength(v)) return true;
    }

    if (io->padHeld(player_.pad, 0x800)) return true;  // 0x100
    for (u32 action = 0x101; action <= 0x11E; action++) {
        if ((action > 0x106 && action < 0x109) || (action > 0x109 && action < 0x115)) continue;
        const i32 g = padGroupOf(padXbox360_, action);
        if (0 <= g && g < i32(padGroupHeld_.size()) && padGroupHeld_[size_t(g)]) return true;
    }

    return false;
}

void PlayerManager::pointerUpdate(f32 dt) {
    // 0x10198190 (from 0x101991C0, its position into +0x2C68), for its game player's controller with
    // the GamePad flag (+0x25); (the second argument taken as 0: the click distance the DRC
    // manager's)
    Touch& t = touch_;
    Player& gp = player_;
    if (gp.controller != this || !gp.drc) return;
    const f32 click = clickMaxDistance();
    io::Interface* io = g_io_Interface;
    const i32 pad = gp.pad;  // +4: on PC the Xbox pad's index, 0 without one (0x10004BE0)
    const bool padThere = io && pad != -1 && io->padExists(pad);

    // The bindings' tests (vt+0x1C held, vt+0x20 changed): action 0x100's, the pad's button 0x800
    // (0x102D90A0 binds it for every type, binding 0x1034E034), action 7's the first Xbox group
    // listing it (+0x48: none when no group does)
    const auto pointerHeld = [&] { return padThere && io->padHeld(pad, 0x800); };
    const auto pointerChanged = [&] {
        return padThere && (io->padJustPressed(pad, 0x800) || io->padJustReleased(pad, 0x800));
    };

    const i32 aimGroup = padGroupOf(padXbox360_, 7);
    const bool aimBound = aimGroup >= 0;
    const bool aimHeld =
        padThere && aimBound && aimGroup < i32(padGroupHeld_.size()) && padGroupHeld_[size_t(aimGroup)];
    const Gear::Vec3 pos = t.position;
    const Gear::Vec3 last0 = t.last;
    bool released = false, pressed = false, held = false;

    if (t.down) {
        t.flags |= 0x10000;
        released = (t.flags & 0x20) != 0;
        pressed = (t.flags & 8) != 0;
        held = (t.flags & 0x10) != 0;
        t.time += dt;
    }

    bool end = false;  // (goto LAB_101986fe)
    bool pointer = false;  // local_5
    if (pad == -1 || !inputsRead() || actionSet_ != 1) {
        // (LAB_1019835c: on only while touching; the sets' enabled masks taken as on, T81)
        if (!t.down) end = true;
    } else {
        pointer = pointerHeld();
    }

    if (!end) {
        const bool aim = pad != -1 && aimBound && aimHeld;  // local_6
        if ((pointer && aim) || held || pressed) {
            if (!pointerChanged() && !pressed) {
                // A move while pressed: the time, past the click distance 0x40, the delta x3
                if (t.flags & 0x8000) {
                    end = true;
                } else {
                    t.flags |= 0x21400;
                    t.time += dt;
                    const Gear::Vec3 d{t.start.x - pos.x, t.start.y - pos.y, t.start.z - pos.z};
                    if (click < touchLength(d)) t.flags |= 0x40;
                    t.delta = {(pos.x - last0.x) * 3.0f, (pos.y - last0.y) * 3.0f, (pos.z - last0.z) * 3.0f};
                }
            } else if (!(t.flags & 0x4000)) {
                // A press without the input map's user flag 0x4000 (nothing sets it on PC): the views
                // manager's display bits 1-2 at least 1 (+0x8C), its layout, and 0x8000 (used)
                if (ViewportManager* views = ViewportManager::instance()) {
                    u32 bits = (views->flags >> 1) & 3;
                    if (bits == 0) bits = 1;
                    views->flags = (views->flags & ~6u) | (bits << 1);
                    views->layout();
                }

                t.flags |= 0x8000;
                end = true;
            } else if (t.flags & 0x8000) {
                end = true;
            } else {
                t.flags |= 0x200;
                t.time = 0;
                t.start = pos;
            }

            if (!end) t.last = pos;
            end = true;
        }

        if (!end) {
            // A release (the touch's, or the pad's pointer button changing with action 7 held): a
            // tap (4) when it moved less than the click distance, 0x100, the double tap's 0x80000
            if (released || (aim && pointerChanged())) {
                if (!(t.flags & 0x8000)) {
                    t.flags |= 0x800;
                    const Gear::Vec3 d{t.start.x - t.last.x, t.start.y - t.last.y, t.start.z - t.last.z};
                    if (!(t.flags & 0x40) && touchLength(d) < click) t.flags |= 4;
                    t.flags |= 0x100;
                    if (!(t.flags & 0x80000))
                        t.flags |= 0x80000;
                    else
                        t.flags = (t.flags & ~0x80000u) | 0x100100;
                    t.tapTime = 0;
                }

                t.flags &= ~0x8000u;
            }

            if (!t.down) t.flags &= ~0x10000u;
        }
    }

    // (LAB_101986fe) The double tap's window: 0.35 s
    if (t.flags & 0x80000) {
        if (t.tapTime <= 0.35f)
            t.tapTime += dt;
        else
            t.flags &= ~0x80000u;
    }

    // The pointer: shown once a hover or a move came (0xC0) until the pad's menu input is used
    // (0x10197080); none while the current GamePad application is the sniper's or 0x13 (0x102ABE70)
    // when the views manager's GamePad view (kind 2) has a player (0x102DF690)
    bool draw = true;
    i32 viewPlayer = -1;
    if (const ViewportManager* views = ViewportManager::instance())
        for (const View& v : views->views())
            if (v.kind == 2) {
                viewPlayer = v.player;
                break;
            }
    if (viewPlayer != -1)
        if (const DRCManager* drc = DRCManager::instance()) draw = !drc->pointerHidden();
    if (!t.cursor) {
        if (t.flags & 0xC0) t.cursor = true;
    } else if (pointerInputUsed()) {
        t.cursor = false;
    }

    if (!t.cursor) draw = false;

    // STR's "+" at the position less (0.009, 0.037) in viewport 3 (option 0x3727C5AC)
    const Gear::Vec3 at{pos.x - 0.009f, pos.y - 0.037f, 0};
    if (!(t.flags & 0x4000) && !t.down) {
        // Not touching: white; the tap (4) and 0x40000 dropped
        if (draw) g_AIFunctionTable->STR_DisplayViewport_W(u"/CFFFFFFFF/+", &at, 0x3727C5AC, 3);
        t.flags &= 0xFFFBFFFBu;
        return;
    }

    // Touching: the pad pointer's tap (action 7 held, the button just let go) as the tap flag
    // (0x100) of the GamePad view's player's controller, or this one's without a player; the "+" in
    // /CFF0000FF/ while pressed, held or released
    const bool padTap = pad != -1 && aimBound && aimHeld && !pointerHeld() && pointerChanged();
    if (viewPlayer == -1) {
        t.flags = (t.flags & ~0x100u) | (padTap ? 0x100u : 0u);
    } else if (padTap) {
        if (Player* p = player(u32(viewPlayer)); p && p->controller) p->controller->touch_.flags |= 0x100;
    }

    const bool marked = (t.flags & 0x10) || (t.flags & 8) || (t.flags & 0x20);
    if (draw) g_AIFunctionTable->STR_DisplayViewport_W(marked ? u"/CFF0000FF/+" : u"/CFFFFFFFF/+", &at, 0x3727C5AC, 3);
}

void PlayerManager::zonesUpdate() {
    // 0x10199200 (+0x2C68): every zone in use cleared, then, the position in it (a rectangle's inside,
    // its edges out), its state from the frame's flags
    const f32 x = touch_.position.x, y = touch_.position.y;
    const u32 f = touch_.flags;
    for (TouchZone& z : touch_.zones) {
        if (z.free) continue;
        z.touching = z.pressed = z.held = z.released = z.tapped = z.moved = z.flag18 = false;
        bool inside = false;
        if (z.shape == 0) inside = z.x0 < x && x < z.x1 && z.y0 < y && y < z.y1;
        if (!inside) continue;
        z.touching = (f >> 16) & 1;
        z.pressed = (f >> 3) & 1;
        if (f & 0x10) z.held = true;
        z.released = (f >> 5) & 1;
        z.tapped = (f >> 2) & 1;
        z.flag18 = (f >> 18) & 1;
        z.moved = (f >> 6) & 1;
    }
}

}  // namespace Rabbids
