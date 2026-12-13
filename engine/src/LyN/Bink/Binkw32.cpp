#include "Bink/Binkw32.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <stdexcept>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/samplefmt.h>
}

// The Bink call layer's code: the binkw32.dll calls the exe makes (BinkOpen 0x6AED50, BinkDoFrame,
// BinkNextFrame, BinkWait, BinkShouldSkip, BinkSetWillLoop, BinkPause 0x6AF270, BinkClose 0x6AE040),
// answered over the host's decoder. Two parts, in this order:
//   Bink (the handle)    keeps the clip's clock, the frames and sound decoded ahead of it (a quarter
//                        second, T111) and the frame the frame worker shows now.
//   Stream (the codec)   FFmpeg reads the clip's bytes from memory and decodes its video and sound;
//                        the frames come out as planes, the sound as 16-bit PCM blocks.
// Was: Binkw32.cpp (Bink), BinkStream.cpp (Stream).
// Docs: docs/formats/video.md, docs/deviations.md T111.

namespace LyN::Bink {

namespace {

// FFmpeg's custom I/O reads the clip through a buffer of this size
constexpr int kIoBufferSize = 32768;

// The 16-bit PCM range; a float sample in -1..1 is scaled by the positive end
constexpr f32 kPcmScale = 32767.0f;
constexpr int kPcmMinimum = -32768;
constexpr int kPcmMaximum = 32767;

// [I] The host decodes this far ahead of the clip's clock (seconds), to keep the audio thread fed without
// changing the time at which a decoded frame becomes visible (T111)
constexpr double kReadAheadSeconds = 0.25;

// [I] A decoded frame is due when its time is within this many seconds of the clip's clock (a rounding guard)
constexpr double kFrameDueTolerance = 0.00001;

// The smallest clip that can hold the signature below, and the signature's length: a Bink 1 stream starts "BIK"
constexpr size_t kMinimumClipBytes = 4;
constexpr size_t kSignatureLength = 3;

// A chroma plane has half the luma's width and height, rounded up (YUV 4:2:0)
int chromaSize(int lumaSize) { return (lumaSize + 1) / 2; }

void copyPlane(std::vector<u8>& destination, const u8* source, int stride, int width, int height) {
    destination.resize(size_t(width) * height);
    for (int row = 0; row < height; ++row)
        std::memcpy(destination.data() + size_t(row) * width, source + ptrdiff_t(row) * stride, width);
}

// A float sample (-1..1) as the mixer's 16-bit sample, rounded to nearest
i16 toS16(float sample) {
    int scaled = int(std::lrint(std::clamp(sample, -1.0f, 1.0f) * kPcmScale));

    return i16(std::clamp(scaled, kPcmMinimum, kPcmMaximum));
}

}  // namespace

// The sound track's PCM as the mixer reads it
class Bink::AudioSource final : public LyN::Sound::Source {
public:
    AudioSource(u32 sampleRate, u32 channelCount) : rate_(sampleRate), channels_(channelCount) {}

    u32 channels() const override { return channels_; }
    u32 sampleRate() const override { return rate_; }

    bool ready() const override {
        std::lock_guard lock(mutex_);

        return !chunks_.empty() || end_;
    }

    u32 read(i16* destination, u32 frameCount) override {
        std::lock_guard lock(mutex_);
        u32 copied = 0;
        while (copied < frameCount && !chunks_.empty()) {
            AudioChunk& chunk = chunks_.front();
            const u32 available = u32(chunk.samples.size() / channels_ - offset_);
            const u32 count = std::min(frameCount - copied, available);

            std::memcpy(destination + size_t(copied) * channels_, chunk.samples.data() + size_t(offset_) * channels_,
                        size_t(count) * channels_ * sizeof(i16));
            copied += count;
            offset_ += count;

            if (offset_ == chunk.samples.size() / channels_) {
                chunks_.pop_front();
                offset_ = 0;
            }
        }

        return copied;
    }

    bool ended() const override {
        std::lock_guard lock(mutex_);

        return end_ && chunks_.empty();
    }

    void append(std::vector<AudioChunk> chunks) {
        std::lock_guard lock(mutex_);
        for (AudioChunk& chunk : chunks) {
            if (chunk.sampleRate != rate_ || chunk.channels != channels_)
                throw std::runtime_error("Bink audio: track format changed");

            chunks_.push_back(std::move(chunk));
        }
    }

    void finish() {
        std::lock_guard lock(mutex_);
        end_ = true;
    }

private:
    u32 rate_ = 0;
    u32 channels_ = 0;
    mutable std::mutex mutex_;
    std::deque<AudioChunk> chunks_;
    size_t offset_ = 0;  // frames of the front chunk already read
    bool end_ = false;
};

namespace {

// Hands the sound the decoder has produced so far to the clip's voice (or drops it when the clip has no voice)
void feedAudio(Bink& bink) {
    if (bink.audio)
        bink.audio->append(bink.stream->takeAudio());
    else
        bink.stream->takeAudio();
}

// No frame after the current one: the decoder reached the end and every frame was shown
bool lastFrame(const Bink& bink) { return bink.endSeen && bink.decoded.empty(); }

bool nextFrameDue(const Bink& bink) {
    return !bink.decoded.empty() && bink.decoded.front().time <= bink.time + kFrameDueTolerance;
}

}  // namespace

std::unique_ptr<Bink> BinkOpen(const LyN::BigFile::Library& library, u32 key, LyN::Sound::Mixer* mixer) {
    auto clip = library.find(key);
    if (!clip) throw std::runtime_error("BinkOpen: clip is absent from the user's Data folder");

    auto bink = std::make_unique<Bink>();
    bink->stream = std::make_unique<Stream>(*clip);
    bink->Width = bink->stream->width();
    bink->Height = bink->stream->height();
    bink->mixer = mixer;

    if (mixer && bink->stream->audioChannels()) {
        bink->audio =
            std::make_shared<Bink::AudioSource>(bink->stream->audioSampleRate(), bink->stream->audioChannels());
        bink->voice = mixer->play(bink->audio, 1.0f, 1.0f);
    }

    return bink;
}

void BinkClose(Bink& bink) {
    if (bink.voice) {
        bink.mixer->stop(bink.voice);
        bink.voice = 0;
    }

    bink.audio.reset();
    bink.stream.reset();
    bink.decoded.clear();
    bink.current.reset();
}

void binkAdvance(Bink& bink, double dt) {
    bink.time += std::max(0.0, dt);

    // [I] This host queues a quarter-second ahead to keep the audio thread fed without
    // changing the time at which a decoded frame becomes visible (T111).
    while (!bink.endSeen && (bink.decoded.empty() || bink.decoded.back().time < bink.time + kReadAheadSeconds)) {
        Frame next;
        if (!bink.stream->nextFrame(next)) {
            bink.endSeen = true;
            bink.Frames = bink.decodedCount;
            feedAudio(bink);
            if (bink.audio) bink.audio->finish();

            break;
        }

        feedAudio(bink);
        bink.decoded.push_back(std::move(next));
        ++bink.decodedCount;
    }
}

void BinkSetWillLoop(Bink& bink, bool loop) { bink.willLoop = loop; }

void BinkDoFrame(Bink& bink) {
    if (bink.decoded.empty()) return;

    bink.current = std::make_unique<Frame>(std::move(bink.decoded.front()));
    bink.decoded.pop_front();
}

void BinkNextFrame(Bink& bink) { ++bink.FrameNum; }

bool BinkWait(const Bink& bink) {
    // A frame's time is its stream timestamp, the last one's end the clip's duration
    return lastFrame(bink) ? bink.time < bink.stream->duration() : !nextFrameDue(bink);
}

bool BinkShouldSkip(const Bink& bink) { return !lastFrame(bink) && nextFrameDue(bink); }

void BinkPause(Bink& bink, bool pause) {
    if (bink.voice) bink.mixer->setPaused(bink.voice, pause);
}


// The codec behind the exe's BinkOpen/DoFrame/NextFrame/Wait/Close call layer: FFmpeg's demuxer and decoders
// over seekable archive ranges during playback or bytes supplied by the tools.
struct Stream::Impl {
    explicit Impl(std::vector<u8> bytes) : encoded(std::move(bytes)), length(encoded.size()) {}
    explicit Impl(LyN::BigFile::Library::Location clip) : source(clip), length(clip.entry->size) {}

    ~Impl() {
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&video);
        avcodec_free_context(&audio);
        avformat_close_input(&format);
        if (io) avio_context_free(&io);
    }

    // FFmpeg's read callback: the next `requested` bytes of the clip
    static int read(void* opaque, u8* destination, int requested) {
        auto& self = *static_cast<Impl*>(opaque);
        size_t count = std::min<size_t>(requested, self.length - self.cursor);
        if (!count) return AVERROR_EOF;

        if (self.source.archive) {
            // Archive caches decoded BFZ chunks. Read only the range FFmpeg needs,
            // including after a seek. Exceptions cannot cross the C callback.
            try {
                const auto bytes = self.source.archive->read(*self.source.entry, self.cursor, count);
                if (bytes.size() != count) return AVERROR(EIO);
                std::memcpy(destination, bytes.data(), count);
                // Keep a chunk ahead of playback while the level loader is reading
                // from the same drive. A seek simply starts a new read-ahead window.
                constexpr size_t kLookAhead = 512 * 1024;
                self.source.archive->readAhead(*self.source.entry, self.cursor + count + kLookAhead);
            } catch (...) {
                return AVERROR(EIO);
            }
        } else {
            std::memcpy(destination, self.encoded.data() + self.cursor, count);
        }
        self.cursor += count;

        return int(count);
    }

    // FFmpeg's seek callback: the clip's size, or a new read position
    static int64_t seek(void* opaque, int64_t offset, int whence) {
        auto& self = *static_cast<Impl*>(opaque);
        if (whence == AVSEEK_SIZE) return int64_t(self.length);

        int64_t base = 0;
        switch (whence & ~AVSEEK_FORCE) {
            case SEEK_SET:
                break;
            case SEEK_CUR:
                base = int64_t(self.cursor);
                break;
            case SEEK_END:
                base = int64_t(self.length);
                break;
            default:
                return AVERROR(EINVAL);
        }

        if (offset < -base || offset > int64_t(self.length) - base) return AVERROR(EINVAL);
        self.cursor = size_t(base + offset);

        return int64_t(self.cursor);
    }

    // Opens the demuxer over the clip's bytes, finds the first video and audio tracks and opens their decoders
    void open() {
        // A Bink 1 stream starts with "BIK"
        u8 header[kMinimumClipBytes];
        if (read(this, header, sizeof(header)) != int(sizeof(header)) ||
            std::memcmp(header, "BIK", kSignatureLength) != 0)
            throw std::runtime_error("BinkOpen: input is not a Bink 1 stream");

        cursor = 0;
        u8* buffer = static_cast<u8*>(av_malloc(kIoBufferSize));
        if (!buffer) throw std::bad_alloc();

        io = avio_alloc_context(buffer, kIoBufferSize, 0, this, &read, nullptr, &seek);
        if (!io) {
            av_free(buffer);
            throw std::bad_alloc();
        }

        format = avformat_alloc_context();
        if (!format) throw std::bad_alloc();

        format->pb = io;
        format->flags |= AVFMT_FLAG_CUSTOM_IO;
        if (avformat_open_input(&format, nullptr, nullptr, nullptr) < 0 ||
            avformat_find_stream_info(format, nullptr) < 0)
            throw std::runtime_error("BinkOpen: FFmpeg could not read the Bink stream");

        for (unsigned i = 0; i < format->nb_streams; ++i) {
            const AVCodecParameters* parameters = format->streams[i]->codecpar;
            if (parameters->codec_type == AVMEDIA_TYPE_VIDEO && videoIndex < 0) videoIndex = int(i);
            if (parameters->codec_type == AVMEDIA_TYPE_AUDIO && audioIndex < 0) audioIndex = int(i);
        }

        if (videoIndex < 0) throw std::runtime_error("BinkOpen: no video track");

        video = openDecoder(videoIndex);
        if (audioIndex >= 0) audio = openDecoder(audioIndex);

        packet = av_packet_alloc();
        frame = av_frame_alloc();
        if (!packet || !frame) throw std::bad_alloc();
    }

    AVCodecContext* openDecoder(int index) {
        const AVCodecParameters* parameters = format->streams[index]->codecpar;
        const AVCodec* decoder = avcodec_find_decoder(parameters->codec_id);
        if (!decoder) throw std::runtime_error("BinkOpen: decoder not enabled");

        AVCodecContext* context = avcodec_alloc_context3(decoder);
        if (!context) throw std::bad_alloc();

        if (avcodec_parameters_to_context(context, parameters) < 0 || avcodec_open2(context, decoder, nullptr) < 0) {
            avcodec_free_context(&context);
            throw std::runtime_error("BinkOpen: decoder rejected track");
        }

        return context;
    }

    // Takes every decoded sound frame the audio decoder has ready, as interleaved 16-bit blocks
    void collectAudio() {
        while (avcodec_receive_frame(audio, frame) == 0) {
            const int channelCount = frame->ch_layout.nb_channels;
            const int sampleCount = frame->nb_samples;
            const auto sampleFormat = AVSampleFormat(frame->format);
            const bool planar = av_sample_fmt_is_planar(sampleFormat);
            AudioChunk chunk{u32(frame->sample_rate), u32(channelCount), {}};

            chunk.samples.resize(size_t(sampleCount) * channelCount);
            for (int sample = 0; sample < sampleCount; ++sample) {
                for (int channel = 0; channel < channelCount; ++channel) {
                    const u8* base = frame->extended_data[planar ? channel : 0];
                    const int offset = planar ? sample : sample * channelCount + channel;
                    i16 value = 0;

                    switch (sampleFormat) {
                        case AV_SAMPLE_FMT_FLT:
                        case AV_SAMPLE_FMT_FLTP:
                            value = toS16(reinterpret_cast<const float*>(base)[offset]);
                            break;
                        case AV_SAMPLE_FMT_S16:
                        case AV_SAMPLE_FMT_S16P:
                            value = reinterpret_cast<const i16*>(base)[offset];
                            break;
                        default:
                            throw std::runtime_error("Bink audio: unsupported PCM format");
                    }

                    chunk.samples[size_t(sample) * channelCount + channel] = value;
                }
            }

            chunks.push_back(std::move(chunk));
            av_frame_unref(frame);
        }
    }

    // Takes the next decoded video frame, when the decoder has one ready, as separate planes with its time
    bool collectVideo(Frame& out) {
        if (avcodec_receive_frame(video, frame) != 0) return false;
        if (frame->format != AV_PIX_FMT_YUV420P && frame->format != AV_PIX_FMT_YUVA420P) {
            av_frame_unref(frame);
            throw std::runtime_error("Bink video: unsupported pixel layout");
        }

        out.width = u32(frame->width);
        out.height = u32(frame->height);

        int64_t timestamp = frame->best_effort_timestamp;
        out.time = timestamp == AV_NOPTS_VALUE ? 0.0 : timestamp * av_q2d(format->streams[videoIndex]->time_base);

        copyPlane(out.y, frame->data[0], frame->linesize[0], frame->width, frame->height);
        copyPlane(out.u, frame->data[1], frame->linesize[1], chromaSize(frame->width), chromaSize(frame->height));
        copyPlane(out.v, frame->data[2], frame->linesize[2], chromaSize(frame->width), chromaSize(frame->height));

        out.a.clear();
        if (frame->data[3]) copyPlane(out.a, frame->data[3], frame->linesize[3], frame->width, frame->height);
        av_frame_unref(frame);

        return true;
    }

    // Feeds packets to the decoders (the sound's blocks collect on the way) until a video frame is ready; false at
    // the end of the clip, after the decoders were flushed once
    bool next(Frame& out) {
        if (collectVideo(out)) return true;

        for (;;) {
            int result = av_read_frame(format, packet);
            if (result < 0) {
                if (!flushed) {
                    avcodec_send_packet(video, nullptr);
                    if (audio) {
                        avcodec_send_packet(audio, nullptr);
                        collectAudio();
                    }

                    flushed = true;

                    return collectVideo(out);
                }

                return false;
            }

            if (packet->stream_index == videoIndex) {
                result = avcodec_send_packet(video, packet);
                av_packet_unref(packet);
                if (result < 0) throw std::runtime_error("BinkDoFrame: bad video packet");
                if (collectVideo(out)) return true;
            } else if (audio && packet->stream_index == audioIndex) {
                result = avcodec_send_packet(audio, packet);
                av_packet_unref(packet);
                if (result < 0) throw std::runtime_error("BinkDoFrame: bad audio packet");

                collectAudio();
            } else {
                av_packet_unref(packet);
            }
        }
    }

    LyN::BigFile::Library::Location source{};
    std::vector<u8> encoded;
    size_t length;
    size_t cursor = 0;        // the custom I/O's read position
    AVIOContext* io = nullptr;
    AVFormatContext* format = nullptr;
    AVCodecContext* video = nullptr;
    AVCodecContext* audio = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* frame = nullptr;
    int videoIndex = -1;
    int audioIndex = -1;
    bool flushed = false;
    std::vector<AudioChunk> chunks;  // decoded sound not yet taken
};

Stream::Stream(std::vector<u8> encoded) : impl_(std::make_unique<Impl>(std::move(encoded))) { impl_->open(); }
Stream::Stream(LyN::BigFile::Library::Location clip) : impl_(std::make_unique<Impl>(clip)) { impl_->open(); }
Stream::~Stream() = default;
bool Stream::nextFrame(Frame& out) { return impl_->next(out); }
std::vector<AudioChunk> Stream::takeAudio() { return std::exchange(impl_->chunks, {}); }

bool Stream::seek(double seconds) {
    int64_t target = av_rescale_q(int64_t(seconds * AV_TIME_BASE), AV_TIME_BASE_Q,
                                  impl_->format->streams[impl_->videoIndex]->time_base);
    if (av_seek_frame(impl_->format, impl_->videoIndex, target, AVSEEK_FLAG_BACKWARD) < 0) return false;

    avcodec_flush_buffers(impl_->video);
    if (impl_->audio) avcodec_flush_buffers(impl_->audio);

    impl_->chunks.clear();
    impl_->flushed = false;

    return true;
}

double Stream::duration() const { return impl_->format->duration / double(AV_TIME_BASE); }
u32 Stream::width() const { return impl_->video->width; }
u32 Stream::height() const { return impl_->video->height; }
double Stream::frameRate() const { return av_q2d(impl_->format->streams[impl_->videoIndex]->avg_frame_rate); }
u32 Stream::audioSampleRate() const { return impl_->audio ? u32(impl_->audio->sample_rate) : 0; }
u32 Stream::audioChannels() const { return impl_->audio ? u32(impl_->audio->ch_layout.nb_channels) : 0; }

u32 Stream::audioTrackCount() const {
    u32 count = 0;
    for (unsigned i = 0; i < impl_->format->nb_streams; ++i)
        count += impl_->format->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO;

    return count;
}

}  // namespace LyN::Bink
