#include "Rabbids/Camera/ViewportManager.h"

#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Managers/GameManager.h"

// ViewportManager's display modes and layout (source): the part of the views manager that is built without
// -ffp-contract=off (the core, ViewportManager.cpp, is built with it: the rectangles' arithmetic here is fused).
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   viewport_manager_display.cpp                  (no class of its own)
//   viewport_manager_layout.cpp                   (no class of its own)

namespace Rabbids {

// The views manager's display modes (0x102E0040): a view's displays (lynutils::DisplayInterface)
// and flags (CAM_ViewFlagsSet) by its kind and the mode the layout gives it. docs/player.md,
// Camera, The views.
void ViewportManager::displayModeSet(View& v, u32 mode) {
    // 0x102E0040. The displays by the view's kind: the TV's 0x100, the GamePad's 0x200, the second
    // GamePad view's 0x200 (0x400, both, in mode 6, as the TV view's), none for kind 3
    u32 displays = 0, displays2 = 0;
    if (v.kind == 0)
        displays = mode == 6 ? 0x400 : 0x100;
    else if (v.kind == 1)
        displays = 0x200;
    else if (v.kind == 2)
        displays = mode == 6 ? 0x400 : 0x200;

    if (mode <= 7) {
        // The flags (CAM_ViewFlagsSet's set and clear) by the kind and the manager's +0x8C & 6: mode
        // 0 always (0x80, 0x800); the others (0x80, 0x800) for the TV's with +0x8C & 6 of 4 and the
        // others' without it, the GamePad's main (0x800, 0x80) with it and a GamePad pad (io::Interface
        // vt+0x18 ≥ 0), else (0, 0x880). A kind past 3 has none
        if (0 <= v.kind && v.kind <= 3) {
            const u32 f = flags & 6;
            bool on;
            if (mode == 0)
                on = true;
            else if (v.kind == 0)
                on = f == 4;
            else
                on = f == 0;
            if (on)
                g_AIFunctionTable->CAM_ViewFlagsSet(v.index, 0x80, 0x800);
            else if (v.kind == 2 && g_io_Interface && -1 < g_io_Interface->drcPadIndex())
                g_AIFunctionTable->CAM_ViewFlagsSet(v.index, 0x800, 0x80);
            else
                g_AIFunctionTable->CAM_ViewFlagsSet(v.index, 0, 0x880);
        }

        // The mode's displays: 0 and 1 every display (−1, both words); 2 | 0x20; 3 | 0x10; 4 as they
        // are; 5 | 0x10 with the game flags' bit 6 (+0x10CC's +0x84), else | 0x100000 ([I] the game
        // flags are 0: docs/deviations.md T18); 6 the second word 0x200000; 7 | 0x40
        switch (mode) {
            case 0:
            case 1:
                displays = 0xFFFFFFFFu;
                displays2 = 0xFFFFFFFFu;
                break;
            case 2:
                displays |= 0x20;
                break;
            case 3:
                displays |= 0x10;
                break;
            case 5:
                displays |= 0x100000;
                break;
            case 6:
                displays2 = 0x200000;
                break;
            case 7:
                displays |= 0x40;
                break;
            default:
                break;
        }
    }

    displays |= (1u << (u32(v.index) & 0x1F)) & 0xF;

    // With the game manager (the AI manager's +0x44): 0x10000 unless its 0x10288CB0 allows, 0x20000
    // unless its 0x10288C60 does
    if (const GameManager* gm = GameManager::instance()) {
        if (!gm->allows2A()) displays2 |= 0x10000;
        if (!gm->allows2C()) displays2 |= 0x20000;
    }

    g_lynutils_DisplayInterface->viewDisplaySet(u32(v.index), displays, 0xFFFFFFFFu);    // vt+0x18
    g_lynutils_DisplayInterface->viewDisplay2Set(u32(v.index), displays2, 0xFFFFFFFFu);  // vt+0x1C
    g_lynutils_DisplayInterface->viewDisplayOnSet(u32(v.index), true);                   // vt+0x40
}

// The views manager's layout (0x102DF440): the screens' and the game players' cameras put in the
// views, the views left given their default, the rectangles and the count's sound. docs/player.md,
// Camera, The views.
namespace {

// 0x10288C10 through 0x10009250 (the game manager): its HUD's gauges shown
bool hudGaugesShown() {
    const GameManager* gm = GameManager::instance();
    return gm && gm->hudGaugesShown();
}

}  // namespace

void ViewportManager::layout() {
    // 0x102DF440
    mainScale_ = 1.0f;
    pipScale_ = 0.28f;  // 0x3E8F5C29
    secondScale_ = 1.0f;
    Taken t;
    if (!(flags & 1)) {
        screensCameras(t);
        playersCameras(t);
    }

    viewsDefault(t);
    tvRect(t.tv, 1.0f);
    mainRect(t.main, mainScale_);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (t.pip) {
        const f32 f = 0.96f - pipScale_;
        pipOrigin_[0] = pipOrigin_[1] = f;
        ai.CAM_ViewRectSet(t.pip->index, f, f, pipScale_, pipScale_);
    }

    if (t.second) {
        const f32 f = 1.0f - secondScale_;
        secondOrigin_[0] = secondOrigin_[1] = f;
        ai.CAM_ViewRectSet(t.second->index, f, f, secondScale_, secondScale_);
    }

    // The sound of the count of views with a camera: the last one stopped (slib::ai vt+0x68), the
    // kit's item count − 1 played (SND_InstanceRqPlay). Mng_Viewport.skm's ID is 0, so its kit
    // (asked for by ID 1) is none and nothing plays
    if (sound_) g_slib_ai->instanceStop(i32(sound_));
    i64 n = 0;
    for (const View& v : views_) n += v.camera != nullptr;
    sound_ = ai.SND_InstanceRqPlay(soundKit_, n - 1);
}

void ViewportManager::screensCameras(Taken& t) {
    // 0x102DF9E0
    if (CAM_BaseCamera* c = screenCameras_[0]) {
        View& v = views_[0];
        displayModeSet(v, c->context() == 1 ? 7 : 2);
        cameraSet(v, c);
        v.rank = -1;
        playerSet(v, -1);
        t.tv = &v;
    }

    if (CAM_BaseCamera* c = screenCameras_[2]) {
        for (View** taken : {&t.main, &t.pip, &t.second}) {
            View& v = views_[taken == &t.main ? 2 : taken == &t.pip ? 1 : 3];
            displayModeSet(v, 0);
            cameraSet(v, c);
            v.rank = -1;
            playerSet(v, -1);
            *taken = &v;
        }
    }
}

void ViewportManager::playersCameras(Taken& t) {
    // 0x102DFE30 (with the players list): the first slot's player of state 1 with an actor
    // (0x102DB5C0), then the first two of state 0 with an actor (0x102DB610), each through its
    // actor's game player (+0x328)
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return;
    for (u32 i = 0; i < 4; i++) {
        Player* p = pm->player(i);
        if (p && p->state == 1 && p->actor) {
            if (Player* gp = p->actor->player()) playerCameras(t, *gp);
            break;
        }
    }

    u32 found = 0;
    for (u32 i = 0; i < 4 && found < 2; i++) {
        Player* p = pm->player(i);
        if (!p || p->state != 0 || !p->actor) continue;
        found++;
        if (Player* gp = p->actor->player()) playerCameras(t, *gp);
    }
}

void ViewportManager::playerCameras(Taken& t, Player& player) {
    // 0x102DFD80
    CAM_BaseCamera* first = player.cameras[0];
    if (!first) return;
    CAM_BaseCamera* second = player.cameras[1];
    if (second && (second->context() == 4 || second->context() == 5 || second->context() == 6)) {
        first = second;
        second = nullptr;
        first->displayTarget = 0;
    }

    cameraPut(t, player, first, first->displayTarget);
    if (second && second->displayTarget != first->displayTarget)
        cameraPut(t, player, second, second->context() == 2 ? 1 : second->displayTarget);
    if (player.drcDisplay) mainScale_ = 854.0f / 1280.0f;  // (0x1019A370)
}

void ViewportManager::cameraPut(Taken& t, Player& player, CAM_BaseCamera* camera, i32 screen) {
    // 0x102DFBE0
    if (0 <= screen && screen < 4 && screenCameras_[size_t(screen)]) return;
    View* view = nullptr;
    View* pip = nullptr;
    View* second = nullptr;

    if (screen == 0) {
        view = &views_[0];
        t.tv = view;
    } else if (screen == 1) {
        if (t.pip) return;
        view = &views_[2];
        pip = &views_[1];
        second = &views_[3];
        t.main = view;
        t.pip = pip;
        t.second = second;
    } else if (screen == 2) {
        if (t.main || !player.drc) return;
        view = &views_[2];
        t.main = view;
    } else {
        return;
    }

    const i32 context = camera->context();
    if (context == 2) {
        // A GamePad camera: the main view's mode 1 with the GamePad's screen shown (0x1019A370),
        // else 0; the picture in picture's 5 with +0x27 (0x1019A380) and the HUD's gauges, else 0;
        // the second view's 1 with the screen shown and the gauges, else 0; each rank 1
        displayModeSet(*view, player.drcDisplay ? 1 : 0);
        view->rank = 1;
        if (pip) {
            displayModeSet(*pip, player.minimapShown && hudGaugesShown() ? 5 : 0);
            pip->rank = 1;
        }

        if (second) {
            displayModeSet(*second, player.drcDisplay && hudGaugesShown() ? 1 : 0);
            second->rank = 1;
        }
    } else if (context == 4) {
        displayModeSet(*view, 6);
        view->rank = 2;
    } else if (player.state == 1) {
        displayModeSet(*view, 3);
        view->rank = 3;
    } else if (context == 1) {
        displayModeSet(*view, 7);
        view->rank = 4;
    } else {
        displayModeSet(*view, 2);
        view->rank = 5;
    }

    // The camera and the player for the view and the picture in picture (the second view keeps
    // none)
    cameraSet(*view, camera);
    playerSet(*view, player.index);
    if (pip) {
        cameraSet(*pip, camera);
        playerSet(*pip, player.index);
    }
}

void ViewportManager::viewsDefault(Taken& t) {
    // 0x102DFAE0: view 0 mode 1, the GamePad's mode 0
    struct Default {
        View** taken;
        size_t view;
        u32 mode;
    };

    for (const Default& d :
         {Default{&t.tv, 0, 1}, Default{&t.main, 2, 0}, Default{&t.pip, 1, 0}, Default{&t.second, 3, 0}}) {
        if (*d.taken) continue;
        View& v = views_[d.view];
        displayModeSet(v, d.mode);
        v.camera = nullptr;
        v.rank = -1;
        playerSet(v, -1);
        *d.taken = &v;
    }
}

void ViewportManager::tvRect(View* view, f32 scale) {
    // 0x102DF840: full while there's no IO interface or the GamePad's pad index is set (≥ 0); else
    // centred across at the scale, from the top
    if (!view) return;
    f32 x = 0.0f;
    if (!g_io_Interface || 0 <= g_io_Interface->drcPadIndex())
        scale = 1.0f;
    else
        x = (1.0f - scale) * 0.5f;
    g_AIFunctionTable->CAM_ViewRectSet(view->index, x, 0.0f, scale, scale);
}

void ViewportManager::mainRect(View* view, f32 scale) {
    // 0x102DF7A0: its origin (+0x44, +0x48) 0.5 − scale / 2; full while the GamePad's pad index is
    // set, else centred at the scale
    if (!view) return;
    const i32 pad = g_io_Interface ? g_io_Interface->drcPadIndex() : 0;
    f32 o = 0.5f - scale * 0.5f;
    mainOrigin_[0] = mainOrigin_[1] = o;
    if (-1 < pad) {
        scale = 1.0f;
        o = 0.0f;
    }

    g_AIFunctionTable->CAM_ViewRectSet(view->index, o, o, scale, scale);
}

}  // namespace Rabbids
