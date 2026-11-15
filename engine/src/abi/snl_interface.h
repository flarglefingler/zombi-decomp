#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// snl::Interface: the music's interface (the name the DLL asks the registry for; the exe's
// snl::Implementation, made by 0x60A2F0, vtable 0xC8FFA4, kept in DAT_00DAC930; the DLL keeps it in
// 0x1039A124). The music is an object's SNL modifier (component class 0x29, .snl: OBJ_MDFGetByID
// (object, 0x29, 0)), _kit_interne's Mng_Music.obj's; an entry is asked for by its name, the music
// id. Slots are the original's; zd_ names because the methods' own aren't known (the SNL's natives'
// are SNL_Start, SNL_Stop, SNL_StatusGet, SNL_PosSet). docs/formats/sound.md, Music.
namespace snl {

class Interface {
public:
    // vt+0xC (0x6E5920 -> 0x778D20, SNL::i_StartRq): the entry of that name started, or changed to;
    // true when an instance started
    virtual bool zd_Start(zd_MDF* snl, u32 name) = 0;

    // vt+0x10 (0x6E5960 -> 0x779090, SNL::i_StopRq): everything stopped
    virtual void zd_Stop(zd_MDF* snl) = 0;

    // vt+0x14 (0x6E58F0, SNL::i_GetStatus): 1 while it has a current or a next sound, else 0
    virtual i32 zd_StatusGet(zd_MDF* snl) = 0;

    // vt+0x18 (0x6E5980 -> 0x762DC0, SNL::SetSoundPosition): the position its sounds play at
    virtual void zd_PosSet(zd_MDF* snl, const core::Vec3* position) = 0;

protected:
    ~Interface() = default;
};

}  // namespace snl
