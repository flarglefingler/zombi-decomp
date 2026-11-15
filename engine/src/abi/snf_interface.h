#pragma once

#include "abi/handles.h"

// snf::Interface: the sound fields' interface (the name the DLL asks the registry for, string
// 0x1031A148; the exe's object has the vtable 0xC90010; the DLL keeps it in 0x1039A120). A field is
// the object's sound field modifier (component class 23, .snf: OBJ_MDFGet(object, 0x17, 0)); its
// layers are 0 (the ambience) and 1 (the mix); a bind is a door between two of a layer's areas, by
// its UID (0x8000xxxx). Slots are the original's; zd_ names because the methods' own aren't known.
// docs/formats/sound.md, Sound fields; docs/gpe/doors.md 9.2.
namespace snf {

class Interface {
public:
    // vt+0xC (0x6E5AB0 -> 0x6DDBA0): the UID of the current area, or -1.
    virtual i32 zd_AreaCurrentGet(zd_MDF* field, u32 layer) = 0;

    // vt+0x14 (0x6E5AF0 -> 0x6DDBE0): the UIDs of the four area slots in a layer in state 2 or 3 (−1 for an
    // empty one: the two sides of the bind, and the two of a second bind beside it), and how many hold one.
    virtual i32 zd_BindAreasGet(zd_MDF* field, u32 layer, i32 (&areas)[4]) = 0;

    // vt+0x10 (0x6E5AD0 -> 0x6DDCB0): the UID of the bind the listener is in on the layer, −1 when
    // it's in none (or the layer is past 1).
    virtual i32 zd_BindCurrentGet(zd_MDF* field, u32 layer) = 0;

    // vt+0x18 (0x6E5B10 -> 0x6DDD10): the layer's progression through that bind (+0x58: 0 on its
    // first side, 1 on its second), 0 for a layer past 1.
    virtual f32 zd_ProgressionGet(zd_MDF* field, u32 layer) = 0;

    // vt+0x1C (0x6E5B90 -> 0x771DF0, 0x779A90): the open level of the layer's bind of that UID (its
    // shape's +0x60, clamped to 0..1), which steepens the cross-fade through it (0x84C080).
    virtual void zd_BindOpenSet(zd_MDF* field, u32 layer, i32 bind, f32 level) = 0;

    // vt+0x24 (0x6E59C0 -> 0x6DD800): the UID of the layer's area under the world point: the ray down from
    // it (the field's +0x290 deep, the one the listener's area uses, 0x6DD790) onto the field's area
    // mesh, the layer's UID of the triangle hit (0x511E00, & 0xFFFF); −1 when it hits none. The sound
    // manager's weapon switch asks it at the gun (0x102A46C0).
    virtual i32 zd_AreaFind(zd_MDF* field, u32 layer, const core::Vec3* point) = 0;

    // vt+0x28 (0x6E5A80 -> 0x6DD8F0): the UID of the layer's first bind, in its sorted order, whose
    // shape holds the world point, at most `height` above its box (0x6DE010); −1 for none.
    virtual i32 zd_BindFind(zd_MDF* field, u32 layer, const core::Vec3* point, f32 height) = 0;

protected:
    ~Interface() = default;
};

}  // namespace snf
