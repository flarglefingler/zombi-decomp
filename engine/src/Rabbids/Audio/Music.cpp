#include "Rabbids/Audio/Music.h"

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Reflection/Reflection.h"

// Music (source): the background music of the game.
// MusicManager plays one music at a time through the SNL modifier of its object (the sound system's music
// player) and keeps the id and priority of what plays; MusicPlayer is the level object that, once its start
// tests pass and its delay has run, asks the manager for its music, and stops it when its stop tests pass.
// musicLog() feeds the tools' event log (ZOMBI --headless --music). No table slot of its own: both classes
// are AI models found through the AI manager. docs/formats/sound.md, Music.
//
// Was: MusicManager.cpp, MusicPlayer.cpp. The classes keep their comments below, with the addresses
// and markers.

namespace Rabbids {

namespace {
constexpr i64 kMusicComponent = 0x29;  // SNL

// The music 0 of ZombiU_Musics.sld, Mus_Silence.set (0x102BBAD0)
constexpr i32 kSilenceMusic = 0;

// What musicLog's `what` says (FlowEvent::kMusic, Abi/Inspection.h)
constexpr i32 kLogRequestRefused = 0;     // the manager refused a music request
constexpr i32 kLogRequestStarted = 1;     // the manager started the music asked for
constexpr i32 kLogSilenceStarted = 2;     // the manager's stop started the silence
constexpr i32 kLogStopRefused = 3;        // the manager's stop did nothing
constexpr i32 kLogStartTestsPassed = 4;   // a MusicPlayer's start tests passed (the delay starts)
constexpr i32 kLogPlayerAsks = 5;         // a MusicPlayer asked the manager for its music
constexpr i32 kLogStopTestsPassed = 6;    // a MusicPlayer's stop tests passed (it asks the manager to stop)

// MusicPlayer::state(): where the player is (+0x270)
constexpr i32 kStateWaiting = 0;
constexpr i32 kStatePlayed = 1;
constexpr i32 kStateStopped = 2;

// m_Operator / m_OperatorStop: how the two tests of a pair combine
constexpr i32 kOperatorBoth = 0;    // both tests must pass (an empty trigger passing)
constexpr i32 kOperatorEither = 1;  // either test passing is enough (an empty one not counted)

// The number of tests in a pair (m_Test1 + m_Test2, m_TestStop1 + m_TestStop2)
constexpr i32 kTestsInPair = 2;

constexpr f32 kMillisecondsPerSecond = 1000.0f;  // music_Delai's seconds, logged in milliseconds
}  // namespace

MusicManager::MusicManager(const reflx::View&) {}

MusicManager::~MusicManager() {
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->music() == this)
        aiManager->musicSet(nullptr);
}

MusicManager* MusicManager::instance() {
    AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->music() : nullptr;
}

void MusicManager::init() {
    // 0x102BBBB0 (the managers' block has no null check)
    if (AIManager* aiManager = AIManager::instance()) aiManager->musicSet(this);

    // 0x102BBA40: the object's SNL modifier of ID 0, no music, no priority
    snl_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kMusicComponent, 0);
    priority_ = -1;
    current_ = -1;
    followedCue_ = -1;
    personal_ = false;
}

void MusicManager::managerUpdate(f32) {
    // 0x102BBB50
    if (!snl_) snl_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kMusicComponent, 0);

    if (snl_ && g_snl_Interface && g_snl_Interface->statusGet(snl_) == 0) {
        current_ = -1;
        priority_ = -1;
    }
}

void MusicManager::play(i32 id, i32 priority, i32 priorityPlaying, Gear::Vec3 position, bool level) {
    // 0x102BBA80 (signed compares)
    const bool plays = id != current_ && priority > priority_;
    musicLog(id, priority, plays ? kLogRequestStarted : kLogRequestRefused);
    if (!plays) return;

    personal_ = !level;
    if (personal_) followedCue_ = -1;
    priority_ = priorityPlaying;
    current_ = id;
    if (!snl_ || !g_snl_Interface) return;

    g_snl_Interface->start(snl_, u32(id));     // vt+0xC
    g_snl_Interface->posSet(snl_, &position);  // vt+0x18
}

void MusicManager::followLevelCue(i32 id) {
    // The host already resolved priorities. Never restart a finished one-shot
    // on the next snapshot, or interrupt a local death/recap.
    if (id < 0 || id == followedCue_ || levelCue() < 0 || !snl_ || !g_snl_Interface) return;
    followedCue_ = id;
    if (levelCue() == id) return;
    priority_ = -1;
    play(id, 0, 0, {}, true);
}

void MusicManager::stop(i32) {
    // 0x102BBAD0: the test reads the current music's id where a priority would be expected
    // (known-bugs #159): (id + 1) > its priority. The music 0, ZombiU_Musics.sld's Mus_Silence.set,
    // is changed to through its transition, at the zero vector (DAT_1039A3B0)
    const bool stops = current_ != kSilenceMusic && current_ + 1 > priority_;
    musicLog(current_, priority_, stops ? kLogSilenceStarted : kLogStopRefused);
    if (!stops) return;

    personal_ = false;
    priority_ = 0;
    current_ = kSilenceMusic;
    if (!snl_ || !g_snl_Interface) return;

    const Gear::Vec3 zero{};
    g_snl_Interface->start(snl_, 0);
    g_snl_Interface->posSet(snl_, &zero);
}

void musicLog(i32 music, i32 priority, i32 what, OBJ* object) {
    FlowEvent event;
    event.kind = FlowEvent::kMusic;
    event.a = music;
    event.b = priority;
    event.c = what;
    event.object = object;
    flowLogAdd(event);
}

MusicPlayer::MusicPlayer(const reflx::View& values)
    : m_Test1(values.structField("m_Test1")), m_Test2(values.structField("m_Test2")),
      m_TestStop1(values.structField("m_TestStop1")), m_TestStop2(values.structField("m_TestStop2")) {
    // 0x10250790's fields (the constructor 0x10250440 sets none of them: the class's .rflxi gives
    // music_ID -1, music_Priority_Playing -1, the others 0)
    const Tuning tuning(values, kClassName);
    m_Operator = tuning.readInt("m_Operator");
    m_TestStop = tuning.readInt("m_TestStop");
    m_OperatorStop = tuning.readInt("m_OperatorStop");
    m_Persistant = tuning.readInt("m_Persistant");
    music_ID = tuning.readInt("music_ID");
    music_Priority = tuning.readInt("music_Priority");
    music_Priority_Playing = tuning.readInt("music_Priority_Playing");
    music_Delai = tuning.readFloat("music_Delai");
    AlreadyPlayed = tuning.readBool("AlreadyPlayed");

    for (size_t i = 0, count = values.arraySize("m_ExecutionTriggers"); i < count; i++)
        m_ExecutionTriggers.emplace_back(values.element("m_ExecutionTriggers", i));
}

void MusicPlayer::reset() {
    // 0x10250750
    state_ = kStateWaiting;
    timer_ = 0;
    pending_ = false;
}

void MusicPlayer::init() {
    for (ai::Trigger* trigger : {&m_Test1, &m_Test2, &m_TestStop1, &m_TestStop2}) trigger->bind(modifier);
    for (ai::Trigger& trigger : m_ExecutionTriggers) trigger.bind(modifier);
}

bool MusicPlayer::passed(const ai::Trigger& trigger, bool* empty) {
    // The trigger's method (+0x28): without one the trigger is empty; else its run (0x102FE8D0), any
    // non-zero result passing (-1 too: a method whose instance is missing). [I] A trigger whose
    // object and class were found but whose method the gamecode doesn't mirror has no method here,
    // where the original has one: it's taken as a test that doesn't pass rather than as an empty
    // one, which an AND would let through (docs/deviations.md T175)
    if (trigger.hasMethod()) {
        *empty = false;
        return trigger.run() != 0;
    }

    *empty = !(trigger.modifier() && trigger.operation());
    return false;
}

void MusicPlayer::update(f32 dt) {
    // 0x10250520. The start tests while it hasn't played (or always, m_Persistant): with m_Operator 0
    // both must pass (an empty trigger passing), with 1 either (an empty one not counted); any other
    // value never starts
    if (m_Persistant != 0 || state_ == kStateWaiting) {
        i32 count = 0;

        for (const ai::Trigger* trigger : {&m_Test1, &m_Test2}) {
            bool empty = false;
            const bool testPassed = passed(*trigger, &empty);

            if (empty ? m_Operator == kOperatorBoth : testPassed) count++;
        }

        if ((m_Operator == kOperatorBoth && count == kTestsInPair) || (m_Operator == kOperatorEither && count != 0)) {
            if (!pending_) musicLog(music_ID, i32(music_Delai * kMillisecondsPerSecond), kLogStartTestsPassed, object);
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

            if (MusicManager* musicManager = MusicManager::instance()) {
                state_ = kStatePlayed;
                if (music_Priority_Playing == -1) music_Priority_Playing = music_Priority;

                musicLog(music_ID, music_Priority, kLogPlayerAsks, object);
                if (!CoopLink::guest())
                    musicManager->play(music_ID, music_Priority, music_Priority_Playing,
                                       object ? object->posGet() : Gear::Vec3{}, true);
                AlreadyPlayed = true;

                for (const ai::Trigger& trigger : m_ExecutionTriggers)
                    if (trigger.hasMethod()) trigger.run();  // (its +0x28 tested)
            }
        }
    }

    // The stop, once played, with m_TestStop: both tests passing (an empty one passing) with
    // m_OperatorStop 0. With 1 the stop is never asked for (an empty second trigger returns at once,
    // and only the operator 0 stops: docs/known-bugs.md #158)
    if (m_TestStop == 0 || state_ != kStatePlayed) return;

    i32 count = 0;
    bool empty = false;
    bool testPassed = passed(m_TestStop1, &empty);

    if (empty ? m_OperatorStop == kOperatorBoth : testPassed) count = 1;

    testPassed = passed(m_TestStop2, &empty);
    if (empty) {
        if (m_OperatorStop != kOperatorBoth) return;
        count++;
    } else if (testPassed) {
        count++;
    }

    MusicManager* musicManager = MusicManager::instance();
    if (m_OperatorStop == kOperatorBoth && count == kTestsInPair && musicManager) {
        musicLog(music_ID, music_Priority, kLogStopTestsPassed, object);
        if (!CoopLink::guest()) musicManager->stop(music_ID);
        state_ = kStateStopped;
    }
}

}  // namespace Rabbids
