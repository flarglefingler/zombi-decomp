#pragma once

#include <memory>
#include <string>
#include <vector>

#include "k3d/scene.h"
#include "zde/zone.h"
#include "snd/field.h"
#include "snd/kit.h"
#include "snd/smp.h"
#include "snd/system.h"

// The sound side of a loaded level: the sound kits (emitters, class 22) and sound fields
// (room ambience, class 23) of the scene's objects, run every frame against the listener,
// the way the engine runs them without gamecode:
//  - a kit's player (0x6E0240) only runs on objects applied at load (mu32_ControlFlags bit
//    0x4 -> Apply, 0x632287); play modes 3-6 start on their own, mode 1 when the listener
//    (standing in for the player) enters the kit's event zone; condition graphs (mode 2) and
//    later activations need gamecode and never fire here.
//  - a field (0x69DE00 -> 0x6DF5F0 area lookup, 0x6DE8F0 / 0x6DBDC0 per layer) plays the
//    ambience bank item of the area under the listener, and blends two areas' beds by the
//    listener's position inside a door (bind).
namespace snd {

class SoundWorld {
public:
    SoundWorld(System& system, const k3d::Scene& scene);
    ~SoundWorld();

    void update(f32 dt, const Listener& listener);
    // "Hall · reverb Hall" for the window title: the current areas of each field.
    std::string status() const;
    // Every emitter and field with what it will do (ZD_SND_LIST=1).
    void list() const;

    size_t emitterCount() const { return emitters_.size(); }
    size_t autoEmitters() const;
    size_t fieldCount() const { return fields_.size(); }

    struct Emitter;
    struct Field;

private:
    void updateEmitter(Emitter& e, f32 dt);
    void updateField(Field& f);
    bool playCondition(const Emitter& e) const;
    bool stopCondition(const Emitter& e) const;
    void playKit(Emitter& e);
    void stopKit(Emitter& e);

    System& system_;
    Listener listener_;
    std::vector<std::unique_ptr<Emitter>> emitters_;
    std::vector<std::unique_ptr<Field>> fields_;
};

}  // namespace snd
