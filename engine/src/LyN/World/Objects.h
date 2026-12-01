#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "AiNative/UniverseConfig.h"
#include "BigFile/Archive.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "K3D/EffectModifier.h"
#include "K3D/GpuSprite/SpritePack.h"
#include "Events/EventModifier.h"
#include "K3D/Scene.h"
#include "Objects/GameObject.h"
#include "World/ObjectLists.h"

namespace LyN::AiNative {
class ClassRegistrator;
}
namespace LyN::CollisionObject {
class World;
}
namespace LyN::UserManager {
class UserManager;
}
namespace LyN::Particles {
class EmitterDefs;
struct ParticleItem;
}  // namespace LyN::Particles
namespace LyN::Sound {
class System;
}
namespace LyN::Navigation {
class EditorImplementation;
}
namespace LyN::K3D {
class RenderParamsManager;
}

// The world's game objects at run time: the models loaded by key (templates the gamecode copies,
// which the object pass doesn't run) and the objects in the world, which it runs by apply rank
// (0x601010), followed by the old-transform pass (0x610BE0) and, before the frame renders, the
// flush of the objects' changes (0x610AE0). For now it holds the player's objects (the kit's
// managers, the player's copies, the torch); the level's objects are still the scene's
// (K3D/Scene.h).
namespace LyN::World {

class WorldCallbacks;
class ObjectsCheck;

class Objects {
public:
    // The flag bits the world's parts share (wave 5.6a; each part used to spell them as literals).
    //
    // The world's flags (PTR_DAT_00D32724 +8): the pauses of level 0 and level 1 (WOR_PauseApply /
    // WOR_UnPauseApply: 0x601720, 0x6021F0; the physics' step stops with either: 0x647610).
    static constexpr u32 kWorldPausedLevel0 = 0x1000u;
    static constexpr u32 kWorldPausedLevel1 = 0x2000u;
    static constexpr u32 kWorldPausedAny = 0x3000u;  // either pause

    // An object's run-time control bits (+0x14) that say it is not pausable by that level's pause, and the
    // run-time flags (+0x18) the pause gives it, which keep it out of the object pass (0x602FE0)
    static constexpr u32 kControlNotPausableLevel0 = 0x4000u;
    static constexpr u32 kControlNotPausableLevel1 = 0x8000u;
    static constexpr u32 kFlagPausedLevel0 = 0x100000u;
    static constexpr u32 kFlagPausedLevel1 = 0x200000u;

    // 0x40000: the object is active whatever its sectors (0x602FE0's sector test, sectorsActive); the file's
    // control flag 0x20000 gives it at load (0x632250)
    static constexpr u32 kControlActiveAnySector = 0x40000u;

    // The sector table's size: the activation counts of the sectors (activeSectors_). [I] Untraced; it is the
    // size the host's counters have always had
    static constexpr size_t kMaxSectors = 256;

    // The first token scrObjectWord hands out (a word that is no shipped key). [I, T108] chosen by the host
    static constexpr u32 kScrTokenBase = 0xF0000000u;

    // classes: the gamecode's classes, which the AI modifiers instantiate.
    Objects(const LyN::BigFile::Library& library, const LyN::AiNative::ClassRegistrator& classes);
    ~Objects();

    const LyN::BigFile::Library& library() const { return library_; }
    const LyN::AiNative::ClassRegistrator& classes() const { return classes_; }
    void setNavigationEditor(LyN::Navigation::EditorImplementation* editor) { navigationEditor_ = editor; }
    LyN::Navigation::EditorImplementation* navigationEditor() const { return navigationEditor_; }
    void setEventSound(LyN::Sound::System* sound) { eventSound_ = sound; }
    LyN::Sound::System* eventSound() const { return eventSound_; }

    // SLib's object events (0xC31AA0 cases 0xE .. 0x12, snd::System::ObjectEvent): the object is deleted (0xE), stops or
    // starts applying (0xF / 0x10: 0x630A10 from 0x632BA0), its sector goes inactive or active (0x11 / 0x12: 0x630A10
    // with the flag). The sets that follow the object are stopped or held by their flags (system_objects.cpp)
    void soundObjectEvent(u32 code, const LyN::Objects::GameObject& object) const;

    // The level's collision objects, which the DYNs collide with (null for none). The COBs of the
    // level objects the world runs follow them (CollisionObject/CollisionModifier.h).
    void setCollision(LyN::CollisionObject::World* world) { collision_ = world; }
    const LyN::CollisionObject::World* collision() const { return collision_; }

    // The loaded sectors, which the objects are placed in (0x63E1E0; null or empty: every object
    // is in sector 0).
    void setSectors(const LyN::K3D::SectorSystem* sectors) {
        sectors_ = sectors;
        activeSectors_.fill(0);
        sectorRefresh_ = true;
        childPlacements_.clear();  // (the children's kept sectors were placed in the old ones)
    }

    // The sector manager the objects' items register with (null: none)
    const LyN::K3D::SectorSystem* sectors() const { return sectors_; }

    // 0x602340 / 0x600E50: the actor's previous sector list is replaced after the spatial
    // query, with each old sector lowered and each new one and its active links raised.
    u32 sectorUpdateApply(Gear::Vec3 point, u32 max, u32* previous, u32 previousCount);
    bool sectorInactive(u16 sector) const { return sector >= activeSectors_.size() || activeSectors_[sector] == 0; }

    // 0x602FE0's sector test: an object with control flag 0x40000 (active whatever its sectors), in
    // none (count 0, or sector 0) or while no sectors are registered is in range; else when one of
    // its sectors has been raised (sector +0x244, ViD_SectoUpdateApply)
    bool sectorsActive(const LyN::K3D::SectorList& sectors, u32 control) const {
        if ((control & kControlActiveAnySector) || !sectors_ || sectors_->empty() || sectors.count == 0 ||
            sectors.sector[0] == 0)
            return true;
        for (u8 i = 0; i < sectors.count; i++)
            if (!sectorInactive(sectors.sector[i])) return true;

        return false;
    }

    // 0x602FE0's answer for an object, as the preparation pass (0x63B9C0) asks it before it calls an object's
    // modifiers' vt+0x3C (0x63D8B0): not dead (+0x18 & 0x300000), its sectors active (sectorsActive) and its
    // applied bit 0x400 without 0x20000000. The pass's own test (applies) also updates the inactive bit, which
    // the preparation leaves as the pass did (0x632E70). [I] The flag 0x4000000 without 0x400000 (a new copy not yet
    // in the world, which 0x602FE0 turns away) is the world's `destroyed` / `initPending` here.
    bool objectActive(const LyN::Objects::GameObject& o) const;

    // The listeners the object pass calls at its end (0x4632E0), null for none.
    void setUserManager(LyN::UserManager::UserManager* users) { users_ = users; }

    // The world's callbacks by event (world_callbacks.h), which a destroyed object's AI modifiers
    // leave (null for none).
    void setWorldCallbacks(WorldCallbacks* callbacks) { worldCallbacks_ = callbacks; }

    // A modifier an object's list dropped (OBJ::mdfCopiesRemove, 0x631100): as an object's
    // deletion treats its modifiers (a table's links undone and its shape copies destroyed, its
    // world callbacks and listeners told, its handle forgotten), deleted at the next flush.
    void modifierRelease(std::unique_ptr<LyN::Objects::Modifier> modifier);

    // A model object, loaded once from its .obj with its components; null (logged once) if it
    // can't be read.
    LyN::Objects::GameObject* model(u32 key);

    // A template world (a kit world the game clones from: _kit_VFX_characters, _kit_VFX_weapons):
    // its objects loaded as models, which the gamecode copies (OBJ_Duplicate). [I] The game loads
    // the kit worlds with every level state, their objects placed near the origin, neither applied
    // nor rendered (docs/formats/world.md); here they're the engine's models (docs/deviations.md
    // T42). Returns how many.
    size_t loadTemplateWorld(u32 worldKey);

    // An object loaded into the world from its .obj: its AI instances are created and
    // initialised. `world`: its world matrix (a hierarchy's child's is its father's composed with
    // its own), else the file's. Null (logged) if it can't be read.
    LyN::Objects::GameObject* load(u32 key, const Gear::Mat4* world = nullptr);

    // The level's objects with a gamecode instance whose class the gamecode registered, loaded
    // into the world. [I] The game's world runs every object of its worlds; the level's others are
    // still the scene's (K3D/Scene.h), and so are the ones whose class isn't implemented
    // (docs/deviations.md T22). A loaded object is placed in the sectors by its components' volume,
    // as the scene placed it; its collision objects are linked to the COB world's instances, which
    // follow it; its visuals stay the scene's draws, which follow it through placements(). Returns
    // how many were loaded.
    size_t loadLevel(const std::vector<LyN::K3D::SceneAiObject>& objects);

    // The level's objects with a zone and no gamecode instance (k3d::Scene::zoneObjects), taken in
    // as loadLevel takes its objects: their zones in the Zde world, where the gamecode's zone
    // queries meet them (the zombies' crawl zones: BunnyPuppet's 0x1008DA80). [I] The game's world
    // runs every object of its worlds (docs/deviations.md T22). Returns how many were taken in.
    size_t loadLevelZones(const std::vector<LyN::K3D::SceneAiObject>& objects);

    // Placed engine components without AI: automatic EVE tracks and GRP membership.
    size_t loadLevelComponents(const std::vector<LyN::K3D::SceneAiObject>& objects);

    // The level's objects whose MOTION component has a body that isn't static and that have no
    // gamecode instance (the props: packages, cones, carts, drums; keyframed shelves), taken in as
    // loadLevel takes its objects: their MOTION modifier makes its entity as it enters the world,
    // its write-back moves the object and the scene's draws follow it (placements()). [I] The game's
    // world runs every object of its worlds (docs/deviations.md T22, T51 (1)). Returns how many
    // were taken in.
    size_t loadLevelBodies(const std::vector<LyN::K3D::SceneAiObject>& objects);

    // The level's load as the exe's load step makes it (0x60EF60): the objects the loadLevel*
    // passes take in between levelLoadBegin and the walk are added to the world, in the passes'
    // order, without their init (0x60D560 -> 0x610030: the world's list and its apply rank's),
    // then the init walk initialises them in that order (0x601CF0 -> 0x601E90: an object's father
    // first, then its init 0x632250). A reference made during the adds (DAT_00DB9258 vt+0x28, the
    // loader's resource) adds nothing: levelObject hands back the object read, which enters the
    // world at its pass's turn, or, when no pass takes it, as the walk starts. levelInitStep starts
    // the walk at its first call and initialises one object; false once none is left, which ends
    // the load (the asynchronous commit's 5 ms slices); levelLoadEnd runs the walk to its end.
    void levelLoadBegin();
    bool levelInitStep();
    void levelLoadEnd();
    void levelInitFinish();

    // Every object the level placed (k3d::Scene::placedObjects), which levelObject takes in from.
    void setPlaced(const std::vector<LyN::K3D::SceneAiObject>* placed);

    // The objects the level state's load leaves in the loader's table (wor::loadedObjects), the only
    // ones a lookup by key finds (0xB88970); empty: not known (a world list's run), and every key is
    // found as before.
    void loadedObjectsSet(std::unordered_set<u32> keys) { loaded_ = std::move(keys); }

    // The loader's thread has made the next state's objects before the commit drops the old worlds' (0x60DE30,
    // 0x610FD0): both are in the table until the commit sets the new state's. Nothing is added to an unknown table
    void loadedObjectsAdd(const std::unordered_set<u32>& keys) {
        if (!loaded_.empty()) loaded_.insert(keys.begin(), keys.end());
    }

    // Session groups requested alongside the state (0x1019DB90 -> 0x610F30).
    // Keep them through state-only preloads; replace them when a request supplies its kits.
    void loadedKitObjectsSet(std::unordered_set<u32> keys) { loadedKits_ = std::move(keys); }

    // Whether the loader's table holds an object of that key (0xB92EE0 -> 0xB88A00): one of the level
    // state's (above), or one the world loaded from that file (load: a kit's), or any when not known.
    // ZD_LOG_UNLOADED=1 logs each key it doesn't hold, once.
    bool loaderHolds(u32 key) const;

    // The level's object of that key as the world runs it: one already taken in (or loaded from that
    // file by load(), not a copy: a kit's object), or the placed
    // object taken in now (as loadLevel takes its objects in: placed in the sectors as the scene
    // placed it, its COBs and visuals the scene's, which follow it); the model (model()) when the
    // level didn't place it and the loader holds it (loaderHolds: a kit world's object, which the
    // host loads as a model, T10, T42), else none, as the loader's lookup finds no object of a world
    // the state doesn't load (0xB88A00; the shelters' CineTXT_Rebirth, known-bugs.md #204). [I] The
    // game's world runs every object of its worlds and an object reference names the world's object;
    // here the world takes a level object in when the gamecode names it (a lock's commode, which its
    // door moves; docs/deviations.md T22). During the level load's adds, a placed object not added
    // yet is read and handed back without entering the world (levelLoadBegin).
    LyN::Objects::GameObject* levelObject(u32 key, bool model = true);

    // An object already in this world, without levelObject's on-demand placement/load.
    LyN::Objects::GameObject* loadedObject(u32 key) const;

    // SCR's 32-bit modifier handles retain the object instance, including copies with the
    // same resource key. A destroyed object's serial no longer resolves after the flush.
    LyN::Objects::GameObject* loadedObjectBySerial(u32 serial) const;

    // An SCR object word. ZOMBI.exe keeps a resolved object as its OBJ* in a 32-bit script word,
    // and the gamecode's raw-stock methods read and write the same words (0x1000B810 on a stock
    // field; Exec_ZombieInfoGet's 0x1023CE50 writes them). [I, T108] The host's objects get a
    // 32-bit token instead, never a shipped resource key, which keeps the live serial: a
    // destroyed object's token stops resolving. A word that is no token is the shipped key the
    // compiled code carries, resolved as OBJ_IsLoaded does (levelObject(key, false)).
    u32 scrObjectWord(const LyN::Objects::GameObject* object);
    LyN::Objects::GameObject* scrObject(u32 word);

    // 0x6CC520 / 0x6CC5F0: .obj m_ListFlagInit on the level's placed objects.
    size_t listCount(u32 list) const;
    LyN::Objects::GameObject* listObject(u32 list, size_t index);

    // An object the tools took into the world by its key (load: the kit's managers and the
    // GamePad's applications), not a copy and not destroyed; null without one (ai::EngineInterface's
    // kitObjectGet, docs/deviations.md T71)
    LyN::Objects::GameObject* kitObject(u32 key) const;

    // The level objects the world runs, for the renderer (Renderer::setObjectPlacements): each one's
    // matrix, sectors and the visuals that don't render, as the last flush left them. The list is the
    // world's own, kept between calls (its entries' vectors keep their capacity) and valid until the next
    // call; a hierarchy child's sectors are kept while its matrix doesn't change.
    const std::vector<LyN::K3D::ObjectPlacement>& placements() const;

    // Takes an object into the world (obj::GameObject::duplicate).
    LyN::Objects::GameObject* add(std::unique_ptr<LyN::Objects::GameObject> o);

    // A world's own modifiers (its .mdf list), the AI ones applied at start (header flag 1): their
    // instances made (the kit world _kit_interne's rabbids::AIManager, which runs the gamecode's
    // managers; the mission worlds' rabbids::MapOverwriter) and, with `init`, initialised. The object
    // pass applies them before the objects (0x601010 -> 0x6A21D0). Returns how many it took.
    // Every render-parameter block in the list is made too (rdp::Modifier: applied or not, by its
    // header, not counted in the return), registering with the render parameters (setRenderParams);
    // `renderParamsOnly` takes only those (the kit worlds', whose AI modifiers the tools load their own
    // way, T10).
    size_t loadWorldModifiers(u32 worldKey, bool init = true, bool renderParamsOnly = false);

    // K3D's render parameters (K3D/RenderParamsManager.h), which the worlds' blocks register with
    // (rdp::Modifier) in the prepare pass; none: they don't
    void setRenderParams(LyN::K3D::RenderParamsManager* manager) { renderParams_ = manager; }

    // An area change's unload of the worlds (0x610FD0) the new state doesn't name: the level objects
    // taken in from them destroyed (obj::GameObject::worldKey) and their own modifiers destroyed;
    // how many objects. [I] With them the copies they made, and those copies' copies
    // (obj::GameObject::maker), for the copies the loading's end deletes (0x601BC0); the session's
    // (the player's) stay (docs/deviations.md T80)
    size_t worldsDrop(const std::unordered_set<u32>& worlds);

    // How many copies the area changes' unloads destroyed with their makers (tools' logs)
    size_t copiesDropped() const { return copiesDropped_; }

    // [I] An area change's level built again (docs/deviations.md T80): its collision, sectors and placed
    // objects, the kept objects' COBs linked again and every object placed again
    void levelSet(LyN::CollisionObject::World* collision, const LyN::K3D::SectorSystem* sectors,
                  const std::vector<LyN::K3D::SceneAiObject>* placed);

    // The world modifiers loaded without their init, initialised now in the order they came in.
    // [I] The boot's load (0x610FA0) initialises the worlds' modifiers after the kits' and level's
    // objects are made: the AI manager's reset starts the game flow's session, which reaches the kit's
    // managers (docs/gameplay/flow/campaign.md 2)
    void worldModifiersInit();

    // The change a new placement hands the modifiers: bit 0x100 (registered again in the new sectors) with the render
    // state's 1
    static constexpr u32 kChangeSectorsMoved = 0x101u;

    // 0x63C690: the change `changes` handed to every object outside a group that isn't a table's shape, at once (the
    // area commit's 0x101 after the sectors are registered again)
    void changeHandToAll(u32 changes);

    // 0x6CC350: the worlds' own modifier of that class and ID, the worlds from the last one (each
    // world's 0x6A2900); null for none. [I] Only their AI modifiers are loaded (loadWorldModifiers)
    // and in one list: the last loaded first
    LyN::Objects::Modifier* worldModifierById(u32 type, i32 id) const;
    LyN::Objects::Modifier* worldModifierByIndex(u32 worldKey, u32 type, i32 index) const;
    LyN::Objects::Modifier* worldModifierByGlobalIndex(u32 type, i32 index) const;

    // WOR_CountGet (0x6B25F0: the world table's count, PTR_DAT_00D32724 +0x10) and WOR_MDFGetByIndex
    // (0x755AB0 -> 0x6A2980: world `world`'s Nth own modifier of the type). [I] The worlds are those
    // whose own modifiers were loaded, in that order (the exe's table holds every loaded world)
    size_t worldCount() const { return worldOrder_.size(); }
    LyN::Objects::Modifier* worldModifierAt(size_t world, u32 type, i32 index) const;
    bool worldModifierAlive(const LyN::Objects::Modifier* modifier) const;

    // The AI universe (the exe's ai::Manager +0x24, AiNative/UniverseConfig.h): the world's frame applies it
    // first in the object pass, whatever the pause (0x601010 -> 0x61DDA0 for the main world, +8 & 1)
    void setUniverse(LyN::Objects::Modifier* universe);

    // The pause (WOR_PauseApply / WOR_UnPauseApply, World/WorldNatives.h) of level 0 or 1: the world's
    // flags (PTR_DAT_00D32724 +8) 0x1000 / 0x2000, and each object of the world then pausable (not
    // its run-time control 0x4000 / 0x8000) gets its run-time flag 0x100000 / 0x200000, which keeps
    // it out of the object pass (0x602FE0); the physics' step stops (0x647610: +0x20 / +0x21,
    // 0x647E00). 0x601720, 0x6021F0. The sound system's pause (DAT_00D9CCAC vt+0x2C: 0 / 2 pause,
    // 1 / 3 resume its level 0 / 1, docs/formats/sound.md, The world's pause) through setSoundPause.
    void pauseApply(i32 level);
    void unpauseApply(i32 level);

    // The sound system's pause (DAT_00D9CCAC vt+0x2C's code), its reset at the world's reinit
    // (0x601880 -> 0x5C0D60) and the scene's sound kits' and fields' reinit, which the objects'
    // (0x601CF0) runs as their modifiers' vt+0x1C (the engine keeps them in its sound world,
    // Sound/SoundWorld.h); none without sound
    void setSoundPause(std::function<void(u32 code)> pause, std::function<void()> reinit,
                       std::function<void()> objectsReinit) {
        soundPause_ = std::move(pause);
        soundReinit_ = std::move(reinit);
        soundObjectsReinit_ = std::move(objectsReinit);
    }

    // The pause and unpause left to the end of the world's frame (+0x7608 / +0x760C): the level + 1,
    // 0 for none
    void pauseDeferredSet(i32 levelPlus1) { pauseDeferred_ = levelPlus1; }
    void unpauseDeferredSet(i32 levelPlus1) { unpauseDeferred_ = levelPlus1; }

    // WOR_PauseIsActive (0x6B3160): the world's flag of that level
    bool paused(i32 level) const { return (flags_ & (level == 0 ? kWorldPausedLevel0 : kWorldPausedLevel1)) != 0; }

    // The physics' step paused (its +0x20 or +0x21, which the pauses set with the world's flags)
    bool physicsPaused() const { return (flags_ & kWorldPausedAny) != 0; }

    // WOR_Reinit (0x6B3650): the world's reinit asked for (+0x7600), done at the frame's end
    void reinitRequest() { reinit_ = true; }

    // The end of the world's frame (0x603290's last steps): the deferred pause (+0x7608) and unpause
    // (+0x760C), then the reinit (0x601880(0)): the script module's resets (0x618D10,
    // Script/ScriptModifier.h), the world's flags' pauses cleared (+8 & ~0x3000),
    // then every world's own modifiers' vt+0x1C, then their vt+0xCC (0x6A2870, 0x6A3030). [I] The
    // rest of 0x601880 (the objects' reinit, 0x6A2FC0 -> 0x6E9680; the engine's resets) isn't
    // mirrored: the objects keep their load's init (docs/deviations.md)
    void worldFrameEnd();

    // The object pass (0x601010): every object in the world by apply rank (in the order they
    // came in, within a rank), each applying its modifiers (obj::GameObject::apply); then the
    // listeners of flag 0x2000 (0x4632E0).
    void pass(f32 dt, bool loadingSession);

    // After the passes (0x610BE0): every object's old transform becomes its current one, which
    // the next DYN apply sweeps from.
    void endFrame();

    // Before the frame renders (0x63BC00 -> 0x63B910 -> 0x63B9C0), before the flush: the visible
    // objects' modifiers get their vt+0x3C (obj::Modifier::prepare); then the listeners of event
    // 0x1000000 (0x463950: the views manager's views).
    void prepare();

    // An object's change (+0x6C: 2 its matrix, 1 its render state, 4 its volume), queued for the
    // flush (0x62F3F0 -> 0x60CEB0).
    void changed(LyN::Objects::GameObject& o, u32 flags);

    // Before the frame renders (0x63BC00 -> 0x610AE0): each changed object hands its modifiers the
    // changes but the render state's (0x63DB30), is placed in its sectors again when its matrix,
    // render state or volume changed (0x63E1E0), then hands them the render state's.
    void flush();

    // Ours (co-op, docs/after-finishing/coop.md 12, C5): a function told of each level object (not a copy) whose matrix
    // changed, at the flush, before it is placed; the host's session sends them to the guests
    using MatrixObserver = std::function<void(const LyN::Objects::GameObject&)>;
    void matrixObserverSet(MatrixObserver observer) { matrixObserver_ = std::move(observer); }

    // The frame's tail (0x603290 -> 0x6014C0, after the frame's draw): the deletion queue. Each object destroyed
    // (destroy, unload) is visited: the first visit of one destroyed with a countdown takes one off, the visit that
    // finds none deletes it (deleteObject), so an object destroyed in a frame is deleted at the end of the next
    // one. The walk reads the queue's size as it goes (the deletions' callbacks queue more) and keeps no wall-clock
    // budget (docs/deviations.md T27).
    void deletionRun();

    // Every destroyed object deleted at once, queued or not (the sweep of a reinit, 0x601BC0 -> 0x6311A0, and the
    // world's teardown), the queue then empty (0x601880 clears +0x4190)
    void deleteDestroyed();

    // The lists below are built from the world's per-kind lists of its modifiers (World/ObjectLists.h) into
    // vectors the world keeps between calls, valid until the next call of the same list: a caller that wants
    // to keep one copies it.
    //
    // The light items registered by the objects' light modifiers (K3D/LightModifier.h), in object
    // order. [I] The view collects them sector by sector (0x4A93C0); these objects are all in
    // sector 0 so far.
    const std::vector<LyN::K3D::LightItem>& lightItems() const;

    // The visual items registered by the objects' visual modifiers (K3D/Visual/VisualModifier.h), in
    // object order, with this frame's skin palettes: the first-person body's parts.
    const std::vector<LyN::K3D::VisualItem>& visualItems() const;

    // Those a view takes: the items whose viewport bits (OBJ_SetViewportVisibility) have every bit of
    // `required` and none of `excluded` (0x47D820's render-instance test), without making the others'.
    const std::vector<LyN::K3D::VisualItem>& visualItems(u32 required, u32 excluded) const;

    // The particle systems registered by the objects' PAR modifiers (Particles/ParticleModifier.h), in object order:
    // the effects the gamecode duplicated.
    const std::vector<LyN::Particles::ParticleItem>& particleItems() const;
    const std::vector<LyN::K3D::TrailItem>& trailItems() const;
    const std::vector<const LyN::K3D::EffectModifier*>& effectItems() const;
    const std::vector<LyN::Events::EventVideoFrame>& eventVideoFrames() const;

    // [I] The K3D render's update of the objects' registered items (obj::Modifier::renderUpdate:
    // the particle systems' steps, 0x538420; the material animations' layers, 0x529FF0 -> 0x52A470),
    // once a frame after the flush, with the frame's dt; first the render list's material-animation
    // messages the frame posted (0xB60CF0 at the render's start, K3D/MaterialAnimation/MaterialAnimation.h).
    void renderUpdate(f32 dt, Gear::Vec3 viewBackward);

    // The render list the MATANIM natives post to (K3D/MaterialAnimation/MaterialAnimation.h)
    LyN::K3D::MatAnimCommands& matAnimCommands() { return matAnimCommands_; }

    // The GPU sprite packs (the device's DAT_00D941D0, K3D/GpuSprite/SpritePack.h), which
    // the shape sprite generators fill in renderUpdate and which advance by its dt after them
    LyN::K3D::SpritePackManager& spritePacks() { return spritePacks_; }
    const LyN::K3D::SpritePackManager& spritePacks() const { return spritePacks_; }

    // The run-time modifiers' resources, loaded once by key (the resource manager's): the assets
    // (curves, material lists) and the particles' emitter definitions.
    LyN::K3D::Assets& assets();
    LyN::Particles::EmitterDefs& emitterDefs();

    // The .crv curves the scripts and the gamecode name by key, each loaded once and shared: the
    // SCR's MTH_FloatCurve natives (which set a curve's marker in it, 0x64F790) and the gamecode's
    // reflection curves (ai::Engine::curveGet)
    LyN::AiNative::Curves& curves() { return curves_; }

    // The objects in the world, in the order they came in (the physics queries' stand-in reads the
    // run-time objects' MOTION bodies, Physics/Queries.h)
    const std::vector<std::unique_ptr<LyN::Objects::GameObject>>& all() const { return objects_; }

    // An object's modifier list changed (obj::GameObject::modifierInsert, mdfCopiesRemove): the per-kind
    // lists (World/ObjectLists.h) are built again at the next sweep
    void modifiersChanged() { lists_.invalidate(); }

    // 0x632A60(1): the object is destroyed (OBJ_DestroyRequest's copy; a table's shape objects when the shape
    // changes) and queued; the deletion queue deletes it at its second visit (deletionRun), at the end of the
    // next frame. Its reference (OBJ_ObjRefGet) resolves to null from now on.
    void destroy(LyN::Objects::GameObject& o);

    // The exe's direct deletions (0x6311A0 from the world's unload 0x6A23C0, a table's teardown 0x6A0AA0, the
    // load's abandon paths): the object is destroyed as destroy does and deleted at the first visit of the next
    // deletionRun. [I] The exe deletes at the call; the engine's passes and callbacks hold pointers to the objects
    // that are running, so the deletion waits for the frame's tail.
    void unload(LyN::Objects::GameObject& o);

    // A new reference to the object (obj::GameObject::ref), kept for the world's life.
    LyN::Objects::ObjectRef* refMake(LyN::Objects::GameObject& o);

    // The world's end: its objects, models and world modifiers destroyed (their modifiers' and
    // gamecode instances' destructors run while the engine's interfaces still exist)
    void clear();

    // Host lifetime index: a DLL trigger may retain a modifier handle across
    // an area unload. Its model lookup must return null once that modifier is
    // deleted (0x102FE8D0 / ai::EngineInterface vt+0x1C).
    void modifierTrack(const LyN::Objects::Modifier* modifier);
    void modifierForget(const LyN::Objects::Modifier* modifier);
    bool modifierHandleLive(const MDF* handle) const;

private:
    std::unique_ptr<LyN::Objects::GameObject> read(u32 key, bool inWorld);

    // An object read into the world: at `world` (else its file's matrix), `prepare` run on it, placed,
    // added, its modifiers entering the world and initialised.
    // `deferInit`: added for the level load's init walk instead (levelLoadBegin).
    LyN::Objects::GameObject* enter(std::unique_ptr<LyN::Objects::GameObject> o, const Gear::Mat4* world,
                                    const std::function<void(LyN::Objects::GameObject&)>& prepare = {},
                                    bool deferInit = false);

    // The object's init (0x632250's part here): its modifiers', its rendered bit, its first changes.
    void initialise(LyN::Objects::GameObject& o, bool deferInit = false);

    // A level object taken into the world (loadLevel, levelObject): read (or the one levelObject
    // read before its turn), at its scene transform and volume, its COBs linked to the COB world's
    // instances, its visuals the scene's draws; during the level load's adds, its init left for the
    // walk; null (logged) if it can't be read.
    LyN::Objects::GameObject* takeIn(const LyN::K3D::SceneAiObject& so);

    // A placed object named during the level load's adds: read, at its scene transform, not in the
    // world (null, logged once, if it can't be read).
    LyN::Objects::GameObject* readAhead(const LyN::K3D::SceneAiObject& so);

    // 0x601E90's order: an object's father (still waiting) first, then the object.
    void levelInit(LyN::Objects::GameObject& o);

    // 0x63E1E0; `changes`: from the flush, which hands the modifiers 0x101 when the sectors changed.
    void place(LyN::Objects::GameObject& o, bool changes = false) const;

    // 0x6311A0(o, 0, 0): a destroyed object's deletion up to its leaving the lists: its callbacks, its table's links,
    // its listeners and its COB's pairs; the lists themselves are erased by deletedErase
    void deleteObject(LyN::Objects::GameObject& o);

    // The objects deleteObject ran for, out of the world's lists and freed (the exe frees each at its own turn)
    void deletedErase(const std::vector<const LyN::Objects::GameObject*>& deleted);

    // The visual items of the shown visuals, into `out`, kept between calls; `filtered`: only the items a view with
    // those viewport masks takes
    void visualItemsInto(std::vector<LyN::K3D::VisualItem>& out, bool filtered, u32 required, u32 excluded) const;

    // A hierarchy child's matrix in its father's (a level object not run by the world follows its father as the
    // scene's draw does): the father's own, or his father's by the scene's file hierarchy; none for a loop or a
    // missing father. Kept for the call placements() is making (hierarchySlots_)
    std::optional<Gear::Mat4> hierarchyWorld(const LyN::K3D::SceneAiObject& child) const;
    friend class ObjectsCheck;

    const LyN::BigFile::Library& library_;
    LyN::Navigation::EditorImplementation* navigationEditor_ = nullptr;
    LyN::Sound::System* eventSound_ = nullptr;
    const LyN::AiNative::ClassRegistrator& classes_;
    LyN::AiNative::Curves curves_;

    // (before the objects: their render instances take their messages out of it when they go)
    LyN::K3D::MatAnimCommands matAnimCommands_;
    LyN::K3D::SpritePackManager spritePacks_;
    LyN::CollisionObject::World* collision_ = nullptr;
    const LyN::K3D::SectorSystem* sectors_ = nullptr;
    std::array<i32, kMaxSectors> activeSectors_{};

    // A host level rebuild replaces the sector table while the actor retains its previous
    // list. Reapply that list at its next ViD_SectoUpdateApply even when the indices agree.
    bool sectorRefresh_ = false;
    std::vector<LyN::Objects::GameObject*> level_;  // the level objects loadLevel and levelObject took in

    // pass(): the objects by apply rank (the world's lists, 0x601010); the vectors keep their storage between passes
    struct PassEntry {
        LyN::Objects::GameObject* object;
        bool applied;  // applied at the pass's start, or made during it
    };

    std::vector<std::vector<PassEntry>> passLists_;

    // The per-kind lists of the objects' modifiers (object_lists.h), and what the sweeps build into: kept between
    // calls so that a frame in which nothing changed allocates nothing
    mutable ObjectLists lists_;
    mutable std::vector<LyN::K3D::ObjectPlacement> placements_;
    mutable std::vector<LyN::K3D::LightItem> lightItems_;
    mutable std::vector<LyN::K3D::VisualItem> visualItems_, visualItemsView_;
    mutable std::vector<LyN::Particles::ParticleItem> particleItems_;
    mutable std::vector<LyN::K3D::TrailItem> trailItems_;
    mutable std::vector<const LyN::K3D::EffectModifier*> effectItems_;
    mutable std::vector<LyN::Events::EventVideoFrame> eventVideoFrames_;

    // placements(): a placed object's hierarchy matrix is worked out once a call (its slot is the placed index of its
    // key, placedIndex_; a stamp tells this call's), and a child's sectors are kept while its matrix is the same
    struct HierarchySlot {
        u32 stamp = 0;
        bool visiting = false;
        std::optional<Gear::Mat4> world;
    };

    mutable std::vector<HierarchySlot> hierarchySlots_;
    mutable u32 hierarchyStamp_ = 0;
    struct ChildPlacement {
        bool valid = false;
        Gear::Mat4 world;
        LyN::K3D::SectorList sectors;
    };

    mutable std::vector<ChildPlacement> childPlacements_;  // by placed index
    std::vector<LyN::K3D::ObjectPlacement> gone_;  // the level objects destroyed: their scene draws, hidden
    const std::vector<LyN::K3D::SceneAiObject>* placed_ = nullptr;
    std::unordered_map<u32, size_t> placedIndex_;  // placed_'s first entry of each key, built once
    std::vector<size_t> placedChildren_;  // only hierarchy members need their scene matrix updated
    std::unordered_set<u32> loadedKits_;
    std::unordered_set<u32> loaded_;  // loadedObjectsSet's: the loader's objects (empty: not known)
    mutable std::unordered_set<u32> unloadedLogged_;  // ZD_LOG_UNLOADED's keys, once each
    void linkLevelHierarchy();

    // The level load (levelLoadBegin): its adds, then its init walk
    enum class LevelLoad { None, Adding, Initialising };
    LevelLoad levelLoad_ = LevelLoad::None;

    // The placed objects levelObject read during the adds, until they enter the world (null: unreadable)
    std::unordered_map<u32, std::unique_ptr<LyN::Objects::GameObject>> levelAhead_;
    std::vector<u32> levelInits_;  // the walk: the added objects' serials, in their order
    size_t levelInitAt_ = 0;
    LyN::UserManager::UserManager* users_ = nullptr;
    WorldCallbacks* worldCallbacks_ = nullptr;
    std::unordered_map<u32, std::unique_ptr<LyN::Objects::GameObject>> models_;  // null: failed
    std::unordered_set<const LyN::Objects::Modifier*> modifierHandles_;
    std::vector<std::unique_ptr<LyN::Objects::Modifier>> releasedModifiers_;  // modifierRelease's, until the flush
    std::vector<std::unique_ptr<LyN::Objects::GameObject>> objects_;
    std::vector<std::unique_ptr<LyN::Objects::Modifier>> worldModifiers_;  // the worlds' own (each world's +0x58 list)
    std::vector<u64> levelInitFinishes_;
    std::vector<LyN::Objects::Modifier*> worldModifiersPending_;  // loaded without their init (worldModifiersInit)
    std::vector<u32> worldOrder_;  // the worlds whose own modifiers were loaded (worldCount)
    std::unordered_set<u32> renderParamsWorlds_;  // the worlds whose render-parameter blocks were made
    LyN::K3D::RenderParamsManager* renderParams_ = nullptr;
    LyN::Objects::Modifier* universe_ = nullptr;
    u32 flags_ = 0;  // PTR_DAT_00D32724 +8: the pauses (0x1000, 0x2000)

    std::function<void(u32)> soundPause_;
    std::function<void()> soundReinit_;
    std::function<void()> soundObjectsReinit_;
    i32 pauseDeferred_ = 0;  // +0x7608: the level + 1
    i32 unpauseDeferred_ = 0;  // +0x760C
    bool reinit_ = false;  // +0x7600
    u32 serial_ = 0;  // the last object's obj::GameObject::serial
    std::unordered_map<u32, LyN::Objects::GameObject*> serialObjects_;
    u32 nextScrToken_ = kScrTokenBase;  // scrObjectWord's tokens
    std::unordered_map<u32, u32> scrTokenSerials_;  // token -> live object serial
    std::unordered_map<u32, u32> scrSerialTokens_;  // serial -> token
    u32 applying_ = 0;  // the object being applied in the pass (its serial), 0 none
    size_t copiesDropped_ = 0;
    std::vector<LyN::Objects::GameObject*> changed_;  // the world's list at +0x483C
    MatrixObserver matrixObserver_;  // ours: the co-op session's
    std::vector<LyN::Objects::GameObject*> destroyQueue_;  // the deletion queue (+0x418C, count +0x4190)
    std::unordered_set<u32> failedComponents_;  // logged once
    std::vector<std::unique_ptr<LyN::Objects::ObjectRef>> refs_;
    std::unique_ptr<LyN::K3D::Assets> assets_;
    std::unique_ptr<LyN::Particles::EmitterDefs> emitterDefs_;
};

}  // namespace LyN::World
