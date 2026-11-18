// CoreAudio output: the default output unit (AUHAL) pulling interleaved stereo float32 from
// a render callback. The unit converts from our rate (48 kHz, SLib's mastering rate) to the
// device's own rate and channel layout.

#include "Platform/Platform.h"

#include <AudioToolbox/AudioToolbox.h>

#include "Gear/Logging/Log.h"

namespace Host::Platform {

namespace {

class CoreAudioOutput : public AudioOutput {
public:
    explicit CoreAudioOutput(Render render) : render_(std::move(render)) {}

    ~CoreAudioOutput() override {
        if (unit_) {
            AudioOutputUnitStop(unit_);
            AudioUnitUninitialize(unit_);
            AudioComponentInstanceDispose(unit_);
        }
    }

    bool start(u32 sampleRate) {
        AudioComponentDescription desc{};
        desc.componentType = kAudioUnitType_Output;
        desc.componentSubType = kAudioUnitSubType_DefaultOutput;
        desc.componentManufacturer = kAudioUnitManufacturer_Apple;
        AudioComponent component = AudioComponentFindNext(nullptr, &desc);
        if (!component) return fail("no default output unit", 0, Failure::NoDevice);
        OSStatus err = AudioComponentInstanceNew(component, &unit_);
        if (err != noErr) return fail("AudioComponentInstanceNew", err, Failure::Init);

        AudioStreamBasicDescription format{};
        format.mSampleRate = sampleRate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        format.mChannelsPerFrame = 2;
        format.mBitsPerChannel = 32;
        format.mFramesPerPacket = 1;
        format.mBytesPerFrame = 8;
        format.mBytesPerPacket = 8;
        err = AudioUnitSetProperty(unit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format,
                                   sizeof(format));
        if (err != noErr) return fail("stream format", err, Failure::DeviceDetails);

        AURenderCallbackStruct callback{&CoreAudioOutput::renderProc, this};
        err = AudioUnitSetProperty(unit_, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback,
                                   sizeof(callback));
        if (err != noErr) return fail("render callback", err, Failure::MasteringVoice);
        err = AudioUnitInitialize(unit_);
        if (err != noErr) return fail("AudioUnitInitialize", err, Failure::MasteringVoice);
        err = AudioOutputUnitStart(unit_);
        if (err != noErr) return fail("AudioOutputUnitStart", err, Failure::MasteringVoice);

        return true;
    }

private:
    static OSStatus renderProc(void* ref, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 frames,
                               AudioBufferList* io) {
        auto* self = static_cast<CoreAudioOutput*>(ref);
        if (io->mNumberBuffers < 1 || !io->mBuffers[0].mData) return noErr;
        self->render_(static_cast<f32*>(io->mBuffers[0].mData), frames);
        return noErr;
    }

    // The four ways the exe's XAudio2 start-up fails (0x5C1940: the error code at +0x1858, the line for it): ours are
    // CoreAudio's steps that play the same part, which is [I] (docs/deviations.md, coded log lines): the engine can't be
    // made (6000), no output device (6017), the device's format can't be had (6002), the output can't be started (6001)
    enum class Failure { Init, NoDevice, MasteringVoice, DeviceDetails };

    bool fail(const char* what, OSStatus err, Failure failure) {
        switch (failure) {
            case Failure::NoDevice:  // 0x5C1972
                Gear::logCoded("Sound", Gear::Severity::Error, 6017, "XAudio2 failed to find audio device !");
                break;
            case Failure::MasteringVoice:  // 0x5C196B
                Gear::logCoded("Sound", Gear::Severity::Error, 6001, "XAudio2 failed to create mastering voice !");
                break;
            case Failure::DeviceDetails:  // 0x5C1964
                Gear::logCoded("Sound", Gear::Severity::Error, 6002, "XAudio2 failed to get device details !");
                break;
            case Failure::Init:  // 0x5C195D
                Gear::logCoded("Sound", Gear::Severity::Error, 6000,
                               "XAudio2 Init() has failed. Check your DirectX version !");
                break;
        }

        LOG_WARN("audio output: %s failed (%d)", what, int(err));
        return false;
    }

    Render render_;
    AudioComponentInstance unit_ = nullptr;
};

}  // namespace

std::unique_ptr<AudioOutput> AudioOutput::open(u32 sampleRate, Render render) {
    auto out = std::make_unique<CoreAudioOutput>(std::move(render));
    if (!out->start(sampleRate)) return nullptr;
    return out;
}

}  // namespace Host::Platform
