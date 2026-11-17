#include "Rabbids/Audio/Music.h"

#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Reflection/Reflection.h"

// Music (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   MusicManager.cpp                   (no class of its own)
//   MusicPlayer.cpp                    (no class of its own)

namespace Rabbids {

namespace {
constexpr i64 kMusicComponent = 0x29;  // SNL
}

MusicManager::MusicManager(const reflx::View&) {}

MusicManager::~MusicManager() {
    if (AIManager* m = AIManager::instance(); m && m->music() == this) m->musicSet(nullptr);
}

MusicManager* MusicManager::instance() {
    AIManager* m = AIManager::instance();
    return m ? m->music() : nullptr;
}

void MusicManager::init() {
    // 0x102BBBB0 (the managers' block has no null check)
    if (AIManager* m = AIManager::instance()) m->musicSet(this);

    // 0x102BBA40: the object's SNL modifier of ID 0, no music, no priority
    snl_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kMusicComponent, 0);
    priority_ = -1;
    current_ = -1;
}

void MusicManager::managerUpdate(f32) {
    // 0x102BBB50
    if (!snl_) snl_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kMusicComponent, 0);
    if (snl_ && g_snl_Interface && g_snl_Interface->statusGet(snl_) == 0) {
        current_ = -1;
        priority_ = -1;
    }
}

void MusicManager::play(i32 id, i32 priority, i32 priorityPlaying, Gear::Vec3 position) {
    // 0x102BBA80 (signed compares)
    const bool plays = id != current_ && priority > priority_;
    musicLog(id, priority, plays ? 1 : 0);
    if (!plays) return;
    priority_ = priorityPlaying;
    current_ = id;
    if (!snl_ || !g_snl_Interface) return;
    g_snl_Interface->start(snl_, u32(id));     // vt+0xC
    g_snl_Interface->posSet(snl_, &position);  // vt+0x18
}

void MusicManager::stop(i32) {
    // 0x102BBAD0: the test reads the current music's id where a priority would be expected
    // (known-bugs #159): (id + 1) > its priority. The music 0, ZombiU_Musics.sld's Mus_Silence.set,
    // is changed to through its transition, at the zero vector (DAT_1039A3B0)
    const bool stops = current_ != 0 && current_ + 1 > priority_;
    musicLog(current_, priority_, stops ? 2 : 3);
    if (!stops) return;
    priority_ = 0;
    current_ = 0;
    if (!snl_ || !g_snl_Interface) return;
    const Gear::Vec3 zero{};
    g_snl_Interface->start(snl_, 0);
    g_snl_Interface->posSet(snl_, &zero);
}

void musicLog(i32 music, i32 priority, i32 what, OBJ* object) {
    FlowEvent e;
    e.kind = FlowEvent::kMusic;
    e.a = music;
    e.b = priority;
    e.c = what;
    e.object = object;
    flowLogAdd(e);
}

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
