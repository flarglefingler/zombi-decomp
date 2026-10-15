#include "rabbids/music/music_manager.h"

#include "rabbids/flow/flow_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"

namespace rabbids {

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

void MusicManager::zd_Init() {
    // 0x102BBBB0 (the managers' block has no null check)
    if (AIManager* m = AIManager::instance()) m->musicSet(this);
    // 0x102BBA40: the object's SNL modifier of ID 0, no music, no priority
    snl_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kMusicComponent, 0);
    priority_ = -1;
    current_ = -1;
}

void MusicManager::update(f32) {
    // 0x102BBB50
    if (!snl_) snl_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kMusicComponent, 0);
    if (snl_ && g_snl_Interface && g_snl_Interface->zd_StatusGet(snl_) == 0) {
        current_ = -1;
        priority_ = -1;
    }
}

void MusicManager::play(i32 id, i32 priority, i32 priorityPlaying, core::Vec3 position) {
    // 0x102BBA80 (signed compares)
    const bool plays = id != current_ && priority > priority_;
    zd_MusicLog(id, priority, plays ? 1 : 0);
    if (!plays) return;
    priority_ = priorityPlaying;
    current_ = id;
    if (!snl_ || !g_snl_Interface) return;
    g_snl_Interface->zd_Start(snl_, u32(id));     // vt+0xC
    g_snl_Interface->zd_PosSet(snl_, &position);  // vt+0x18
}

void MusicManager::stop(i32) {
    // 0x102BBAD0: the test reads the current music's id where a priority would be expected
    // (known-bugs #159): (id + 1) > its priority. The music 0, ZombiU_Musics.sld's Mus_Silence.set,
    // is changed to through its transition, at the zero vector (DAT_1039A3B0)
    const bool stops = current_ != 0 && current_ + 1 > priority_;
    zd_MusicLog(current_, priority_, stops ? 2 : 3);
    if (!stops) return;
    priority_ = 0;
    current_ = 0;
    if (!snl_ || !g_snl_Interface) return;
    const core::Vec3 zero{};
    g_snl_Interface->zd_Start(snl_, 0);
    g_snl_Interface->zd_PosSet(snl_, &zero);
}

void zd_MusicLog(i32 music, i32 priority, i32 what, zd_OBJ* object) {
    zd_FlowEvent e;
    e.kind = zd_FlowEvent::kMusic;
    e.a = music;
    e.b = priority;
    e.c = what;
    e.object = object;
    zd_FlowLogAdd(e);
}

}  // namespace rabbids
