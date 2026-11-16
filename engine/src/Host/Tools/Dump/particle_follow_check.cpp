#include "particle_follow_check.h"

#include <cmath>
#include <cstdio>

#include "Particles/ParticleSystem.h"

namespace tools {

int particleFollowCheck() {
    // 0x4E6FD0: the 0x1000-only branch follows translation without rotating velocity.
    // Move and turn a live emitter, comparing against an otherwise identical stationary one.
    for (u32 flags : {0u, 0x1000u}) {
        auto def = std::make_shared<vfx::EmitterDef>();
        def->parFlags = flags;
        def->phases.emplace_back();
        def->phases[0].timeMin = def->phases[0].timeMax = 10;
        vfx::ParticleSystem stationary;
        vfx::Emitter emitter;
        emitter.def = def;
        emitter.element.flags = vfx::ElementFlags::kUpdated | vfx::ElementFlags::kFollowObject;
        emitter.matrix = emitter.steppedMatrix = core::Mat4::identity();
        emitter.state = 1;
        vfx::Particle particle;
        particle.fresh = false;
        particle.pos = {1, 2, 3};
        particle.vel = {0.2f, 0.3f, 0.4f};
        particle.remaining = 10;
        particle.invLife = 0.1f;
        emitter.particles.push_back(particle);
        stationary.emitters.push_back(emitter);
        vfx::ParticleSystem moved = stationary;
        core::Mat4 transform = core::Mat4::identity();
        transform.m[0] = transform.m[5] = 0;
        transform.m[1] = 1;
        transform.m[4] = -1;
        transform.m[12] = 10;
        transform.m[13] = 20;
        transform.m[14] = 30;
        vfx::systemPlace(moved, transform);
        vfx::systemStep(stationary, 1.0f / 60.0f);
        vfx::systemStep(moved, 1.0f / 60.0f);
        const auto& a = stationary.emitters[0].particles.at(0);
        const auto& b = moved.emitters[0].particles.at(0);
        const core::Vec3 delta = b.pos - a.pos;
        const core::Vec3 expected = flags ? core::Vec3{10, 20, 30} : core::Vec3{};

        if (core::length(delta - expected) > 1e-5f || core::length(b.vel - a.vel) > 1e-6f) {
            std::fprintf(stderr, "FAIL particle follow %X: displacement %.6f %.6f %.6f\n", flags, delta.x, delta.y,
                         delta.z);
            return 1;
        }
    }

    std::puts("ok  PAM 0x1000 carries existing particles by emitter translation without turning velocity");
    std::puts("ok  particles without follow flags remain in world space");
    return 0;
}

}  // namespace tools
