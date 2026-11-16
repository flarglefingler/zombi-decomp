#include "Bink/BinkStream.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/samplefmt.h>
}

namespace LyN::Bink {

namespace {

void copyPlane(std::vector<u8>& dst, const u8* src, int stride, int width, int height) {
    dst.resize(size_t(width) * height);
    for (int row = 0; row < height; ++row)
        std::memcpy(dst.data() + size_t(row) * width, src + ptrdiff_t(row) * stride, width);
}

i16 toS16(float sample) {
    int n = int(std::lrint(std::clamp(sample, -1.0f, 1.0f) * 32767.0f));
    return i16(std::clamp(n, -32768, 32767));
}

}  // namespace

struct Stream::Impl {
    explicit Impl(std::vector<u8> bytes) : encoded(std::move(bytes)) {}
    ~Impl() {
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&video);
        avcodec_free_context(&audio);
        avformat_close_input(&format);
        if (io) avio_context_free(&io);
    }

    static int read(void* opaque, u8* dst, int requested) {
        auto& self = *static_cast<Impl*>(opaque);
        size_t n = std::min<size_t>(requested, self.encoded.size() - self.cursor);
        if (!n) return AVERROR_EOF;
        std::memcpy(dst, self.encoded.data() + self.cursor, n);
        self.cursor += n;

        return int(n);
    }

    static int64_t seek(void* opaque, int64_t offset, int whence) {
        auto& self = *static_cast<Impl*>(opaque);
        if (whence == AVSEEK_SIZE) return int64_t(self.encoded.size());
        int64_t base = 0;
        switch (whence & ~AVSEEK_FORCE) {
            case SEEK_SET:
                break;
            case SEEK_CUR:
                base = int64_t(self.cursor);
                break;
            case SEEK_END:
                base = int64_t(self.encoded.size());
                break;
            default:
                return AVERROR(EINVAL);
        }

        if (offset < -base || offset > int64_t(self.encoded.size()) - base) return AVERROR(EINVAL);
        self.cursor = size_t(base + offset);
        return int64_t(self.cursor);
    }

    void open() {
        if (encoded.size() < 4 || std::memcmp(encoded.data(), "BIK", 3) != 0)
            throw std::runtime_error("BinkOpen: input is not a Bink 1 stream");
        u8* buffer = static_cast<u8*>(av_malloc(32768));
        if (!buffer) throw std::bad_alloc();
        io = avio_alloc_context(buffer, 32768, 0, this, &read, nullptr, &seek);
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
            const AVCodecParameters* p = format->streams[i]->codecpar;
            if (p->codec_type == AVMEDIA_TYPE_VIDEO && videoIndex < 0) videoIndex = int(i);
            if (p->codec_type == AVMEDIA_TYPE_AUDIO && audioIndex < 0) audioIndex = int(i);
        }

        if (videoIndex < 0) throw std::runtime_error("BinkOpen: no video track");
        video = openDecoder(videoIndex);
        if (audioIndex >= 0) audio = openDecoder(audioIndex);
        packet = av_packet_alloc();
        frame = av_frame_alloc();
        if (!packet || !frame) throw std::bad_alloc();
    }

    AVCodecContext* openDecoder(int index) {
        const AVCodecParameters* p = format->streams[index]->codecpar;
        const AVCodec* decoder = avcodec_find_decoder(p->codec_id);
        if (!decoder) throw std::runtime_error("BinkOpen: decoder not enabled");
        AVCodecContext* context = avcodec_alloc_context3(decoder);
        if (!context) throw std::bad_alloc();
        if (avcodec_parameters_to_context(context, p) < 0 || avcodec_open2(context, decoder, nullptr) < 0) {
            avcodec_free_context(&context);
            throw std::runtime_error("BinkOpen: decoder rejected track");
        }

        return context;
    }

    void collectAudio() {
        while (avcodec_receive_frame(audio, frame) == 0) {
            const int channels = frame->ch_layout.nb_channels;
            const int count = frame->nb_samples;
            const auto fmt = AVSampleFormat(frame->format);
            const bool planar = av_sample_fmt_is_planar(fmt);
            AudioChunk chunk{u32(frame->sample_rate), u32(channels), {}};

            chunk.samples.resize(size_t(count) * channels);
            for (int i = 0; i < count; ++i) {
                for (int c = 0; c < channels; ++c) {
                    const u8* base = frame->extended_data[planar ? c : 0];
                    const int offset = planar ? i : i * channels + c;
                    i16 value = 0;

                    switch (fmt) {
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

                    chunk.samples[size_t(i) * channels + c] = value;
                }
            }

            chunks.push_back(std::move(chunk));
            av_frame_unref(frame);
        }
    }

    bool collectVideo(Frame& out) {
        if (avcodec_receive_frame(video, frame) != 0) return false;
        if (frame->format != AV_PIX_FMT_YUV420P && frame->format != AV_PIX_FMT_YUVA420P) {
            av_frame_unref(frame);
            throw std::runtime_error("Bink video: unsupported pixel layout");
        }

        out.width = u32(frame->width);
        out.height = u32(frame->height);
        int64_t pts = frame->best_effort_timestamp;
        out.time = pts == AV_NOPTS_VALUE ? 0.0 : pts * av_q2d(format->streams[videoIndex]->time_base);
        copyPlane(out.y, frame->data[0], frame->linesize[0], frame->width, frame->height);
        copyPlane(out.u, frame->data[1], frame->linesize[1], (frame->width + 1) / 2, (frame->height + 1) / 2);
        copyPlane(out.v, frame->data[2], frame->linesize[2], (frame->width + 1) / 2, (frame->height + 1) / 2);
        out.a.clear();
        if (frame->data[3]) copyPlane(out.a, frame->data[3], frame->linesize[3], frame->width, frame->height);
        av_frame_unref(frame);

        return true;
    }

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

    std::vector<u8> encoded;
    size_t cursor = 0;
    AVIOContext* io = nullptr;
    AVFormatContext* format = nullptr;
    AVCodecContext* video = nullptr;
    AVCodecContext* audio = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* frame = nullptr;
    int videoIndex = -1;
    int audioIndex = -1;
    bool flushed = false;
    std::vector<AudioChunk> chunks;
};

Stream::Stream(std::vector<u8> encoded) : impl_(std::make_unique<Impl>(std::move(encoded))) { impl_->open(); }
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
