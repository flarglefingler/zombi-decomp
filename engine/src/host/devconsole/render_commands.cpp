#include "devconsole/render_commands.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>

#include "big/archive.h"
#include "k3d/scene.h"
#include "k3d/visual/visual.h"
#include "nav/modifier.h"
#include "navigation/editor_implementation.h"
#include "navigation/implementation.h"
#include "motion/physics_world.h"
#include "render/renderer.h"
#include "tools/player_session.h"

namespace devconsole {

namespace {

// A Bool variable over a setting whose ZD_NO_* variable clears it (no_light_cull and the like)
zd_ConVar bindInverse(std::string name, bool* value, std::string help) {
    zd_ConVar v = bindBool(std::move(name), value, std::move(help));
    v.defaultValue = "0";
    v.get = [value] { return std::string(*value ? "0" : "1"); };
    v.set = [value](const std::string& s) { *value = s != "1"; };
    return v;
}

zd_ConVar withEnv(zd_ConVar v, const char* env, u32 flags = 0) {
    v.envVar = env;
    v.flags |= flags;
    return v;
}

// x,y,z or three words from `at`; false when there aren't three numbers
bool readPoint(const Args& a, size_t& at, core::Vec3& p) {
    std::vector<f32> n;
    while (at < a.size() && n.size() < 3) {
        std::string w = a[at++];
        std::replace(w.begin(), w.end(), ',', ' ');
        char* s = w.data();
        for (char* end = nullptr;; s = end) {
            const f32 v = std::strtof(s, &end);
            if (end == s) break;
            n.push_back(v);
        }
    }
    if (n.size() < 3) return false;
    p = {n[0], n[1], n[2]};
    return true;
}

}  // namespace

RenderCommands::RenderCommands(Console& console, ViewerLink& link) : console_(console), link_(link) {
    if (!link_.renderer) return;
    if (link_.player) link_.renderer->setDynamicCollision(&link_.player->motion().world(0).library());
    registerVariables();
    registerCommands();
}

RenderCommands::~RenderCommands() = default;

void RenderCommands::levelChanged() {
    if (!link_.renderer) return;
    // The debug meshes cache the source world, not just a switch. Drop them before releasing
    // the old console navigation and point both overlays at the committed play-session world.
    link_.renderer->setNavMesh(nullptr, {});
    navModifiers_.clear();
    navEditor_.reset();
    navigation_.reset();
    navPath_.clear();
    navHanded_ = false;
    collisionHanded_ = false;
    render::DebugSettings& d = link_.renderer->debugSettings();
    link_.renderer->setCollision(d.collision ? link_.collision : nullptr);
    collisionHanded_ = d.collision != 0;
    if (d.navMesh) {
        if (link_.player) link_.renderer->setNavMesh(&link_.player->navigation().meshes(), {});
        else showNavigation({});
    }
}

void RenderCommands::registerVariables() {
    render::DebugSettings& d = link_.renderer->debugSettings();
    Registry& r = console_.registry();
    zd_ConVar view = bindInt("debug_view", reinterpret_cast<i32*>(&d.debugView),
                             "1 precomputed lighting only, 2 live lights only, 3 albedo, 4 normals, 7 the lens flare buffer, "
                             "8 lights per 16x16 tile, 9 the smog thickness, 10 the refraction perturbation; 0 the frame",
                             0, 0, 15);
    r.add(withEnv(view, "ZD_DEBUG_VIEW"));
    r.add(withEnv(bindFloat("section_z", &d.sectionCut, "Drops the geometry above this height (looks down into rooms)", 1e30f,
                            -1e30f, 1e30f),
                  "ZD_SECTION_Z"));
    r.add(withEnv(bindBool("tonemap", &d.toneMap, "The old Reinhard tone map (the PC build never draws one)"), "ZD_TONEMAP"));
    r.add(withEnv(bindBool("no_bloom", &d.noBloom, "Skips the bloom"), "ZD_NO_BLOOM"));
    r.add(withEnv(bindBool("no_sfx", &d.noSfx, "Skips the forward SplashRabbids draws"), "ZD_NO_SFX"));
    r.add(withEnv(bindBool("no_particles", &d.noParticles, "Skips the particles"), "ZD_NO_PARTICLES"));
    r.add(withEnv(bindBool("no_refraction", &d.noRefraction, "Skips the refraction post effect"), "ZD_NO_REFRACTION"));
    r.add(withEnv(bindInverse("no_light_cull", &d.lightCulling, "Every light on every pixel (no tiled light culling)"),
                  "ZD_NO_LIGHT_CULL"));
    r.add(withEnv(bindInverse("no_frustum_cull", &d.frustumCulling, "Draws everything (no frustum culling)"), "ZD_NO_FRUSTUM_CULL"));
    r.add(withEnv(bindInverse("no_sectors", &d.sectors, "No sector visibility: everything shows"), "ZD_NO_SECTORS"));
    r.add(withEnv(bindInverse("no_occluders", &d.occluders, "No occluders: the sectors' occluder polygons hide nothing"), "ZD_NO_OCCLUDERS"));
    r.add(withEnv(bindBool("log_sectors", &d.logSectors, "Logs the camera's sectors and what it sees when they change"),
                  "ZD_LOG_SECTORS"));
    r.add(withEnv(bindString("log_items", &d.logItems,
                             "Logs the run-time items every frame: 1 all, or those whose object's name contains the text"),
                  "ZD_LOG_ITEMS"));
    r.add(withEnv(bindFloat("smog_scale", &d.smogScale, "The smog's thickness scale (PS_Smog3D.f4_Params.y)", 1, 0, 1000),
                  "ZD_SMOG_SCALE"));
    r.add(withEnv(bindBool("profile", &d.profile, "Times every pass on the GPU, a table every 120 frames"), "ZD_PROFILE"));

    zd_ConVar col = bindInt("col_show", reinterpret_cast<i32*>(&d.collision),
                            "Draws COB and live MOTION shapes: 1 depth-tested, 2 through everything (green ground, orange walls, "
                            "blue crossable, yellow dynamic, cyan keyframed, grey inactive)",
                            0, 0, 2);
    col.set = [this, &d](const std::string& s) {
        d.collision = u32(std::atoi(s.c_str()));
        if (d.collision && !collisionHanded_ && link_.collision) {  // the viewer hands it over only with ZD_SHOW_COLLISION
            collisionHanded_ = true;
            if (!std::getenv("ZD_SHOW_COLLISION")) link_.renderer->setCollision(link_.collision);
        }
    };
    r.add(withEnv(col, "ZD_SHOW_COLLISION"));

    zd_ConVar nav = bindBool("nav_show", &d.navMesh,
                             "Draws the level state's navmeshes of nav_layer (teal; orange a mask byte that isn't 1, purple an "
                             "area type, grey impassable) and nav_path's path");
    nav.set = [this, &d](const std::string& s) {
        d.navMesh = s == "1";
        if (d.navMesh) showNavigation(navPath_);
    };
    r.add(withEnv(nav, "ZD_SHOW_NAVMESH"));
    r.add(withEnv(bindInt("nav_layer", reinterpret_cast<i32*>(&d.navLayer), "The navmesh layer nav_show draws (0 the zombies'; the "
                                                                             "subway has 0, 6 and 7)",
                          0, 0, 255),
                  "ZD_SHOW_NAVMESH"));
    r.add(withEnv(bindBool("nav_depth", &d.navDepthTest, "0 draws the navmesh through everything", true), "ZD_NAVMESH_DEPTH"));
}

bool RenderCommands::loadNavigation() {
    if (navigation_) return true;
    if (!link_.library) return false;
    navigation_ = std::make_unique<navigation::Implementation>();
    navEditor_ = std::make_unique<navigation::EditorImplementation>(*navigation_);
    for (u32 w : link_.worlds)
        for (auto& m : nav::Modifier::loadWorld(*link_.library, w, *navEditor_)) navModifiers_.push_back(std::move(m));
    console_.printf(Level::Info, "navigation: %zu .nav modifiers loaded", navModifiers_.size());
    return true;
}

// The console's navmeshes to the renderer, unless the viewer's own (ZD_SHOW_NAVMESH) stay enough
void RenderCommands::showNavigation(const std::vector<core::Vec3>& path) {
    if (navHanded_ || (std::getenv("ZD_SHOW_NAVMESH") && path.empty() && !navigation_)) return;
    if (!loadNavigation()) return;
    link_.renderer->setNavMesh(&navigation_->meshes(), path);
    navHanded_ = true;
}

void RenderCommands::registerCommands() {
    Registry& r = console_.registry();
    r.add({"nav_path", "<x,y,z:x,y,z | x y z x y z | off>",
           "A path between two points asked of navigation::Interface as the zombies ask it (radius 0.5, partial, layer "
           "nav_layer), drawn in red with nav_show 1 (ZD_NAV_PATH)",
           0, [this](const Args& a) {
               if (!a.empty() && lower(a[0]) == "off") {
                   navPath_.clear();
                   navHanded_ = false;
                   showNavigation(navPath_);
                   return;
               }
               Args words;
               for (const std::string& w : a) {  // x,y,z:x,y,z
                   std::string s = w;
                   std::replace(s.begin(), s.end(), ':', ' ');
                   size_t from = 0;
                   for (size_t sp; (sp = s.find(' ', from)) != std::string::npos; from = sp + 1) words.push_back(s.substr(from, sp - from));
                   words.push_back(s.substr(from));
               }
               navigation::zd_PathRequest req;
               size_t at = 0;
               if (!readPoint(words, at, req.start) || !readPoint(words, at, req.dest)) {
                   console_.print(Level::Warn, "nav_path x,y,z:x,y,z (or x y z x y z, or off)");
                   return;
               }
               if (!loadNavigation()) return;
               req.radius = 0.5f;
               req.layer = u8(link_.renderer->debugSettings().navLayer);
               navigation::zd_Path* path = navigation_->zd_PathNew();
               const i32 code = path->zd_Compute(&req);
               navPath_.clear();
               navigation::zd_PathPoint pt;
               for (bool ok = path->zd_PointFirst(&pt); ok; ok = path->zd_PointNext(&pt)) navPath_.push_back(pt.pos);
               console_.printf(Level::Info, "nav_path: code %d, %zu points, %.3f m", code, navPath_.size(), path->zd_LengthGet());
               path->zd_Release();
               navHanded_ = false;
               link_.renderer->debugSettings().navMesh = true;
               showNavigation(navPath_);
           }});
    r.add({"pick", "[x y]",
           "Lists every draw at that pixel of the frame (the window's pixels from the top left; its centre by default): the "
           "nearest opaque surface, the transparent draws in front, the particles (ZD_PICK)",
           0, [this](const Args& a) {
               PendingPick p;
               p.wanted = true;
               if (a.size() >= 2) {
                   p.x = std::atoi(a[0].c_str());
                   p.y = std::atoi(a[1].c_str());
               }
               if (console_.launch().offscreen) {  // the render's last frame picks it (ZD_PICK)
                   if (p.x < 0) {
                       console_.print(Level::Warn, "pick: offscreen, give the pixel (pick x y)");
                       return;
                   }
                   setenv("ZD_PICK", (std::to_string(p.x) + "," + std::to_string(p.y)).c_str(), 1);
                   console_.printf(Level::Info, "pick: after the render's last frame (ZD_PICK=%d,%d)", p.x, p.y);
                   return;
               }
               pick_ = p;
           }});
    r.add({"probe", "<x y z>", "The instances whose world bounds contain the point, with their mesh and lightmap (ZD_PROBE)", 0,
           [this](const Args& a) {
               core::Vec3 p;
               size_t at = 0;
               if (!readPoint(a, at, p) || !link_.scene || !link_.assets || !link_.library) {
                   console_.print(Level::Warn, "probe x y z");
                   return;
               }
               size_t n = 0;
               for (const auto& inst : link_.scene->instances) {
                   auto mesh = link_.assets->mesh(inst.meshKey);
                   if (!mesh) continue;
                   core::Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
                   for (int i = 0; i < 8; i++) {
                       const core::Vec3 c{(i & 1) ? mesh->render.boundsMax.x : mesh->render.boundsMin.x,
                                          (i & 2) ? mesh->render.boundsMax.y : mesh->render.boundsMin.y,
                                          (i & 4) ? mesh->render.boundsMax.z : mesh->render.boundsMin.z};
                       const core::Vec3 w = inst.transform.transformPoint(c);
                       lo = {std::min(lo.x, w.x), std::min(lo.y, w.y), std::min(lo.z, w.z)};
                       hi = {std::max(hi.x, w.x), std::max(hi.y, w.y), std::max(hi.z, w.z)};
                   }
                   const f32 e = 0.05f;  // flat meshes
                   if (p.x < lo.x - e || p.y < lo.y - e || p.z < lo.z - e || p.x > hi.x + e || p.y > hi.y + e || p.z > hi.z + e)
                       continue;
                   n++;
                   console_.printf(Level::Info, "%s (%s), lightmap %s, bounds %.1f %.1f %.1f .. %.1f %.1f %.1f",
                                   link_.library->nameOf(inst.objectKey).c_str(), link_.library->nameOf(inst.meshKey).c_str(),
                                   inst.lightmapKey ? link_.library->nameOf(inst.lightmapKey).c_str() : "none", lo.x, lo.y, lo.z,
                                   hi.x, hi.y, hi.z);
               }
               console_.printf(Level::Info, "probe %.2f %.2f %.2f: %zu instances", p.x, p.y, p.z, n);
           }});
    r.add({"screenshot", "[file]",
           "Saves the next frame as displayed, without the console's window (out/screenshots/<date-time>.png by default)",
           kNotKept | kLiveOnly, [this](const Args& a) {
               if (console_.launch().offscreen) {
                   console_.print(Level::Warn, "screenshot: the live window's (an offscreen run writes --screenshot)");
                   return;
               }
               std::string path;
               if (!a.empty()) {
                   path = a[0];
               } else {
                   char stamp[32];
                   const std::time_t now = std::time(nullptr);
                   std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", std::localtime(&now));
                   path = std::string("out/screenshots/") + stamp + ".png";
               }
               if (std::filesystem::path(path).extension().empty()) path += ".png";
               std::error_code ec;
               const std::filesystem::path abs = std::filesystem::absolute(path);
               std::filesystem::create_directories(abs.parent_path(), ec);
               screenshot_ = abs.string();
           }});
}

RenderCommands::PendingPick RenderCommands::takePick() { return std::exchange(pick_, PendingPick{}); }

std::string RenderCommands::takeScreenshot() { return std::exchange(screenshot_, std::string()); }

}  // namespace devconsole
