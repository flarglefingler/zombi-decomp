#pragma once

// Message: the framing of the session's packets (docs/after-finishing/coop.md 5.4). Every packet is a header of
// five bytes, `type` (one byte) and `length` (four bytes, little endian: the bytes that follow), then the fields.
// A reader never reads past its packet: a short packet, a length that does not match, an over-long string or an
// unread tail all make it invalid, so a malformed or hostile packet is refused instead of trusted.
//
// Ours: the original has no network code of its own to mirror.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Host::Network {

// The session's message types (Session.h). The numbers are on the wire.
enum class MessageType : uint8_t {
    Hello = 1,         // guest to host: protocol version, build, data fingerprint, name
    Welcome = 2,       // host to guest: your player id and the players
    Refuse = 3,        // host to guest: why the join failed
    PlayerJoined = 4,  // host to guests
    PlayerLeft = 5,    // host to guests
    HostQuit = 6,      // host to guests: the session ends
    Leave = 7,         // guest to host: I am going
    Application = 8,   // the game's own packet, from one player to another
    Ping = 9,          // either way, once a second, empty: the sender is still there (Session::silenceLimitSet)
};

constexpr size_t kMessageHeaderSize = 5;
constexpr uint32_t kMaxMessagePayload = 1u << 20;  // 1 MiB: a packet larger than this is refused
constexpr size_t kMaxStringLength = 255;           // a string field is a length byte and its bytes

class MessageWriter {
public:
    explicit MessageWriter(uint8_t type);

    MessageWriter& u8(uint8_t value);
    MessageWriter& u16(uint16_t value);
    MessageWriter& u32(uint32_t value);
    MessageWriter& u64(uint64_t value);
    MessageWriter& bytes(const uint8_t* data, size_t size);
    // A length byte and the bytes: longer than kMaxStringLength makes the writer overflow.
    MessageWriter& string(const std::string& text);

    // False once a field did not fit (a string over kMaxStringLength, a payload over kMaxMessagePayload).
    bool ok() const { return !overflow_; }
    // The whole packet, header included; empty when the writer overflowed.
    std::vector<uint8_t> finish();

private:
    std::vector<uint8_t> bytes_;
    bool overflow_ = false;
};

class MessageReader {
public:
    MessageReader(const uint8_t* data, size_t size);

    // The header was well formed and no read ran past the end.
    bool valid() const { return valid_; }
    uint8_t type() const { return type_; }

    uint8_t u8();
    uint16_t u16();
    uint32_t u32();
    uint64_t u64();
    // Copies `size` bytes into `out`; false (and the reader invalid) if fewer remain.
    bool bytes(uint8_t* out, size_t size);
    // A string field of at most `maxLength` bytes; longer makes the reader invalid and the result empty.
    std::string string(size_t maxLength);
    // The rest of the packet.
    std::vector<uint8_t> rest();

    size_t remaining() const { return valid_ ? end_ - position_ : 0; }
    // Every field was read: a tail the reader did not expect is a malformed packet too.
    bool atEnd() const { return valid_ && position_ == end_; }

private:
    bool take(size_t size);

    const uint8_t* data_ = nullptr;
    size_t position_ = 0;
    size_t end_ = 0;
    uint8_t type_ = 0;
    bool valid_ = false;
};

}  // namespace Host::Network
