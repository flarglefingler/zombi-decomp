#pragma once

#include <string>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Types.h"
#include "Sound/SLib/System/SLibSystem.h"

// What the sound tool's commands share (the options of --kit mode, the argument parsers, the WAV writer) and the
// declarations of the commands that live in their own files (zd_sound; main is in Sound.cpp).
namespace Host::Tools {

struct ItemOptions {
    std::string kit;
    int item = -1;
    bool listItems = false;
    std::vector<std::string> switches, globals, iparams;
    std::string renderPath;
    f32 seconds = 10, every = 0, stopAt = 0;
    f32 pauseAt = -1, resumeAt = -1, reinitAt = -1;  // the world's pause (level 0), its resume, its reinit
    std::string move;  // "vx,vy,vz": the sound's owner moves at this velocity (m/s)
};

void writeWav(const std::string& path, const std::vector<i16>& pcm, u32 channels, u32 rate);
u32 findByName(const LyN::BigFile::Library& lib, std::string name, const std::string& ext);
std::vector<Gear::Vec3> parsePath(const std::string& s);
bool parseSwitch(const LyN::Sound::SwitchVariables& vars, const std::string& arg, u32& var, u32& value);
bool parsePair(const std::string& arg, u32& a, f32& b);

// SoundItems.cpp
int playItem(const LyN::BigFile::Library& lib, LyN::Sound::System& system, const ItemOptions& o);
int listMusic(const LyN::BigFile::Library& lib, LyN::Sound::System& system);

// SoundSelfTests.cpp
int selfTestEcho();
int selfTestKeyedProbes(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int selfTestPropagationFollowers(LyN::Sound::System& system);
int selfTestObjectEvents(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int selfTestMicAngle(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int selfTestMixState(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int selfTestChain();

// SoundGoldenChecks.cpp
int rngCheck(const std::string& path);
int kitCheck(const std::string& path);

// SoundScans.cpp
int scanCensus(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int scanAuxSends(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int scanPlayModes(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int scanPlayLimits(const LyN::BigFile::Library& lib, LyN::Sound::System& system);
int scanVoiceSlots(const LyN::BigFile::Library& lib, LyN::Sound::System& system);

}  // namespace Host::Tools
