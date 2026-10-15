#pragma once

// The PC bootEnvironment::Interface (EXE vtable 0xC8F780). The game flow's
// user-wait update at 0x1019D2B0 calls vt+0x38, 0xB95950: true when the
// BootSequence has no active player or its current table entry is type 4.
// The engine's is bootEnvironment::Implementation (base/boot_environment/implementation.h).
namespace bootEnvironment {

class Interface {
public:
    virtual bool zd_SequenceReady() const = 0;

protected:
    ~Interface() = default;
};

}  // namespace bootEnvironment
