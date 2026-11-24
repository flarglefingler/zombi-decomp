// Platform's audio output on macOS (Platform.h, AudioOutput::open): CoreAudio's default output unit (AUHAL) pulling
// interleaved stereo float32 from a render callback. The unit converts from our rate (48 kHz, SLib's mastering rate)
// to the device's own rate and channel layout.
// A start-up failure is logged with the exe's own XAudio2 lines and codes (0x5C1940, see Failure below).
// Was: Platform/macos/audio.cpp.

#include "Platform/Platform.h"

#include <AudioToolbox/AudioToolbox.h>

#include "Gear/Logging/Log.h"

namespace Host::Platform {

namespace {

// The stream CoreAudio is given: interleaved stereo float32, one frame per packet
constexpr UInt32 kChannelCount = 2;
constexpr UInt32 kBitsPerChannel = 32;
constexpr UInt32 kBytesPerFrame = 8;  // kChannelCount * kBitsPerChannel / 8

// The exe's XAudio2 start-up error codes, with the address of the line that logs each (0x5C1940)
constexpr i32 kInitFailedCode = 6000;             // 0x5C195D
constexpr i32 kMasteringVoiceFailedCode = 6001;   // 0x5C196B
constexpr i32 kDeviceDetailsFailedCode = 6002;    // 0x5C1964
constexpr i32 kNoDeviceCode = 6017;               // 0x5C1972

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

    // The XAudio2 error code of the failure start() returned false for (the codes above)
    i32 failureCode() const { return failureCode_; }

    bool start(u32 sampleRate) {
        AudioComponentDescription description{};
        description.componentType = kAudioUnitType_Output;
        description.componentSubType = kAudioUnitSubType_DefaultOutput;
        description.componentManufacturer = kAudioUnitManufacturer_Apple;
        AudioComponent component = AudioComponentFindNext(nullptr, &description);
        if (!component) return fail("no default output unit", 0, Failure::NoDevice);

        OSStatus status = AudioComponentInstanceNew(component, &unit_);
        if (status != noErr) return fail("AudioComponentInstanceNew", status, Failure::Init);

        AudioStreamBasicDescription format{};
        format.mSampleRate = sampleRate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        format.mChannelsPerFrame = kChannelCount;
        format.mBitsPerChannel = kBitsPerChannel;
        format.mFramesPerPacket = 1;
        format.mBytesPerFrame = kBytesPerFrame;
        format.mBytesPerPacket = kBytesPerFrame;
        status = AudioUnitSetProperty(unit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format,
                                      sizeof(format));
        if (status != noErr) return fail("stream format", status, Failure::DeviceDetails);

        AURenderCallbackStruct callback{&CoreAudioOutput::renderProc, this};
        status = AudioUnitSetProperty(unit_, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback,
                                      sizeof(callback));
        if (status != noErr) return fail("render callback", status, Failure::MasteringVoice);

        status = AudioUnitInitialize(unit_);
        if (status != noErr) return fail("AudioUnitInitialize", status, Failure::MasteringVoice);

        status = AudioOutputUnitStart(unit_);
        if (status != noErr) return fail("AudioOutputUnitStart", status, Failure::MasteringVoice);

        return true;
    }

private:
    static OSStatus renderProc(void* userData, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                               UInt32 frames, AudioBufferList* buffers) {
        auto* output = static_cast<CoreAudioOutput*>(userData);
        if (buffers->mNumberBuffers < 1 || !buffers->mBuffers[0].mData) return noErr;

        output->render_(static_cast<f32*>(buffers->mBuffers[0].mData), frames);
        return noErr;
    }

    // The four ways the exe's XAudio2 start-up fails (0x5C1940: the error code at +0x1858, the line for it): ours are
    // CoreAudio's steps that play the same part, which is [I] (docs/deviations.md, coded log lines): the engine can't be
    // made (6000), no output device (6017), the device's format can't be had (6002), the output can't be started (6001)
    enum class Failure { Init, NoDevice, MasteringVoice, DeviceDetails };

    bool fail(const char* what, OSStatus status, Failure failure) {
        switch (failure) {
            case Failure::NoDevice:  // 0x5C1972
                failureCode_ = kNoDeviceCode;
                Gear::logCoded("Sound", Gear::Severity::Error, kNoDeviceCode, "XAudio2 failed to find audio device !");
                break;
            case Failure::MasteringVoice:  // 0x5C196B
                failureCode_ = kMasteringVoiceFailedCode;
                Gear::logCoded("Sound", Gear::Severity::Error, kMasteringVoiceFailedCode,
                               "XAudio2 failed to create mastering voice !");
                break;
            case Failure::DeviceDetails:  // 0x5C1964
                failureCode_ = kDeviceDetailsFailedCode;
                Gear::logCoded("Sound", Gear::Severity::Error, kDeviceDetailsFailedCode,
                               "XAudio2 failed to get device details !");
                break;
            case Failure::Init:  // 0x5C195D
                failureCode_ = kInitFailedCode;
                Gear::logCoded("Sound", Gear::Severity::Error, kInitFailedCode,
                               "XAudio2 Init() has failed. Check your DirectX version !");
                break;
        }

        LOG_WARN(Gear::Module::Sound, "audio output: %s failed (%d)", what, int(status));
        return false;
    }

    Render render_;
    AudioComponentInstance unit_ = nullptr;
    i32 failureCode_ = 0;
};

}  // namespace

std::unique_ptr<AudioOutput> AudioOutput::open(u32 sampleRate, Render render, i32* failureCode) {
    auto output = std::make_unique<CoreAudioOutput>(std::move(render));
    if (!output->start(sampleRate)) {
        if (failureCode) *failureCode = output->failureCode();
        return nullptr;
    }

    return output;
}

}  // namespace Host::Platform
