#include "DataPack/SoundCodecs.h"

#include <FLAC/metadata.h>
#include <FLAC/stream_decoder.h>
#include <FLAC/stream_encoder.h>
#include <ogg/ogg.h>
#include <vorbis/codec.h>
#include <vorbis/vorbisenc.h>
#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <cstring>
#include <memory>

namespace Host::DataPack {

namespace {

constexpr u32 kBytesPerSample = 2;  // PCM16
constexpr u32 kFlacCompressionLevel = 8;
constexpr size_t kEncodeBlockFrames = 4096;  // sample frames handed to an encoder at a time

// A growable byte buffer with a position, for libFLAC's seekable output
struct MemoryOutput {
    std::vector<u8> bytes;
    size_t position = 0;
};

// The input side of a decoder: the stream and where the decoder is in it
struct MemoryInput {
    std::span<const u8> bytes;
    size_t position = 0;
};

FLAC__StreamEncoderWriteStatus encoderWrite(const FLAC__StreamEncoder*, const FLAC__byte buffer[], size_t bytes,
                                            uint32_t, uint32_t, void* clientData) {
    auto* output = static_cast<MemoryOutput*>(clientData);
    if (output->position + bytes > output->bytes.size()) output->bytes.resize(output->position + bytes);
    std::memcpy(output->bytes.data() + output->position, buffer, bytes);
    output->position += bytes;
    return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
}

FLAC__StreamEncoderSeekStatus encoderSeek(const FLAC__StreamEncoder*, FLAC__uint64 offset, void* clientData) {
    auto* output = static_cast<MemoryOutput*>(clientData);
    if (offset > output->bytes.size()) return FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
    output->position = size_t(offset);
    return FLAC__STREAM_ENCODER_SEEK_STATUS_OK;
}

FLAC__StreamEncoderTellStatus encoderTell(const FLAC__StreamEncoder*, FLAC__uint64* offset, void* clientData) {
    *offset = static_cast<MemoryOutput*>(clientData)->position;
    return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}

// What the decoder's write callback fills: interleaved PCM16 from `skipBytes` into the sample stream on
struct DecodeTarget {
    MemoryInput input;
    std::vector<u8> pcm;
    size_t wanted = 0;      // bytes to collect
    size_t skipBytes = 0;   // bytes of the first delivered frame to drop (a range that starts inside a sample frame)
    bool collecting = false;
    bool failed = false;
    u32 channels = 0;  // from STREAMINFO
};

FLAC__StreamDecoderReadStatus decoderRead(const FLAC__StreamDecoder*, FLAC__byte buffer[], size_t* bytes,
                                          void* clientData) {
    MemoryInput& input = static_cast<DecodeTarget*>(clientData)->input;
    if (input.position >= input.bytes.size()) {
        *bytes = 0;
        return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
    }

    const size_t take = std::min(*bytes, input.bytes.size() - input.position);
    std::memcpy(buffer, input.bytes.data() + input.position, take);
    input.position += take;
    *bytes = take;
    return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

FLAC__StreamDecoderSeekStatus decoderSeek(const FLAC__StreamDecoder*, FLAC__uint64 offset, void* clientData) {
    MemoryInput& input = static_cast<DecodeTarget*>(clientData)->input;
    if (offset > input.bytes.size()) return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
    input.position = size_t(offset);
    return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
}

FLAC__StreamDecoderTellStatus decoderTell(const FLAC__StreamDecoder*, FLAC__uint64* offset, void* clientData) {
    *offset = static_cast<DecodeTarget*>(clientData)->input.position;
    return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}

FLAC__StreamDecoderLengthStatus decoderLength(const FLAC__StreamDecoder*, FLAC__uint64* length, void* clientData) {
    *length = static_cast<DecodeTarget*>(clientData)->input.bytes.size();
    return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}

FLAC__bool decoderEof(const FLAC__StreamDecoder*, void* clientData) {
    const MemoryInput& input = static_cast<DecodeTarget*>(clientData)->input;
    return input.position >= input.bytes.size();
}

FLAC__StreamDecoderWriteStatus decoderWrite(const FLAC__StreamDecoder*, const FLAC__Frame* frame,
                                            const FLAC__int32* const buffer[], void* clientData) {
    auto* target = static_cast<DecodeTarget*>(clientData);
    if (!target->collecting) return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;

    const u32 channels = frame->header.channels;
    for (u32 sample = 0; sample < frame->header.blocksize && target->pcm.size() < target->wanted; sample++) {
        for (u32 channel = 0; channel < channels; channel++) {
            const u16 value = u16(i16(buffer[channel][sample]));
            for (u32 byte = 0; byte < kBytesPerSample; byte++) {
                if (target->skipBytes > 0) {
                    target->skipBytes--;
                    continue;
                }

                if (target->pcm.size() < target->wanted) target->pcm.push_back(u8(value >> (8 * byte)));
            }
        }
    }

    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

void decoderMetadata(const FLAC__StreamDecoder*, const FLAC__StreamMetadata* metadata, void* clientData) {
    if (metadata->type == FLAC__METADATA_TYPE_STREAMINFO) {
        static_cast<DecodeTarget*>(clientData)->channels = metadata->data.stream_info.channels;
    }
}

void decoderError(const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void* clientData) {
    static_cast<DecodeTarget*>(clientData)->failed = true;
}

struct DecoderDeleter {
    void operator()(FLAC__StreamDecoder* decoder) const { FLAC__stream_decoder_delete(decoder); }
};

// Decodes `size` bytes of PCM from byte `offset`, seeking first when the range doesn't start at 0
std::vector<u8> flacDecodeFrom(std::span<const u8> stream, size_t pcmSize, size_t offset, size_t size) {
    std::unique_ptr<FLAC__StreamDecoder, DecoderDeleter> decoder(FLAC__stream_decoder_new());
    if (!decoder) throw Gear::LoadError("FLAC: can't make a decoder");

    DecodeTarget target;
    target.input.bytes = stream;
    target.wanted = size;
    target.pcm.reserve(size);
    if (FLAC__stream_decoder_init_stream(decoder.get(), decoderRead, decoderSeek, decoderTell, decoderLength,
                                         decoderEof, decoderWrite, decoderMetadata, decoderError,
                                         &target) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
        throw Gear::LoadError("FLAC: can't start the decoder");
    }

    if (!FLAC__stream_decoder_process_until_end_of_metadata(decoder.get())) throw Gear::LoadError("FLAC: bad header");
    const u32 channels = target.channels;
    const size_t frameBytes = size_t(channels) * kBytesPerSample;
    if (channels == 0 || pcmSize % frameBytes != 0) throw Gear::LoadError("FLAC: the stream doesn't match the wave");

    target.collecting = true;
    if (offset > 0) {
        target.skipBytes = offset % frameBytes;
        if (!FLAC__stream_decoder_seek_absolute(decoder.get(), offset / frameBytes)) {
            throw Gear::LoadError("FLAC: seek failed");
        }
    }

    while (target.pcm.size() < size && !target.failed) {
        if (FLAC__stream_decoder_get_state(decoder.get()) == FLAC__STREAM_DECODER_END_OF_STREAM) break;
        if (!FLAC__stream_decoder_process_single(decoder.get())) break;
    }

    FLAC__stream_decoder_finish(decoder.get());
    if (target.failed || target.pcm.size() != size) throw Gear::LoadError("FLAC: the stream decoded short");
    return std::move(target.pcm);
}

// Ogg Vorbis from memory, for vorbisfile
size_t oggRead(void* buffer, size_t size, size_t count, void* source) {
    MemoryInput& input = *static_cast<MemoryInput*>(source);
    const size_t take = std::min(size * count, input.bytes.size() - input.position);
    std::memcpy(buffer, input.bytes.data() + input.position, take);
    input.position += take;
    return size ? take / size : 0;
}

int oggSeek(void* source, ogg_int64_t offset, int whence) {
    MemoryInput& input = *static_cast<MemoryInput*>(source);
    i64 base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? i64(input.position) : i64(input.bytes.size());
    const i64 position = base + offset;
    if (position < 0 || position > i64(input.bytes.size())) return -1;
    input.position = size_t(position);
    return 0;
}

long oggTell(void* source) { return long(static_cast<MemoryInput*>(source)->position); }

void appendPage(std::vector<u8>& out, const ogg_page& page) {
    out.insert(out.end(), page.header, page.header + page.header_len);
    out.insert(out.end(), page.body, page.body + page.body_len);
}

}  // namespace

std::vector<u8> flacEncode(std::span<const u8> pcm, const PcmFormat& format) {
    const size_t frameBytes = size_t(format.channels) * kBytesPerSample;
    if (format.channels == 0 || format.channels > FLAC__MAX_CHANNELS || pcm.size() % frameBytes != 0) {
        throw Gear::LoadError("FLAC: unsupported wave layout");
    }

    const u64 totalFrames = pcm.size() / frameBytes;
    FLAC__StreamEncoder* encoder = FLAC__stream_encoder_new();
    if (!encoder) throw Gear::LoadError("FLAC: can't make an encoder");

    FLAC__stream_encoder_set_verify(encoder, false);
    FLAC__stream_encoder_set_compression_level(encoder, kFlacCompressionLevel);
    FLAC__stream_encoder_set_channels(encoder, format.channels);
    FLAC__stream_encoder_set_bits_per_sample(encoder, 16);
    FLAC__stream_encoder_set_sample_rate(encoder, format.sampleRate);
    FLAC__stream_encoder_set_total_samples_estimate(encoder, totalFrames);

    // One seek point per second, filled in by the encoder when it finishes
    FLAC__StreamMetadata* seekTable = FLAC__metadata_object_new(FLAC__METADATA_TYPE_SEEKTABLE);
    if (totalFrames > 0) {
        FLAC__metadata_object_seektable_template_append_spaced_points_by_samples(seekTable, format.sampleRate,
                                                                                 totalFrames);
        FLAC__metadata_object_seektable_template_sort(seekTable, true);
    }

    FLAC__StreamMetadata* metadata[1] = {seekTable};
    FLAC__stream_encoder_set_metadata(encoder, metadata, 1);

    MemoryOutput output;
    const auto status =
        FLAC__stream_encoder_init_stream(encoder, encoderWrite, encoderSeek, encoderTell, nullptr, &output);
    if (status != FLAC__STREAM_ENCODER_INIT_STATUS_OK) {
        FLAC__stream_encoder_delete(encoder);
        FLAC__metadata_object_delete(seekTable);
        throw Gear::LoadError("FLAC: can't start the encoder");
    }

    std::vector<FLAC__int32> block(kEncodeBlockFrames * format.channels);
    bool ok = true;
    for (u64 frame = 0; frame < totalFrames && ok; frame += kEncodeBlockFrames) {
        const u64 count = std::min<u64>(kEncodeBlockFrames, totalFrames - frame);
        const u8* source = pcm.data() + frame * frameBytes;
        for (u64 i = 0; i < count * format.channels; i++) block[i] = i16(Gear::readU16(source + i * kBytesPerSample));
        ok = FLAC__stream_encoder_process_interleaved(encoder, block.data(), u32(count));
    }

    ok = FLAC__stream_encoder_finish(encoder) && ok;
    FLAC__stream_encoder_delete(encoder);
    FLAC__metadata_object_delete(seekTable);
    if (!ok) throw Gear::LoadError("FLAC: encoding failed");
    output.bytes.resize(std::max(output.position, output.bytes.size()));
    return std::move(output.bytes);
}

std::vector<u8> flacDecode(std::span<const u8> stream, size_t pcmSize) {
    return flacDecodeFrom(stream, pcmSize, 0, pcmSize);
}

std::vector<u8> flacDecodeRange(std::span<const u8> stream, size_t pcmSize, size_t offset, size_t size) {
    if (offset + size > pcmSize) throw Gear::LoadError("FLAC: range outside the wave");
    if (size == 0) return {};
    return flacDecodeFrom(stream, pcmSize, offset, size);
}

std::vector<u8> vorbisEncode(std::span<const u8> pcm, const PcmFormat& format, float quality) {
    const size_t frameBytes = size_t(format.channels) * kBytesPerSample;
    if (format.channels == 0 || pcm.size() % frameBytes != 0) throw Gear::LoadError("Vorbis: unsupported wave layout");

    vorbis_info info;
    vorbis_info_init(&info);
    if (vorbis_encode_init_vbr(&info, long(format.channels), long(format.sampleRate), quality) != 0) {
        vorbis_info_clear(&info);
        throw Gear::LoadError("Vorbis: unsupported channel count or rate");
    }

    vorbis_comment comment;
    vorbis_comment_init(&comment);
    vorbis_dsp_state dsp;
    vorbis_block block;
    vorbis_analysis_init(&dsp, &info);
    vorbis_block_init(&dsp, &block);
    ogg_stream_state stream;
    ogg_stream_init(&stream, 1);

    std::vector<u8> out;
    ogg_packet header, commentHeader, codeHeader;
    vorbis_analysis_headerout(&dsp, &comment, &header, &commentHeader, &codeHeader);
    ogg_stream_packetin(&stream, &header);
    ogg_stream_packetin(&stream, &commentHeader);
    ogg_stream_packetin(&stream, &codeHeader);
    ogg_page page;
    while (ogg_stream_flush(&stream, &page) != 0) appendPage(out, page);

    const size_t totalFrames = pcm.size() / frameBytes;
    auto drain = [&] {
        while (vorbis_analysis_blockout(&dsp, &block) == 1) {
            vorbis_analysis(&block, nullptr);
            vorbis_bitrate_addblock(&block);
            ogg_packet packet;
            while (vorbis_bitrate_flushpacket(&dsp, &packet)) {
                ogg_stream_packetin(&stream, &packet);
                while (ogg_stream_pageout(&stream, &page) != 0) appendPage(out, page);
            }
        }
    };

    for (size_t frame = 0; frame < totalFrames; frame += kEncodeBlockFrames) {
        const size_t count = std::min(kEncodeBlockFrames, totalFrames - frame);
        float** buffer = vorbis_analysis_buffer(&dsp, int(count));
        const u8* source = pcm.data() + frame * frameBytes;
        for (size_t i = 0; i < count; i++) {
            for (u32 channel = 0; channel < format.channels; channel++) {
                buffer[channel][i] = f32(i16(Gear::readU16(source + (i * format.channels + channel) * 2))) / 32768.0f;
            }
        }

        vorbis_analysis_wrote(&dsp, int(count));
        drain();
    }

    vorbis_analysis_wrote(&dsp, 0);
    drain();
    while (ogg_stream_flush(&stream, &page) != 0) appendPage(out, page);

    ogg_stream_clear(&stream);
    vorbis_block_clear(&block);
    vorbis_dsp_clear(&dsp);
    vorbis_comment_clear(&comment);
    vorbis_info_clear(&info);
    return out;
}

std::vector<u8> vorbisDecode(std::span<const u8> stream, size_t pcmSize) {
    MemoryInput input{stream, 0};
    OggVorbis_File file;
    const ov_callbacks callbacks = {oggRead, oggSeek, nullptr, oggTell};
    if (ov_open_callbacks(&input, &file, nullptr, 0, callbacks) != 0) throw Gear::LoadError("Vorbis: bad stream");

    std::vector<u8> pcm(pcmSize, 0);
    size_t done = 0;
    int section = 0;
    while (done < pcmSize) {
        const long got = ov_read(&file, reinterpret_cast<char*>(pcm.data() + done),
                                 int(std::min<size_t>(pcmSize - done, 1 << 16)), 0, 2, 1, &section);
        if (got <= 0) break;  // the rest stays silence (the encoder can come out a few samples short)
        done += size_t(got);
    }

    ov_clear(&file);
    return pcm;
}

}  // namespace Host::DataPack
