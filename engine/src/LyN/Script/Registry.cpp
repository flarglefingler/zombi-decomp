#include "Script/Registry.h"

#include "Camera/CameraModifier.h"
#include "K3D/MaterialAnimation/MaterialAnimationProjector.h"
#include "K3D/Visual/VisualModifier.h"
#include "Math/MathNatives.h"
#include "Objects/ObjectNatives.h"
#include "Script/ScriptNatives.h"
#include "Sound/SoundNatives.h"
#include "Strings/StringNatives.h"
#include "Time/Time.h"
#include "Particles/ParticleModifier.h"
#include "World/WorldNatives.h"

namespace LyN::Script {

void Registry::add(u32 word, Native native) { natives_[word] = std::move(native); }

const Native* Registry::find(u32 word) const {
    const auto found = natives_.find(word);
    return found == natives_.end() ? nullptr : &found->second;
}

const Registry& natives() {
    static const Registry table = [] {
        Registry r;

        // 0x657520's natives
        LyN::Script::scrRegister(r);
        LyN::Time::scrRegister(r);
        LyN::Strings::scrRegister(r);
        LyN::Math::scrRegister(r);
        LyN::Camera::scrRegister(r);

        // 0xB7E6E0's AI native wrappers
        LyN::Objects::scrRegister(r);
        LyN::World::scrRegister(r);

        // the components' interfaces: visual 3 (0x7D7630), particles 10 (0x7EEA90), sound kits
        // 22 (0x80CDC0)
        LyN::K3D::visScrRegister(r);
        LyN::K3D::matAnimScrRegister(r);
        LyN::Particles::scrRegister(r);
        LyN::Sound::scrRegister(r);

        return r;
    }();

    return table;
}

}  // namespace LyN::Script
