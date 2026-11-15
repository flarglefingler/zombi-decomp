#pragma once

#include "rabbids/entity/entity.h"

// rabbids::InterestPoint (hash 0xDD155AE9, size 0x1C8, registration 0x10297050, vtable 0x103491F8; base
// rabbids::Entity): a place a roaming zombie may be drawn to and wait at, 76 in the data (Buckingham
// Palace's front). Its fields: m_Type (+0x1A8), m_AttractiveRadius (+0x1AC), m_NbTickets (+0x1B0:
// how many zombies it holds at once), m_WaitingTime (+0x1B4: -1 without one), Stance (+0x1B8),
// Animation (+0x1BC) and m_DebugRadius (+0x1C0); run time the tickets left (+0x1C4). Its init (vt+0x14,
// 0x102965E0: it doesn't call the Entity's) makes it an entity of m_type 0x22, gives it all its
// tickets and lists it with the InterestManager (0x102953D0); its deactivation (vt+0xB4, 0x10295E60)
// takes its stimuli of type 0x1000 out of the manager. The roaming zombie's pick of one
// (BunnyActor::roam, 0x10296480, through InterestManager::pointNearest, 0x10295C80) takes a ticket and
// gives it back at its next roam. Nothing traced reads m_Type, Stance or Animation: the zombie waits
// m_WaitingTime facing the point's sight. docs/gameplay/zombies.md 5.11.
namespace rabbids {

class InterestPoint final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::InterestPoint";

    explicit InterestPoint(const reflx::View& values);

    // vt+0x14 (0x102965E0)
    void zd_Init() override;

    f32 attractiveRadius() const { return attractiveRadius_; }  // +0x1AC
    f32 waitingTime() const { return waitingTime_; }            // +0x1B4
    i32 tickets() const { return tickets_; }                    // +0x1C4
    void ticketTake() { tickets_--; }                           // 0x10295B70
    void ticketGive() { tickets_++; }                           // 0x10295B60

protected:
    i32 rank() const override { return 30; }  // Entity's 0x100A09B0

    // vt+0xB4 (0x10295E60): its stimuli of type 0x1000 taken out of the manager (it keeps no puppet)
    void teardown() override;

private:
    [[maybe_unused]] i32 mType_ = 0;  // +0x1A8 m_Type
    f32 attractiveRadius_ = 0;      // +0x1AC
    i32 nbTickets_ = 1;             // +0x1B0
    f32 waitingTime_ = -1;          // +0x1B4
    [[maybe_unused]] i32 stance_ = 0;  // +0x1B8
    [[maybe_unused]] i32 animation_ = -1;  // +0x1BC
    i32 tickets_ = 0;               // +0x1C4
};

}  // namespace rabbids
