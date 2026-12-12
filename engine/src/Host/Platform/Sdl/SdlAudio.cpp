// Platform's audio output on SDL3 (Platform.h, AudioOutput::open), for Windows and Linux: SDL's default playback device
// opened as an audio stream with a callback, which pulls interleaved stereo float32 from the render function at SLib's
// mastering rate (SDL converts to the device's own rate and channel layout, as CoreAudio's output unit does on macOS).
// SDL picks the device's driver: WASAPI on Windows, PipeWire, PulseAudio or ALSA on Linux (SDL_AUDIO_DRIVER overrides it).
// A start-up failure is logged with the exe's own XAudio2 lines and codes (0x5C1940), as the macOS output does.
// Ours, not the original's. The failure-to-code mapping is [I], as on macOS (docs/deviations.md, coded log lines).
// CrossOver uses DirectSound first. SDL_AUDIO_DRIVER overrides this choice.

#include <SDL3/SDL.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>

#include "Gear/Logging/Log.h"
#include "Platform/Platform.h"

namespace Host::Platform {

namespace {

constexpr int kChannelCount = 2;

// How many frames one pull of the render function makes at most: the stream's callback asks for what the device needs
// next (a buffer of a few thousand frames), which is served in pieces of this size
constexpr u32 kPullFrames = 1024;

// The exe's XAudio2 start-up error codes, with the address of the line that logs each (0x5C1940)
constexpr i32 kInitFailedCode = 6000;  // 0x5C195D
constexpr i32 kMasteringVoiceFailedCode = 6001;  // 0x5C196B
constexpr i32 kNoDeviceCode = 6017;  // 0x5C1972

class SdlAudioOutput : public AudioOutput {
public:
    explicit SdlAudioOutput(Render render) : render_(std::move(render)) {}

    ~SdlAudioOutput() override {
        // Closing the stream's device stops the callback (SDL waits for one that is running) before the buffer goes
        if (stream_) SDL_DestroyAudioStream(stream_);
        if (initialised_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }

    // The XAudio2 error code of the failure start() returned false for (the codes above)
    i32 failureCode() const { return failureCode_; }

    bool start(u32 sampleRate) {
#ifdef _WIN32
        // Wine provides both drivers. Prefer buffered DirectSound there and
        // leave an explicit SDL_AUDIO_DRIVER (and native Windows) alone.
        if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) {
            SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "directsound,wasapi", SDL_HINT_DEFAULT);
            SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024", SDL_HINT_DEFAULT);
        }
#endif
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return fail("SDL_InitSubSystem", kInitFailedCode);

        initialised_ = true;
        int deviceCount = 0;
        SDL_AudioDeviceID* devices = SDL_GetAudioPlaybackDevices(&deviceCount);
        SDL_free(devices);
        if (deviceCount < 1) return fail("no playback device", kNoDeviceCode);

        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_F32;
        spec.channels = kChannelCount;
        spec.freq = int(sampleRate);
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &SdlAudioOutput::pull, this);
        if (!stream_) return fail("SDL_OpenAudioDeviceStream", kMasteringVoiceFailedCode);

        SDL_AudioSpec actual{};
        int frames = 0;
        if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &actual, &frames))
            LOG_INFO("audio output: %s, %d Hz, %d channels, %d frames", SDL_GetCurrentAudioDriver(), actual.freq,
                     actual.channels, frames);

        // (a device opened through a stream starts paused)
        if (!SDL_ResumeAudioStreamDevice(stream_))
            return fail("SDL_ResumeAudioStreamDevice", kMasteringVoiceFailedCode);

        return true;
    }

private:
    // SDL's callback, on its audio thread: `additional` bytes are wanted now. The render function is called for them in
    // pieces, and each piece put in the stream.
    static void SDLCALL pull(void* userData, SDL_AudioStream* stream, int additional, int) {
        auto* output = static_cast<SdlAudioOutput*>(userData);
        if (additional <= 0) return;

        u32 frames = u32(additional) / (kChannelCount * sizeof(f32));
        if (frames == 0) frames = 1;
        while (frames > 0) {
            const u32 piece = std::min(frames, kPullFrames);
            output->render_(output->buffer_.data(), piece);
            SDL_PutAudioStreamData(stream, output->buffer_.data(), int(piece * kChannelCount * sizeof(f32)));
            frames -= piece;
        }
    }

    // The ways the exe's XAudio2 start-up fails (0x5C1940: the error code at +0x1858, the line for it): ours are SDL's steps
    // that play the same part, which is [I]: the audio system can't start (6000), no output device (6017), the output
    // can't be opened or started (6001)
    bool fail(const char* what, i32 code) {
        failureCode_ = code;
        switch (code) {
            case kNoDeviceCode:  // 0x5C1972
                Gear::logCoded("Sound", Gear::Severity::Error, code, "XAudio2 failed to find audio device !");
                break;
            case kMasteringVoiceFailedCode:  // 0x5C196B
                Gear::logCoded("Sound", Gear::Severity::Error, code, "XAudio2 failed to create mastering voice !");
                break;
            default:  // 0x5C195D
                Gear::logCoded("Sound", Gear::Severity::Error, code,
                               "XAudio2 Init() has failed. Check your DirectX version !");
                break;
        }

        LOG_WARN(Gear::Module::Sound, "audio output: %s failed: %s", what, SDL_GetError());
        return false;
    }

    Render render_;
    SDL_AudioStream* stream_ = nullptr;
    bool initialised_ = false;
    i32 failureCode_ = 0;
    std::array<f32, kPullFrames * kChannelCount> buffer_{};
};

}  // namespace

std::unique_ptr<AudioOutput> AudioOutput::open(u32 sampleRate, Render render, i32* failureCode) {
    auto output = std::make_unique<SdlAudioOutput>(std::move(render));
    if (!output->start(sampleRate)) {
        if (failureCode) *failureCode = output->failureCode();
        return nullptr;
    }

    return output;
}

}  // namespace Host::Platform
