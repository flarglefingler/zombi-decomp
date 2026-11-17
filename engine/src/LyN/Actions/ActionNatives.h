#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// The ACT_* natives of the AI function table (Abi/AiFunctionTable.h), on an action kit modifier
// (Actions/ActionModifier.h). As the DLL pushes them: `tree` is 0 for the component's own tree (+0xFF0,
// 0x75BAB0) or an item's tree as ACT_TreeGet returns it; `node` is a node's pointer, as
// ACT_NodeAdd returns it. The exe dereferences both as given; here a handle that isn't the
// component's gives the default and changes nothing.
namespace LyN::Actions {

void ACT_CurMBMoveGet(MDF* kit, Gear::Vec3* out);                                     // 48
void ACT_CurMBRotGet(MDF* kit, Gear::Vec3* out);                                      // 49

// 39, 0x7F75F0 -> 0x77BCB0: the current action node's father is a blend node (type 6)
i64 ACT_CurIsBlending(MDF* kit);
i64 ACT_CurFinished(MDF* kit);
i64 ACT_CurGet(MDF* kit);

// 159, 0x7FB660: the item's track list's m_speed (0 for an item with a tree, 0x836830) times its
// f32_FreqMul
f32 ACT_ItemSpeedGet(MDF* kit, i64 action, i64 item);

// 2386, 0x830570: the node's magic-box move over its last goForward (its +0x50's T row, +0x80)
void ACT_NodeMBMoveGet(MDF* kit, i64 tree, i64 node, Gear::Vec3* out);
void ACT_MBFinalPosGet(MDF* kit, i64 action, i64 item, Gear::Vec3* out);                 // 96

// 2698, 0x7F67A0: the bone's own transform (its channels in the item's track list, by hash) at
// `time` past the item's start; 1 for an item that plays a track list, 0 otherwise (out untouched)
i64 ACT_ActionItemBonePosGet(MDF* kit, i64 action, i64 item, f32 time, i64 bone, Gear::Mat4* out);
i64 ACT_NodeActionGet(MDF* kit, i64 tree, i64 node);                                    // 123
void ACT_NodeActionSet(MDF* kit, i64 tree, i64 node, i64 action, i64 flags);            // 126

// 53, 0x7F8080: the current action node (+0x10B4) plays the action (0x77BE50); [I] its network
// replica's part (the object's class-0x2D modifier, 0x61DAC0) isn't mirrored: single player
void ACT_CurSet(MDF* kit, i64 action, i64 flags);
void ACT_NodeActionSpeedSet(MDF* kit, i64 tree, i64 node, f32 speed);                   // 127
i64 ACT_NodeAdd(MDF* kit, i64 tree, i64 type, i64 parent);                              // 128
f32 ACT_NodeRatioGet(MDF* kit, i64 tree, i64 node);                                     // 152
void ACT_NodeRatioSet(MDF* kit, i64 tree, i64 node, f32 ratio);                         // 153
void ACT_TreeClear(MDF* kit);                                                           // 157
i64 ACT_TreeGet(MDF* kit, i64 node, i64 item);                                          // 158
i64 ACT_ActionCustomBitGet(MDF* kit, i64 action, i64 item);                             // 1954
i64 ACT_ActionExists(MDF* kit, i64 action);                                             // 1957
void ACT_CurActionNodeSet(MDF* kit, i64 node);                                          // 1965
void ACT_TreeVarFloatSet(MDF* kit, i64 tree, i64 key, f32 value);                       // 2272
i64 ACT_NodeActionIsFinished(MDF* kit, i64 tree, i64 node);                             // 2476
i64 ACT_NodeActionIsTransition(MDF* kit, i64 tree, i64 node);                           // 2695
i64 ACT_NodeActionNextGet(MDF* kit, i64 tree, i64 node);                                // 2696
i64 ACT_TreeVarExists(MDF* kit, i64 tree, i64 key);                                     // 2711
i64 ACT_ItemCurGet(MDF* kit);                                                           // 72
i64 ACT_ActionItemsNbGet(MDF* kit, i64 action);                                         // 1960
void ACT_KitMerge(MDF* kit, MDF* source, i64 flags, i64 from, i64 to);              // 95
f32 ACT_ActionDurationGet(MDF* kit, i64 action, i64 item);                              // 1956

// The signals the anims crossed this frame (Actions/ActionSignals.h): `list` a list id (2000 sounds,
// 1002 footsteps...), `index` one of its ACT_CurNumSignalsGet signals.
i64 ACT_CurNumSignalsGet(MDF* kit, i64 list);                                           // 2328
i64 ACT_CurSignalIdIdGet(MDF* kit, i64 list, i64 index);                                // 2329
i64 ACT_CurSignalTypeGet(MDF* kit, i64 list, i64 index);                                // 2330
f32 ACT_CurSignalWeightGet(MDF* kit, i64 list, i64 index);                              // 2331
f32 ACT_CurSignalLengthGet(MDF* kit, i64 list, i64 index);                              // 2333
i64 ACT_CurSignalFlagsGet(MDF* kit, i64 list, i64 index);                               // 2334
i64 ACT_CurSignalInvokingActionGet(MDF* kit, i64 list, i64 index);                      // 2336
i64 ACT_CurSignalSoundIdGet(MDF* kit, i64 list, i64 index);                             // 38
i64 ACT_CurSignalSoundIsStopOnOut(MDF* kit, i64 list, i64 index);                       // 2701
i64 ACT_CurSignalSoundModifierRankGet(MDF* kit, i64 list, i64 index);                   // 2702
i64 ACT_CurSignalSoundChannelGet(MDF* kit, i64 list, i64 index);                        // 2705
i64 ACT_CurSignalSoundBankGet(MDF* kit, i64 list, i64 index);                           // 2718

}  // namespace LyN::Actions
