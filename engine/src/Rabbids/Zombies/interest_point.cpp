#include "Rabbids/Zombies/interest_point.h"

#include "Rabbids/Zombies/interest_manager.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

InterestPoint::InterestPoint(const reflx::View& values) : Entity(values.base("rabbids::Entity"), kClassName) {
    // 0x10297050's fields
    const Tuning t(values, kClassName);
    m_Type = t.i("m_Type");
    attractiveRadius_ = t.f("m_AttractiveRadius");
    nbTickets_ = t.i("m_NbTickets");
    waitingTime_ = t.f("m_WaitingTime");
    stance_ = t.i("Stance");
    animation_ = t.i("Animation");
}

void InterestPoint::init() {
    // 0x102965E0
    typeSet(0x22);
    tickets_ = nbTickets_;
    if (InterestManager* manager = InterestManager::instance())
        manager->pointAdd(object, object->posGet(), nbTickets_, attractiveRadius_);
}

void InterestPoint::teardown() {
    // 0x10295E60: InterestManager 0x10295E80(its object, 0x1000)
    if (InterestManager* manager = InterestManager::instance()) manager->remove(object, 0x1000);
}

}  // namespace Rabbids
