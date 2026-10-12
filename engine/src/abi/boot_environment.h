#pragma once

// The PC bootEnvironment::Interface (EXE vtable 0xC8F780). The game flow's
// user-wait update at 0x1019D2B0 calls vt+0x38, 0xB95950: true when the
// BootSequence has no active player or its current table entry is type 4.
namespace bootEnvironment {

class Interface {
public:
    virtual bool zd_SequenceReady() const = 0;

protected:
    ~Interface() = default;
};

class Host final : public Interface {
public:
    bool zd_SequenceReady() const override { return ready_; }
    void zd_SequenceReadySet(bool ready) { ready_ = ready; }

private:
    bool ready_ = true;  // no BootSequence player, as in 0xB95950
};

}  // namespace bootEnvironment
