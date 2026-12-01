#include "Tools/Dump/LightSetfCheck.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <strings.h>
#include <unordered_set>

#include "Gear/Types.h"
#include "K3D/LightModifier.h"
#include "K3D/Lights.h"
#include "Resource/ResourceContainer.h"

// LightSetfCheck (source): the keys of MDF_Setf / MDF_Getf on a light (0x7E8750 / 0x7E7730) and the clamps of the
// commands they queue (the render item's executor 0x508230), on the first shipped light of each type. The exe's
// type data offsets behind the keys: omni +0xC / +0x1C (100, 101), direct the same (150, 151; none of the 3,792
// shipped .lig is a direct light, so it is not probed), spot +0xC, +0x1C, +0x20, +0x24, +0x28, +0x2C, +0x30 (102 to
// 108), box direction +0x18, +0x1C, +0x20 (202 to 204: its shaft modulators, after t_Near and t_Far), a box or
// spheric environment +0 (302, 402: the twist), a spheric one +0x44 and +0x54 (400, 401), a sun +4, +8, +0xC (500 to
// 502).
// Specified in docs/formats/lighting.md (Lights of run-time objects).

namespace Host::Tools {

namespace {

using LyN::K3D::Light;
using LyN::K3D::LightModifier;
using LyN::K3D::LightType;

constexpr size_t kExtensionLength = 4;  // ".lig"

// The clamps' constants, as the exe holds them (K3D/LightModifier.cpp)
constexpr f32 kSpotRadiusGap = 0.01f;
constexpr f32 kSpotAngleLimit = 1.5607964f;
constexpr f32 kTwistLimit = 0.95f;

int failedExpectations = 0;

void expect(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok" : "FAIL", what.c_str());
    if (!ok) failedExpectations++;
}

std::string describe(const char* type, u64 key, f32 sent, f32 got, f32 wanted) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s: setf %llu %g reads back %g (the exe's clamp: %g)", type,
                  static_cast<unsigned long long>(key), sent, got, wanted);
    return text;
}

// setf, then getf: the value must be the clamp's
void setAndRead(LightModifier& modifier, const char* type, u64 key, f32 value, f32 wanted) {
    modifier.setf(key, value);
    const f32 got = modifier.getf(key);
    expect(got == wanted, describe(type, key, value, got, wanted));
}

void checkRadii(LightModifier& modifier, const char* type, u64 nearKey, u64 farKey) {
    // 0x50A160 / 0x50A120: near never over far, far never under near
    const f32 far0 = modifier.getf(farKey);
    setAndRead(modifier, type, nearKey, far0 + 5.0f, far0);
    setAndRead(modifier, type, farKey, far0 + 7.0f, far0 + 7.0f);
    setAndRead(modifier, type, nearKey, 1.0f, 1.0f);
    setAndRead(modifier, type, farKey, 0.5f, 1.0f);
}

void checkOmni(LightModifier& modifier) { checkRadii(modifier, "omni", 100, 101); }

void checkSpot(LightModifier& modifier) {
    // 0x50AB40: at least 0.01, 0.01 under the far; 0x50AA90: 0.01 over the near
    setAndRead(modifier, "spot", 103, 50.0f, 50.0f);
    setAndRead(modifier, "spot", 102, -3.0f, kSpotRadiusGap);
    setAndRead(modifier, "spot", 103, 0.0f, kSpotRadiusGap + kSpotRadiusGap);
    setAndRead(modifier, "spot", 102, 100.0f, (kSpotRadiusGap + kSpotRadiusGap) - kSpotRadiusGap);

    // 0x50A800 / 0x50A730: the angles keep 0.01 apart, the little one at least 0.01, both under 1.5607964
    setAndRead(modifier, "spot", 105, 9.0f, kSpotAngleLimit);
    setAndRead(modifier, "spot", 104, -1.0f, 0.01f);
    setAndRead(modifier, "spot", 104, 9.0f, kSpotAngleLimit);
    setAndRead(modifier, "spot", 105, 0.0f, kSpotAngleLimit);
    setAndRead(modifier, "spot", 104, 0.5f, 0.5f);
    setAndRead(modifier, "spot", 105, 0.25f, 0.5f + 0.01f);

    // 0xC2..0xC4: the shaft modulators, raw
    setAndRead(modifier, "spot", 106, 1.5f, 1.5f);
    setAndRead(modifier, "spot", 107, -2.5f, -2.5f);
    setAndRead(modifier, "spot", 108, 33.0f, 33.0f);
}

void checkBoxDir(LightModifier& modifier) {
    // 0xC7..0xC9: type data +0x18, +0x1C, +0x20, the shaft modulators; t_Far (+0xC) is not theirs
    const f32 farBefore = modifier.light().boxFar.x;
    setAndRead(modifier, "box direction", 202, 1.5f, 1.5f);
    setAndRead(modifier, "box direction", 203, 2.5f, 2.5f);
    setAndRead(modifier, "box direction", 204, 3.5f, 3.5f);
    expect(modifier.light().shaft[0] == 1.5f && modifier.light().shaft[1] == 2.5f &&
               modifier.light().shaft[2] == 3.5f && modifier.light().boxFar.x == farBefore,
           "box direction: keys 202 to 204 are the shaft modulators, t_Far is left alone");
}

void checkTwist(LightModifier& modifier, const char* type, u64 key) {
    // 0x50A380: 0 below 0, 0.95 above 0.95
    setAndRead(modifier, type, key, -1.0f, 0.0f);
    setAndRead(modifier, type, key, 2.0f, kTwistLimit);
    setAndRead(modifier, type, key, 0.5f, 0.5f);
}

void checkBoxEnv(LightModifier& modifier) { checkTwist(modifier, "box environment", 302); }

void checkSphericEnv(LightModifier& modifier) {
    // 0x50A610 / 0x50A5D0 (the +0x44 and +0x54 radii), 0x50A380
    checkRadii(modifier, "spheric environment", 400, 401);
    checkTwist(modifier, "spheric environment", 402);
}

void checkSun(LightModifier& modifier) {
    // 0x50AC70: 10..1000; 0x50ABA0: 0.2..0.5; 0x50AE10: raw
    setAndRead(modifier, "sun", 500, 1.0f, 10.0f);
    setAndRead(modifier, "sun", 500, 5000.0f, 1000.0f);
    setAndRead(modifier, "sun", 500, 300.0f, 300.0f);
    setAndRead(modifier, "sun", 501, 0.1f, 0.2f);
    setAndRead(modifier, "sun", 501, 9.0f, 0.5f);
    setAndRead(modifier, "sun", 501, 0.3f, 0.3f);
    setAndRead(modifier, "sun", 502, 12.5f, 12.5f);
}

}  // namespace

int lightSetfCheck(const LyN::BigFile::Library& library) {
    failedExpectations = 0;
    struct Probe {
        const char* name;
        void (*check)(LightModifier&);
    };

    const std::map<LightType, Probe> probes = {
        {LightType::Omni, {"omni", checkOmni}},
        {LightType::Spot, {"spot", checkSpot}},
        {LightType::BoxDir, {"box direction", checkBoxDir}},
        {LightType::BoxEnv, {"box environment", checkBoxEnv}},
        {LightType::SphericEnv, {"spheric environment", checkSphericEnv}},
        {LightType::Sun, {"sun", checkSun}},
    };

    std::map<LightType, std::unique_ptr<LightModifier>> firsts;
    std::unordered_set<u32> seenKeys;
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kExtensionLength ||
                strcasecmp(entry.name.c_str() + entry.name.size() - kExtensionLength, ".lig") != 0)
                continue;
            if (!seenKeys.insert(entry.key).second) continue;
            try {
                Light light = LyN::K3D::parseLight(LyN::Resource::Resource(archive->read(entry)));
                if (!probes.count(light.type) || firsts.count(light.type)) continue;
                firsts[light.type] =
                    std::make_unique<LightModifier>(entry.key, 0, std::make_shared<const Light>(light));
            } catch (const Gear::LoadError&) {
                // the parse check of --check-lights reports it
            }
        }
    }

    for (const auto& [type, probe] : probes) {
        auto found = firsts.find(type);
        expect(found != firsts.end(), std::string(probe.name) + ": a shipped light of the type to check");
        if (found != firsts.end()) probe.check(*found->second);
    }

    // A key of another type changes nothing (0x7E8750 tests the type before it queues the command)
    if (firsts.count(LightType::Omni)) {
        LightModifier& omni = *firsts[LightType::Omni];
        const f32 nearBefore = omni.getf(100);
        omni.setf(102, nearBefore + 9.0f);
        omni.setf(500, 3.0f);
        omni.setf(0x1F7, 3.0f);
        expect(omni.getf(100) == nearBefore && omni.getf(101) == omni.light().farRadius,
               "omni: keys of the spot and the sun, and a key past 0x1F6, change nothing");
    }

    std::printf("light setf: %d failed\n", failedExpectations);
    return failedExpectations;
}

}  // namespace Host::Tools
