#include "Rabbids/Audio/Music/MusicPlayer.h"

#include "Rabbids/Audio/Music/MusicManager.h"
#include "Rabbids/Library/Tuning.h"

namespace Rabbids {

MusicPlayer::MusicPlayer(const reflx::View& values)
    : m_Test1(values.structField("m_Test1")), m_Test2(values.structField("m_Test2")),
      m_TestStop1(values.structField("m_TestStop1")), m_TestStop2(values.structField("m_TestStop2")) {
    // 0x10250790's fields (the constructor 0x10250440 sets none of them: the class's .rflxi gives
    // music_ID -1, music_Priority_Playing -1, the others 0)
    const Tuning t(values, kClassName);
    m_Operator = t.i("m_Operator");
    m_TestStop = t.i("m_TestStop");
    m_OperatorStop = t.i("m_OperatorStop");
    m_Persistant = t.i("m_Persistant");
    music_ID = t.i("music_ID");
    music_Priority = t.i("music_Priority");
    music_Priority_Playing = t.i("music_Priority_Playing");
    music_Delai = t.f("music_Delai");
    AlreadyPlayed = t.b("AlreadyPlayed");
    for (size_t i = 0, n = values.arraySize("m_ExecutionTriggers"); i < n; i++)
        m_ExecutionTriggers.emplace_back(values.element("m_ExecutionTriggers", i));
}

void MusicPlayer::reset() {
    // 0x10250750
    state_ = 0;
    timer_ = 0;
    pending_ = false;
}

void MusicPlayer::init() {
    for (ai::Trigger* t : {&m_Test1, &m_Test2, &m_TestStop1, &m_TestStop2}) t->bind(modifier);
    for (ai::Trigger& t : m_ExecutionTriggers) t.bind(modifier);
}

bool MusicPlayer::passed(const ai::Trigger& t, bool* empty) {
    // The trigger's method (+0x28): without one the trigger is empty; else its run (0x102FE8D0), any
    // non-zero result passing (-1 too: a method whose instance is missing). [I] A trigger whose
    // object and class were found but whose method the gamecode doesn't mirror has no method here,
    // where the original has one: it's taken as a test that doesn't pass rather than as an empty
    // one, which an AND would let through (docs/deviations.md T175)
    if (t.hasMethod()) {
        *empty = false;
        return t.run() != 0;
    }

    *empty = !(t.modifier() && t.operation());
    return false;
}

void MusicPlayer::update(f32 dt) {
    // 0x10250520. The start tests while it hasn't played (or always, m_Persistant): with m_Operator 0
    // both must pass (an empty trigger passing), with 1 either (an empty one not counted); any other
    // value never starts
    if (m_Persistant != 0 || state_ == 0) {
        i32 count = 0;
        for (const ai::Trigger* t : {&m_Test1, &m_Test2}) {
            bool empty = false;
            const bool ok = passed(*t, &empty);
            if (empty ? m_Operator == 0 : ok) count++;
        }

        if ((m_Operator == 0 && count == 2) || (m_Operator == 1 && count != 0)) {
            if (!pending_) musicLog(music_ID, i32(music_Delai * 1000.0f), 4, object);
            pending_ = true;
        }
    }

    // Then music_Delai, counted in the updates' dt; at its end the music asked for (when the AI
    // manager has its music manager: else the wait starts again), at the object's position (its
    // vt+0x18), music_Priority_Playing taking music_Priority's when it's -1; then the execs
    if (pending_) {
        if (timer_ < music_Delai) {
            timer_ += dt;
        } else {
            pending_ = false;
            timer_ = 0;
            if (MusicManager* mm = MusicManager::instance()) {
                state_ = 1;
                if (music_Priority_Playing == -1) music_Priority_Playing = music_Priority;
                musicLog(music_ID, music_Priority, 5, object);
                mm->play(music_ID, music_Priority, music_Priority_Playing, object ? object->posGet() : Gear::Vec3{});
                AlreadyPlayed = true;
                for (const ai::Trigger& t : m_ExecutionTriggers)
                    if (t.hasMethod()) t.run();  // (its +0x28 tested)
            }
        }
    }

    // The stop, once played, with m_TestStop: both tests passing (an empty one passing) with
    // m_OperatorStop 0. With 1 the stop is never asked for (an empty second trigger returns at once,
    // and only the operator 0 stops: docs/known-bugs.md #158)
    if (m_TestStop == 0 || state_ != 1) return;
    i32 count = 0;
    bool empty = false;
    bool ok = passed(m_TestStop1, &empty);

    if (empty ? m_OperatorStop == 0 : ok) count = 1;
    ok = passed(m_TestStop2, &empty);
    if (empty) {
        if (m_OperatorStop != 0) return;
        count++;
    } else if (ok) {
        count++;
    }

    MusicManager* mm = MusicManager::instance();
    if (m_OperatorStop == 0 && count == 2 && mm) {
        musicLog(music_ID, music_Priority, 6, object);
        mm->stop(music_ID);
        state_ = 2;
    }
}

}  // namespace Rabbids
