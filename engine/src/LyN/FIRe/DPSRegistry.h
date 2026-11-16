#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Gear/Core/Types.h"

// FIRe's registry of display objects by their _fireDPSId (docs/formats/fire.md 3, 8.5): a movie
// instance's entries (its +0x10C count, +0x110 pairs of the name's hash and the entry, 0xAC3610).
// A script setting a clip's _fireDPSId (0xAFDFB0 case 0x18 -> 0xC3A150) finds or makes the
// name's entry and puts the clip in it (0xAC3470: the entry's previous object unlinked, the clip
// linked back to it); the interface's movie elements are entries found or made by name
// (vt+0x58 -> 0x628A90 -> 0x70D110 -> 0xAB3B00 -> 0xAC3610 with "create"), so the gamecode can
// make an element before the movie's script registers its clip. An element is valid while its
// entry holds a clip (0xAB41E0).
namespace LyN::FIRe {

class DisplayObject;

class DpsRegistry {
public:
    struct Entry {
        std::string name;
        DisplayObject* object = nullptr;  // +0x18
    };

    DpsRegistry() = default;
    ~DpsRegistry();
    DpsRegistry(const DpsRegistry&) = delete;
    DpsRegistry& operator=(const DpsRegistry&) = delete;

    // 0xAC3610: the name's entry; made when there's none and `create` (else null). [I] Entries
    // are found by the name itself where FIRe compares the name's hash (0xAB7530).
    Entry* entry(const std::string& name, bool create);

    // 0xC3A150 -> 0xAC3470: `object` registered under `name`
    void registerObject(const std::string& name, DisplayObject& object);

    // The object is gone (its destructor): out of its entry. [I] FIRe's unlink on destruction
    // isn't traced (the object's +0xA0 back link, 0xAD4E00).
    void forget(DisplayObject& object);

private:
    std::vector<std::unique_ptr<Entry>> entries_;  // stable: the movie elements point at them
};

}  // namespace LyN::FIRe
