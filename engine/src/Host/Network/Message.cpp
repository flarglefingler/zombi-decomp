#include "Network/Message.h"

#include <cstring>

namespace Host::Network {

MessageWriter::MessageWriter(uint8_t type) {
    bytes_.assign(kMessageHeaderSize, 0);
    bytes_[0] = type;
}

MessageWriter& MessageWriter::u8(uint8_t value) { return bytes(&value, 1); }

MessageWriter& MessageWriter::u16(uint16_t value) {
    const uint8_t field[2] = {static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8)};
    return bytes(field, sizeof(field));
}

MessageWriter& MessageWriter::u32(uint32_t value) {
    const uint8_t field[4] = {static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8),
                              static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 24)};
    return bytes(field, sizeof(field));
}

MessageWriter& MessageWriter::u64(uint64_t value) {
    uint8_t field[8];
    for (int index = 0; index < 8; ++index) field[index] = static_cast<uint8_t>(value >> (8 * index));
    return bytes(field, sizeof(field));
}

MessageWriter& MessageWriter::bytes(const uint8_t* data, size_t size) {
    if (overflow_) return *this;
    if (bytes_.size() - kMessageHeaderSize + size > kMaxMessagePayload) {
        overflow_ = true;
        return *this;
    }
    bytes_.insert(bytes_.end(), data, data + size);
    return *this;
}

MessageWriter& MessageWriter::string(const std::string& text) {
    if (text.size() > kMaxStringLength) {
        overflow_ = true;
        return *this;
    }
    u8(static_cast<uint8_t>(text.size()));
    return bytes(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

std::vector<uint8_t> MessageWriter::finish() {
    if (overflow_) return {};
    const uint32_t length = static_cast<uint32_t>(bytes_.size() - kMessageHeaderSize);
    for (int index = 0; index < 4; ++index) bytes_[1 + index] = static_cast<uint8_t>(length >> (8 * index));
    return bytes_;
}

MessageReader::MessageReader(const uint8_t* data, size_t size) : data_(data) {
    if (data == nullptr || size < kMessageHeaderSize) return;
    uint32_t length = 0;
    for (int index = 0; index < 4; ++index) length |= static_cast<uint32_t>(data[1 + index]) << (8 * index);
    if (length > kMaxMessagePayload || length != size - kMessageHeaderSize) return;
    type_ = data[0];
    position_ = kMessageHeaderSize;
    end_ = size;
    valid_ = true;
}

bool MessageReader::take(size_t size) {
    if (!valid_) return false;
    if (end_ - position_ < size) {
        valid_ = false;
        return false;
    }
    return true;
}

uint8_t MessageReader::u8() {
    if (!take(1)) return 0;
    return data_[position_++];
}

uint16_t MessageReader::u16() {
    if (!take(2)) return 0;
    const uint16_t value = static_cast<uint16_t>(data_[position_] | (data_[position_ + 1] << 8));
    position_ += 2;
    return value;
}

uint32_t MessageReader::u32() {
    if (!take(4)) return 0;
    uint32_t value = 0;
    for (int index = 0; index < 4; ++index) value |= static_cast<uint32_t>(data_[position_ + index]) << (8 * index);
    position_ += 4;
    return value;
}

uint64_t MessageReader::u64() {
    if (!take(8)) return 0;
    uint64_t value = 0;
    for (int index = 0; index < 8; ++index) value |= static_cast<uint64_t>(data_[position_ + index]) << (8 * index);
    position_ += 8;
    return value;
}

bool MessageReader::bytes(uint8_t* out, size_t size) {
    if (!take(size)) return false;
    if (size > 0) std::memcpy(out, data_ + position_, size);
    position_ += size;
    return true;
}

std::string MessageReader::string(size_t maxLength) {
    const size_t length = u8();
    if (!valid_) return {};
    if (length > maxLength || !take(length)) {
        valid_ = false;
        return {};
    }
    std::string text(reinterpret_cast<const char*>(data_ + position_), length);
    position_ += length;
    return text;
}

std::vector<uint8_t> MessageReader::rest() {
    if (!valid_) return {};
    std::vector<uint8_t> tail(data_ + position_, data_ + end_);
    position_ = end_;
    return tail;
}

}  // namespace Host::Network
