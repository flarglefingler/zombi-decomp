#include "rabbids/flow/main_menu/menu_input.h"

#include <algorithm>

#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/main_menu/main_menu.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {

// 0x10009A60's record on its stack, which each device's reader fills
struct Record {
    i32 code = 0;           // +0x00
    i32 selection = 0;      // +0x04
    u32 count = 0;          // +0x08
    f32 timer = 0;          // +0x0C
    bool cursor = false;    // +0x10: the menu's +0xCC; a key or pad code clears it
    i32 device = 0;         // +0x14: 3 the keyboard, 1 the controller, 2 a pad, 4 the mouse
    i32 pad = 0;            // +0x18
    f32 mouseX = 0, mouseY = 0;  // +0x1C, +0x20: io::Interface vt+0xB8
    bool moved = false;     // +0x24: IO_MouseMove not zero
    bool zones = false;     // +0x25: the fourth argument
};

bool keyEdge(u32 vk) { return g_AIFunctionTable->IO_KeyboardKeyJustPressed(vk) != 0; }
bool keyHeld(u32 vk) { return g_AIFunctionTable->IO_KeyboardKeyPressed(vk) != 0; }

bool keyboard(Record& r) {
    // 0x10007D40: Return (and VK 0x0E) confirms and Esc goes back without touching the timer; each
    // arrow and Delete acts on its press, or held while the timer is past 0.2 s, and resets it
    if (keyEdge(0x0D) || keyEdge(0x0E))
        r.code = kMenuConfirm;
    else if (keyEdge(0x1B))
        r.code = kMenuBack;
    else {
        const auto repeat = [&](u32 vk) { return keyEdge(vk) || (keyHeld(vk) && r.timer > 0.2f); };
        if (repeat(0x26)) {
            --r.selection;
            r.code = kMenuUp;
            r.timer = 0;
        } else if (repeat(0x28)) {
            ++r.selection;
            r.code = kMenuDown;
            r.timer = 0;
        } else if (repeat(0x27)) {
            r.code = kMenuRight;
            r.timer = 0;
        } else if (repeat(0x25)) {
            r.code = kMenuLeft;
            r.timer = 0;
        } else if (repeat(0x2E)) {
            r.code = kMenuDelete;
            r.timer = 0;
        } else if (r.code == 0)
            return false;
    }

    r.cursor = false;
    r.device = 3;
    r.pad = 0;
    return true;
}

bool controller(Record&) {
    // 0x10007270: the menu's own player controller (+0xBC, made by 0x101AFF50 through 0x102D90A0
    // with action set 2): its actions 0x200 (confirm, or back when the pad's buttons are swapped),
    // 0x201, 0x202 / 0x203 (up / down, repeated past 0.2 s), 0x204 / 0x207 (right / left), through
    // its input map. [I] That controller isn't made here (docs/deviations.md T122): nothing reads
    return false;
}

bool pads(Record& r) {
    // 0x100079B0: the first pad that exists and is in use (io vt+0x2C / +0x64) and gives a code; the
    // sticks are only read past 0.2 s. io vt+0xC (0xB84580) counts 7 pads
    if (!g_io_Interface) return false;
    constexpr bool kSwapped = false;  // ai::EngineInterface vt+0x88 (0x6DB370: false on PC)
    for (i32 pad = 0; pad < 7; ++pad) {
        if (!g_io_Interface->zd_PadExists(pad) || !g_io_Interface->zd_PadInUse(pad)) continue;
        core::Vec3 left{}, right{};
        if (r.timer > 0.2f) {
            g_io_Interface->zd_PadStick(&left, pad, 0);
            g_io_Interface->zd_PadStick(&right, pad, 1);
        }

        const auto pressed = [&](u32 mask) { return g_io_Interface->zd_PadJustPressed(pad, mask); };
        if (pressed(0x200))
            r.code = kMenuStart;
        else if (pressed(1))
            r.code = kSwapped ? kMenuBack : kMenuConfirm;
        else if (pressed(2))
            r.code = kSwapped ? kMenuConfirm : kMenuBack;
        else if (pressed(0x1000) || left.y > 0.5f) {
            --r.selection;
            r.timer = 0;
            r.code = kMenuUp;
        } else if (right.y > 0.5f) {
            --r.selection;
            r.timer = 0;
            r.code = kMenuStickUp;
        } else if (pressed(0x4000) || left.y < -0.5f) {
            ++r.selection;
            r.timer = 0;
            r.code = kMenuDown;
        } else if (right.y < -0.5f) {
            ++r.selection;
            r.timer = 0;
            r.code = kMenuStickDown;
        } else if (pressed(0x2000) || left.x > 0.5f) {
            r.timer = 0;
            r.code = kMenuRight;
        } else if (right.x > 0.5f) {
            r.timer = 0;
            r.code = kMenuStickRight;
        } else if (pressed(0x8000) || left.x < -0.5f) {
            r.timer = 0;
            r.code = kMenuLeft;
        } else if (right.x < -0.5f) {
            r.timer = 0;
            r.code = kMenuStickLeft;
        } else if (pressed(8))
            r.code = kMenuDelete;
        else if (pressed(4))
            r.code = kMenuPadX;

        if (r.code == 0) continue;
        r.pad = pad;
        r.cursor = false;
        r.device = 2;

        return true;
    }

    return false;
}

// io::Interface vt+0xB0 (0xBA0B20 -> 0x45EF90): the mouse button just pressed, the AI table's
// IO_MouseButtonJustPressed (0x6BDE40 -> 0x45EF90) here
bool click() { return g_AIFunctionTable->IO_MouseButtonJustPressed(1) != 0; }

bool popupMouse(Record& r, MainMenu& menu) {
    // 0x100081F0: over the popup's buttons (dps_mainmenu_popup_left a valid element, the pointer in
    // 0.35..0.65 x 0.52..0.59) a click picks the half under the pointer (+0x226) and confirms; a move
    // across the middle gives Right or Left, as the arrows toggle it
    const i32 element = g_FIRe_FIRe_Interface->zd_MovieElementCreate(8, "dps_mainmenu_popup_left");
    if (element >= 0 && g_FIRe_FIRe_Interface->isMovieElementValid(8, element) && r.mouseY > 0.52f &&
        r.mouseY < 0.59f && r.mouseX > 0.35f && r.mouseX < 0.65f) {
        const bool rightHalf = r.mouseX >= 0.5f;
        if (click()) {
            menu.zd_PopupChoiceSet(rightHalf);
            r.code = kMenuConfirm;
        } else if (r.moved && rightHalf && !menu.zd_PopupChoice()) {
            r.code = kMenuRight;
        } else if (r.moved && !rightHalf && menu.zd_PopupChoice()) {
            r.code = kMenuLeft;
        }
    }

    if (r.code == 0) return false;
    r.device = 4;
    r.pad = 0;
    return true;
}

// 0x10006CC0: a HUD_MENU element's rectangle, the stage origin (2475.65, 354.85) added and divided by
// the 1280 x 720 viewport; false when the element isn't valid
bool rect(const char* name, f32& x, f32& y, f32& w, f32& h) {
    x = y = w = h = 0;
    const i32 element = g_FIRe_FIRe_Interface->zd_MovieElementCreate(8, name);
    if (element < 0 || !g_FIRe_FIRe_Interface->isMovieElementValid(8, element)) return false;
    g_FIRe_FIRe_Interface->zd_MovieElementPosGet(8, element, &x, &y);
    g_FIRe_FIRe_Interface->zd_MovieElementSizeGet(8, element, &w, &h);
    x = (x + 2475.65f) * 0.00078125f;
    y = (y + 354.85f) * 0.0013888889f;
    w *= 0.00078125f;
    h *= 0.0013888889f;

    return true;
}

void rows(Record& r, const MainMenu& menu) {
    // 0x10007F70: every row's element (dps_mainmenu_item and the character '0' + the row: rows from
    // 10 on name ':', ';'... which the movie hasn't), its band from its top down its height, cut to
    // the distance from the previous row's top; the last band under the pointer is the row hovered,
    // counted from the list's first row shown (+0x244)
    const i32 start = menu.zd_ScrollStart();
    u32 hit = r.count;
    i32 zone = -1;
    f32 previousY = 0;

    for (u32 row = 0; row < r.count; ++row) {
        char name[] = "dps_mainmenu_itemX";
        name[17] = char('0' + row);
        f32 x, y, w, h;
        const bool valid = rect(name, x, y, w, h);
        if (previousY != 0.0f && (y - previousY) - h < 0.0f) h = y - previousY;
        previousY = y;
        if (!valid || r.mouseY < y || r.mouseY >= y + h) continue;
        hit = u32(start) + row;
        if (!r.zones) continue;

        // The zones from the row's right edge: its label (0) from 1.045 left of it to 0.03 right
        // of it, its value (1) from there to 1.105 right
        const f32 right = x + w;
        if (r.mouseX >= right - 1.125f + 0.08f && r.mouseX < right - 0.05f + 0.08f)
            zone = 0;
        else if (r.mouseX >= right - 0.05f + 0.08f && r.mouseX < right + 1.025f + 0.08f)
            zone = 1;
    }

    if (hit < r.count) {
        if (click()) {
            r.selection = i32(hit);
            r.code = zone == 0 ? kMenuClickLabel : zone == 1 ? kMenuClickValue : kMenuConfirm;
        } else if (r.moved && i32(hit) != r.selection) {
            r.selection = i32(hit);
            r.code = kMenuDown;
        }
    } else if (r.count == 0) {
        if (click()) r.code = kMenuStart;
    } else if (r.count > 8 && click()) {
        r.code = r.mouseY >= 0.5f ? kMenuScrollDown : kMenuScrollUp;
    }

    if (r.code == 0) return;
    r.device = 4;
    r.pad = 0;
}

}  // namespace

i32 zd_MenuInputRead(i32* selection, u32 count, f32* timer, bool zones, u32 mask) {
    // 0x10009A60
    zd_GameFlow* flow = zd_GameFlow::instance();
    if (!flow || !g_AIFunctionTable) return 0;
    MainMenu& menu = flow->mainMenu();
    Record r;
    r.selection = *selection;
    r.count = count;
    r.timer = *timer;
    r.cursor = menu.zd_CursorShown();  // 0x101A6CE0
    if (g_io_Interface) {
        core::Vec3 pointer{};
        g_io_Interface->zd_MousePosition(&pointer);  // io::Interface vt+0xB8
        r.mouseX = pointer.x;
        r.mouseY = pointer.y;
    }

    core::Vec3 move{};
    g_AIFunctionTable->IO_MouseMove(&move);
    r.moved = move.x != 0 || move.y != 0;
    r.zones = zones;

    // 0x10001BB0: the game's display the active window (GetActiveWindow), and the timer past 0.05 s
    const bool active = !g_io_Interface || g_io_Interface->zd_WindowActive();
    if (active && r.timer >= 0.05f) {
        if (!((mask & 4) && keyboard(r)) && !((mask & 2) && controller(r)) && !((mask & 8) && pads(r)) && (mask & 1) &&
            g_FIRe_FIRe_Interface && !popupMouse(r, menu))
            rows(r, menu);
    } else {
        r.code = 0;
    }

    const bool cursor = r.cursor || r.code != 0;
    menu.zd_CursorShownSet(cursor);  // 0x101AFED0
    if (cursor) {
        // The pointer: STR's "/FFFFFFFF/+" (the AI table's STR_DisplayViewport_W) at the mouse less
        // (0.01, 0.04), option 0x3727C5AC, viewport 0 (docs/deviations.md T118)
        core::Vec3 at{r.mouseX - 0.01f, r.mouseY - 0.04f, 0};
        g_AIFunctionTable->STR_DisplayViewport_W(u"/FFFFFFFF/+", &at, 0x3727C5AC, 0);
    }

    if (count == 0)
        *selection = 0;
    else if (count < 9)
        *selection = i32((u32(r.selection) + count) % count);
    else
        *selection = std::min(std::max(r.selection, 0), i32(count) - 1);
    *timer = r.timer;

    return r.code;
}

}  // namespace rabbids
