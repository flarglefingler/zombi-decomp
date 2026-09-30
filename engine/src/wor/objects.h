#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "big/archive.h"
#include "obj/game_object.h"

namespace ai {
class ClassRegistrator;
}
namespace cob {
class World;
}

// The world's game objects at run time: the models loaded by key (templates the gamecode copies,
// which the object pass doesn't run) and the objects in the world, which it runs by apply rank
// (0x601010), followed by the old-transform pass (0x610BE0). For now it holds the player's
// objects (the kit's managers, the player's copies); the level's objects are still the scene's
// (k3d/scene.h).
namespace wor {

class Objects {
public:
    // classes: the gamecode's classes, which the AI modifiers instantiate.
    Objects(const big::Library& library, const ai::ClassRegistrator& classes)
        : library_(library), classes_(classes) {}
    ~Objects();

    const big::Library& library() const { return library_; }
    const ai::ClassRegistrator& classes() const { return classes_; }
    // The level's collision objects, which the DYNs collide with (null for none).
    void setCollision(const cob::World* world) { collision_ = world; }
    const cob::World* collision() const { return collision_; }

    // A model object, loaded once from its .obj with its components; null (logged once) if it
    // can't be read.
    obj::GameObject* model(u32 key);
    // An object loaded into the world from its .obj: its AI instances are created and
    // initialised. Null (logged) if it can't be read.
    obj::GameObject* load(u32 key);
    // Takes an object into the world (obj::GameObject::duplicate).
    obj::GameObject* add(std::unique_ptr<obj::GameObject> o);

    // The object pass (0x601010): every object in the world by apply rank (in the order they
    // came in, within a rank), each applying its modifiers (obj::GameObject::apply).
    void pass(f32 dt);
    // After the passes (0x610BE0): every object's old transform becomes its current one, which
    // the next DYN apply sweeps from.
    void endFrame();

private:
    std::unique_ptr<obj::GameObject> read(u32 key, bool inWorld);

    const big::Library& library_;
    const ai::ClassRegistrator& classes_;
    const cob::World* collision_ = nullptr;
    std::unordered_map<u32, std::unique_ptr<obj::GameObject>> models_;  // null: failed
    std::vector<std::unique_ptr<obj::GameObject>> objects_;
};

}  // namespace wor
