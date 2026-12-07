// Puppet.h: rabbids::Puppet, the body an actor drives (the class comment below has the details). Its fields are the
// DLL's layout (0x2B0 bytes, offsets in the comments), so the order of the members is not ours to change. The member
// functions are in Puppet.cpp (the actor, categories, sounds, weapon, placement), PuppetEffects.cpp (the effects and
// the water) and PuppetRagdoll.cpp (the signals and the ragdoll). The subclasses (HumanPuppetFPS, the survivors',
// BunnyPuppet, BaseEnemy_Puppet, Weapon_Puppet) override the virtual ones. docs/player.md, Objects and frame order.

#pragma once

#include <utility>
#include <vector>

#include "Abi/AiModel.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Puppet/PuppetActions.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Puppet/Steering.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::Puppet (hash 0x83535F61, size 0x2B0, registration 0x10276CF0, constructor 0x102708B0,
// vtable 0x10347290; base rabbids::AIBasic): a body an actor drives, the AI of the puppet object
// (the player's first-person body, rabbids::HumanPuppetFPS; a zombie's, rabbids::BunnyPuppet). It
// holds the actor it's the puppet of, the target the actor resolved its command into, its object's
// action kit and the action it plays (puppet_actions.h), the category its generic actions are
// looked up with, its object's skeleton, DYN and table, the ground timer, its sounds (the sound
// helper on its object's sound kits, the footsteps' and the animation signals'), and the objects
// its DYN doesn't collide with. docs/player.md, Objects and frame order; docs/gameplay/zombies.md
// 7.1.
struct ZombieState;  // Abi/Inspection.h

namespace sharedLib {
class SoftCol;
}

namespace Rabbids {

class Entity;
class GenericActionMap;
class Weapon_Entity;

class Puppet : public ai::Model {
public:
    // --- The actor (+0xBC) ---
    // 0x10274B00: the actor it's the puppet of; the object's apply and render ranks are the
    // actor's + 1 (OBJ_ApplyRankGet / OBJ_RenderRankGet), so it runs right after the actor's.
    void setActor(Entity* actor);
    Entity* entity() const { return actor_; }

    // vt+0x68 (0x10274490, its actor's puppet release, 0x1025C270): no weapon (vt+0x188(0)); an
    // awake ragdoll (+0x280 without +0x281) taken off the enemy manager's count; +0x280 off, +0x281
    // on; its own list off (+0x1C8), stopped and item 0x52 asked for (0x10274E90), as 0x10274FB0
    void stop();

    // vt+0x84 (0x1005CD60; the survivors' 0x10071BF0, Rabbids/Puppet/HumanPuppet.h): its object
    // applied and rendered, or not (its actor's vt+0x54, 0x1025B820). Weapon_Puppet's
    // 0x1005CDA0 also controls its linked effects and cartridges.
    virtual void controlSet(bool apply, bool render);

    // vt+0x94 (0x1006DF50): the puppet of a kind (0 any, 1 first person, 2 third person): this one
    // (the first-person puppet's and the weapons' answer for their own kind only)
    virtual Puppet* puppetOfKind(int kind) { return (void)kind, this; }

    // --- The actions (+0xE4..+0x21C; Rabbids/Puppet/PuppetActions.h) ---
    PuppetActions& actions() { return actions_; }
    const PuppetActions& actions() const { return actions_; }

    // vt+0x128 (Puppet::PlayAction 0x10273710; the first-person puppet's 0x100762D0 arms its idle
    // variations after it)
    virtual void playAction(i32 action, bool b1, bool b2, i32 flags) { actions_.play(action, b1, b2, flags); }

    // vt+0x12C (Puppet::StopAction 0x10273800; the survivors' 0x10072350 hands it on)
    virtual void stopAction(i32 action) { actions_.stop(action); }

    // vt+0x130 (Puppet 0x10273580; the survivors' 0x10072300 hands it on to their other puppet): no
    // action, its end callback forgotten (PuppetActions::cancel)
    virtual void actionsCancel() { actions_.cancel(); }

    // 0x10273850: the generic action asked for (+0x21C) forgotten and its action stopped, when
    // it's `generic`
    void stopGenericAction(i32 generic) {
        if (actions_.generic() != generic) return;
        actions_.genericForget();
        stopAction(actions_.action());
    }

    // 0x102731E0: an action's length (ACT_ActionDurationGet of the kit action it resolves to,
    // vt+0x148, every item), 0 without a kit or the action
    f32 actionDuration(i32 action) const;

    // 0x10273050: the bone `hash`'s own transform in the kit action's item at `time`
    // (ACT_ActionItemBonePosGet on the kit, +0xE4; the action as given, not resolved)
    void actionBone(u32 hash, i32 action, i32 item, f32 time, Gear::Mat4& out) const;

    // 0x10272F90: the kit has the action (with `withItems`, and items); true without a kit
    bool hasAction(i32 action, bool withItems) const;

    // --- The weapon it holds (+0x27C; docs/gameplay/melee.md 2.3) ---
    // vt+0x188 (Puppet::SetWeapon 0x10275AF0; the first-person puppet's 0x1007B350 -> 0x10072C20
    // adds its other puppet's, none, and the weapon's recoil curves, HumanPuppetFPSMotion.cpp): without a
    // table or a skeleton only kept; else the old link undone (TBL_LinkDestroy) and the old weapon
    // let go (vt+0x12C(0)); the weapon's puppet of this one's kind (vt+0x94(+0x288)) linked to the
    // bone of its attach (m_Weapon_AttachmentBoneIndexes[0x10053460]: 0 LeftProp1, 1 RightProp1, 2
    // MagicBox) with a uniform scale m_Debug_WeaponScale / m_Debug_Scale (TBL_LinkCreate,
    // TBL_LinkOffsetSet), and held (vt+0x12C(this)). [I] The weapon's vt+0xA0 with vt+0x154(−1)
    // (the viewports' masks) isn't mirrored.
    virtual void weaponSet(Weapon_Entity* newWeapon);
    Weapon_Entity* weapon() const { return weapon_; }

    // vt+0x198 (0x1005D350): the kit merge asked for (+0x2A8), which the next update does
    void kitMergeRequest(bool on) { kitMergeRequested_ = on; }

    // 0x10273FC0: pafs don't touch it: +0x260 set (0x102713F0 ors flags in; [I] its callers aren't
    // traced, 0 here), the game flow's sequences running (0x10288D60, [I] none), or signal list 1014
    // live now
    static constexpr i64 kPafImmuneSignalList = 0x3F6;  // list 1014
    bool pafImmune() const { return pafFlags_ != 0 || signalNow(kPafImmuneSignalList); }

    // vt+0x140 (0x10273790): plays the kit action its generic-action map gives `generic` for the
    // category (+0x130, its parents +0x134), through vt+0x128 without the variation pick
    void playGenericAction(i32 generic, bool b1, bool b2, i32 flags);

    // 0x1025BCF0's lookup (0x100D14C0 with the category, no pick kept): the kit action `generic`
    // maps to, −1 without a map
    i32 genericLookup(i32 generic) const;

    // vt+0x13C, 0x10273630: a variable in item 0, only while the requested action plays.
    void actionVariableSet(i32 action, i32 variable, f32 value);

    // --- The category (+0x130) and its tree (+0x134) ---
    // FUN_102720B0: the category is `c`, or one of its ancestors in the tree is
    bool category(i32 categoryId) const;
    i32 categoryCurrent() const { return category_; }

    // vt+0x120 (Puppet 0x10272100: the category set as it is; BunnyPuppet 0x100865C0 picks a
    // random child, Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h)
    virtual void categorySet(i32 c) { category_ = c; }

    // vt+0x124 (0x1005E910): 0, the category a placement gives back
    virtual i32 categoryDefault() const { return 0; }

    // --- The target (+0x68) ---
    // vt+0x110 (0x10072770 / 0x1005ED30): the target the actor resolved from its command this frame
    // (0x1025B300, Rabbids/Entity/EntityCommand.h)
    virtual void targetSet(const SteeringTarget& t) { target_ = t; }
    const SteeringTarget& target() const { return target_; }

    // The block the steering points at (+0x1C4 -> +0x68), which its wobble and Bezier write
    SteeringTarget& targetMutable() { return target_; }

    // +0xC0: the move the steering's error correction made this frame (0x1027F6C0), which the
    // actor's follow takes off (0x1025B140)
    void steeringCorrectionSet(Gear::Vec3 move) { steeringCorrection_ = move; }
    Gear::Vec3 steeringCorrection() const { return steeringCorrection_; }

    // +0xD4: the sight the interactions' walk-in (0x101049C0) last gave the player's puppet once it
    // stood at its point; the constructor (0x102708B0) and the reset (0x10276570) zero it. [I] No
    // reader of the word turned up in the DLL (a scan of every use of the displacement), so it is
    // kept, not used (docs/deviations.md T330).
    void keptSightSet(Gear::Vec3 sight) { keptSight_ = sight; }
    Gear::Vec3 keptSight() const { return keptSight_; }

    // vt+0x118: the custom flags the steering reads (the Puppet's 0x10271EC0, the current item's;
    // BunnyPuppet's 0x10086540 adds 0x16000 with a command)
    virtual u32 customFlags() const { return actions_.customFlags(); }

    // vt+0x11C: the magic box's move this frame in the world's axes (the Puppet's 0x10271FE0;
    // BunnyPuppet's 0x10086590 takes the compass rose's with a command)
    virtual Gear::Vec3 mbMove() { return actions_.mbMove(object); }

    // vt+0xD8: placed by a target block (the first-person puppet's 0x1007A850, rabbids/
    // Player/HumanPuppetFPS/HumanPuppetFPS.h; BaseEnemy_Puppet's 0x100D0360), Puppet 0x10275080's part first (placeObject)
    virtual void place(const SteeringTarget& cmd) { placeObject(cmd); }

    // 0x10275080: the sight and banking (object vt+0x30), the position as a move from the old one
    // (OBJ_OldPosGet, OBJ_PosSetCut and vt+0x1C), or placed with the block's +0x51 (OBJ_PosSetCut);
    // the object's MOTION bodies moved (OBJ_MDFGet class 0x44 -> physics vt+0x2C -> vt+0x40: not
    // mirrored); the target (+0x68) the block
    void placeObject(const SteeringTarget& command);

    // FUN_10272BF0: the steering follows the target (else it slows down, 0x102808F0): category
    // 0, 4, 5 or 3, and with a playable actor (vt+0xAC -> vt+0x12C), an action asked for with b1
    // (+0xF5), or not playing yet and not kept (+0xF6), or one whose animation has signal list 6005
    // now (the vault's last part); without one, the categories and +0x1F0.
    bool hasCommand();

    // vt+0xFC: the look direction (the first-person puppet's 0x10076670: the view's; BaseEnemy_Puppet's
    // 0x100CF040: its head's horizontal sight)
    virtual Gear::Vec3 look() = 0;

    // vt+0xB0: its velocity (BunnyPuppet's 0x1008D710: the steering's measured one). [I] The other
    // puppets' aren't mirrored: zero.
    virtual Gear::Vec3 steeringVelocity() const { return {}; }

    // +0x1F0: what 0x10272BF0 answers for a puppet without a playable actor, set by the path
    // following (0x100A7970: whether its link action is over, 0 when it stops)
    void commandedSet(bool on) { commanded_ = on; }

    // vt+0x64 (0x1005D260; the first-person puppet's 0x10071CC0): the current action's animations
    // crossed signals of `list` this frame (ACT_CurNumSignalsGet > 0)
    virtual bool signalNow(i64 list) const;

    // 0x100F5080: the current action has a signal of `list` with the id `id` (and, unless `flags`
    // is −1, a flag of `flags`)
    bool signalIdNow(i64 list, i64 id, i64 flags) const;

    // +0x288: the puppet's kind (1 first person, 2 third person), which the camera's view reads;
    // SetupPuppets (0x100E47B0) and the weapon's (0x10059200) give the puppets they make theirs
    int kind() const { return kind_; }
    void kindSet(int kind) { kind_ = kind; }

    // --- The views it shows in (+0x230) ---
    // vt+0x150 (Puppet 0x1005EC80; the survivors' 0x100726C0, the weapons' 0x1005ECC0, which hand
    // the complement to their other puppet): +0x230 = (+0x230 & ~mask) | (value & mask), set on the
    // object's visuals (OBJ_SetViewportVisibility(+0x230, ~+0x230): their bits become +0x230's). The
    // entities' vt+0xA0 (0x100574D0) reaches it
    virtual void viewportSet(u32 value, u32 mask);

    // vt+0x154 (0x1005E990): +0x230 (0xFFFF from the constructor 0x102708B0)
    u32 viewportMask() const { return viewportMask_; }

    // vt+0xA0: what it takes over from the puppet of its actor it replaces (SetupPuppets 0x100E47B0,
    // the weapon's 0x10059200): Puppet's 0x1005EE10, the recorded sound's items (+0x1E0..+0x1EC)
    virtual void stateFrom(Puppet& old);

    // vt+0x14C (Puppet 0x10275430, the weapons' too: its object's visuals, `shapes` not read; the
    // first person's 0x1007B210: its table's shape objects; the third person's 0x1007F7D0): the
    // depth range (VIS_DrawMaskSet 0x100) set or cleared
    virtual void depthRangeSet(bool on, bool shapes);

    // 0x10275210: whether any visual (class 3) of the table's shape objects, or without a table of
    // the object's own, has the depth range (draw mask bit 0x100) -- what depthRangeSet reads back
    bool hasDepthRange() const;

    // vt+0x190 (vt+0x194, 0x1005D330, reaches it): the kit merge (the survivors': the held weapon's
    // kit into theirs); nothing in the base
    virtual void kitMerge() {}

    // 0x10272E80(old): the action the old puppet plays played (its generic action through vt+0x140,
    // else the action through vt+0x128, each with its +0xF5 / +0xF6 and flag 4) from the old node's
    // ratio, with its end callback, generic action and update delegate; else this one's stopped
    // (vt+0x12C)
    void actionTakeOver(const Puppet& old);

    // --- The object's modifiers (the init 0x10275DC0, +0x1F8..+0x200) ---
    MDF* dyn() const { return dyn_; }            // +0x1F8
    MDF* skeleton() const { return skeleton_; }  // +0x1FC
    MDF* table() const { return table_; }        // +0x200

    // 0x10273E30: a bone's world matrix (SKL_GlobalGet on the skeleton) when the skeleton has it, else
    // the object's matrix (its vt+0x3C)
    void boneMatrixGet(u32 bone, Gear::Mat4* out) const;

    // An object the DYN doesn't collide with (0x10272350: DYN_UnColAdd, kept in +0x254) / again
    // (0x102724B0)
    void unColAdd(OBJ* uncollided);
    void unColRemove(OBJ* uncollided);

    // 0x102725E0: every one taken out of the DYN (DYN_UnColRemove) and the list emptied
    void unColClear();
    const std::vector<OBJ*>& unColList() const { return unCol_; }  // +0x254, count +0x258

    // A DYN sphere off (flag 2 set, 0x102723F0) / on (0x10272520); −1: every sphere (while
    // DYN_ZDMTypeGet gives one)
    void zdmOff(i64 index);
    void zdmOn(i64 index);

    // 0x10273E90: a bone's owner matrix when the skeleton has it, else identity (the ladder's
    // SnapBox1, 0x9BD6CFAB)
    Gear::Mat4 boneOrIdentity(u32 hash) const;

    // 0x10272150: `o` linked to the bone of its table (TBL_LinkCreate), at `offset` from it when
    // given (TBL_LinkOffsetSet); the link's serial, -1 without a table (the backpack's bag, the hammer)
    i32 boneLink(OBJ* linked, u32 bone, const Gear::Mat4* offset);

    // 0x102722D0: the link undone when the table still has it (TBL_LinkExists, TBL_LinkDestroy), -1
    void boneUnlink(i32& link);

    // --- The object ---
    Gear::Mat4 matrix() const;
    Gear::Vec3 position() const { return object->posGet(); }
    Gear::Vec3 sight() const;
    Gear::Vec3 right() const;
    Gear::Vec3 up() const;

    // --- The ground timer (+0x234) ---
    // vt+0x160 (0x10272690): 0.1 s while the DYN reports ground, counting down to 0 otherwise
    void groundTimerUpdate(f32 dt);
    f32 groundTimer() const { return groundTimer_; }

    // vt+0x164 (0x10274000): on the ground, or off it for less than the grace time
    bool onGround() const { return groundTimer_ > 0.0f; }

    // 0x10272740: on the ground (the timer above 0), with the last ground report's triangle normal
    // and speed (+0x238, +0x244); the outputs untouched otherwise
    bool groundContact(Gear::Vec3& normal, Gear::Vec3& speed) const {
        if (!(groundTimer_ > 0.0f)) return false;
        normal = groundNormal_;
        speed = groundSpeed_;
        return true;
    }

    // 0x102727A0: first wall report, followed by the ground report at the caller.
    bool wallContact(Gear::Vec3& normal, Gear::Vec3& speed) const;

    // 0x10272BA0: airborne reaction permitted outside climbs and protected actions.
    bool canFall() const;
    f32 animationSpeed() const { return speed_; }  // +0x264 (vt+0xAC, 0x1005E8F0)

    // vt+0xB4 (0x1005E9D0): at rest, its speed (vt+0xAC) at most 1e−7 (BunnyPuppet's 0x1008D780
    // asks its ragdoll first); behaviour 9's end and the actors' vt+0x74 (0x10054340) ask it
    virtual bool atRest() const;

    // vt+0x158 (0x10254C80: true; BaseEnemy_Puppet's 0x100CF020): a corpse may go cheap (the
    // actor's 0x10254F20)
    virtual bool corpseQuiet() const { return true; }
    f32 yawSpeed() const { return yawSpeed_; }      // +0x268
    f32 pitchSpeed() const { return pitchSpeed_; }  // +0x26C

    // --- The update's delegate (+0x220 its object, +0x228 its function; 0x10090BA0) ---
    // vt+0x48 (0x10272E20) calls it first in each update while it has a function: the commode's
    // follow of behaviour 0x4C (0x10106CB0), whose exit clears it (+0x220 = +0x228 = 0)
    using UpdateDelegate = void (*)(void* object);
    void updateDelegateSet(void* o, UpdateDelegate fn) {
        delegateObject_ = o;
        delegateFn_ = fn;
    }

    // --- Sounds ---
    // 0x10274DE0 (what the actor's vt+0x98 reaches): plays bank item `item` of the kit of rank
    // `kitRank` (0 the effects, PC_Gen_Sfx; 1 the voice) into `list` with the sound helper
    // (+0x148), following this object, then sets instance parameter 10 (id 0x78) on the list from
    // +0x270. docs/player.md, How the player plays a sound.
    i32 playSound(i32 item, SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank);

    // +0x1B4: the puppet's own list (what 0x10274E90 plays the brain's voices into, 0x10274FF0
    // stops)
    SoundInstanceList& ownSounds() { return ownSounds_; }

    // +0x18C: the untracked list (what the jammer's teleport voices play into)
    SoundInstanceList& wetSoundList() { return wetSounds_; }

    // vt+0xE0: its soft collision (the first-person puppet's +0x548, an enemy's +0x508); none for the
    // others
    virtual sharedLib::SoftCol* softColGet() { return nullptr; }

    // 0x102745D0: a footstep of that type (0, 1 walk left / right, 4 / 5 scuff, 6 / 7 walk foley,
    // 8 / 9 run, 10 / 11 run foley): the player's a PC_Gen_Sfx item on the surface under the object;
    // another actor's (the zombies') the walk, crawl or scuff item of its kit 0 at the foot's bone.
    void footstepPlay(i32 type);

    // The footsteps' visual effect fields (rabbids::Puppet's m_Footstep_Normal_SFXTemplate +0x48,
    // m_Footstep_Water_SFXTemplate +0x50, m_Footstep_ProbabilityCurve +0x60; null for the player)
    void footstepEffectLoad(const reflx::View& puppet);

    // 0x102728D0 (PuppetEffects.cpp): an effect object, a copy of the template (OBJ_Duplicate) with
    // its "can be destroyed" (an SFX_ParticuleAutoDestroy's), at `matrix` (else at the puppet's
    // object) or, with a bone, linked to the puppet's table on the bone with the matrix's offset from
    // it; applied and rendered, its MOTION bodies activated. Its reference (OBJ_ObjRefGet), null
    // when the template doesn't resolve. docs/gameplay/gore.md 2.3.
    OBJRef* effectSpawn(u32 templateKey, u32 bone, const Gear::Mat4* matrix, bool canBeDestroyed);

    // 0x10272820: an effect's reference let go: an SFX_ParticuleAutoDestroy object told it can be
    // destroyed and its particle systems stopped (0x1011FDF0(1, 1)), any other object destroyed
    // (OBJ_DestroyRequest); the reference cleared
    static void effectDestroy(OBJRef*& ref);

    // 0x10272890: an SFX_ParticuleAutoDestroy object's sub-effects on or off (0x1011FE80)
    static void effectActiveSet(OBJRef* ref, bool on);

    // The material animation channels of the object's Shape_Manager (0x100717C0; rabbids/
    // Puppet/Outfits/Shape_Manager.h), nothing without one: 0x102742D0 (0x1027B550: a channel on or off by region),
    // 0x102742F0 (0x1027B490: a parameter set), 0x10274290 (0x1027AB70: a parameter read, 0 without)
    virtual void effectsReset(bool start); // vt+0x18C, 0x10274510
    void channelSet(i32 channel, bool on, u32 regions);
    void channelFloatSet(i32 channel, i32 param, f32 value);
    f32 channelFloatGet(i32 channel, i32 param) const;

    // 0x10271400: a projection on a channel's entries of a region (0x10279FF0: the hit effect's wound);
    // how many entries it reached (tools), 0 without a Shape_Manager
    i32 channelProjectionAdd(i32 region, i32 channel, const TextureProjectorDesc* desc, i32 rank, bool attach);

    // 0x10274760: the surface under `position` (GMatManager's ground ray from 0.3 m up, or the
    // water's), kept (+0x1F4) and set as the Material switch of the item's play; the rain's wet
    // add. `position` becomes the hit's.
    void surfaceSoundPlay(i32 item, Gear::Vec3& position, i32 kitRank);
    i32 lastMaterial() const { return lastMaterial_; }  // +0x1F4: the footsteps' last surface

    // +0x1B4: its own list (the voices some behaviours play through the actor)
    SoundInstanceList& ownSoundList() { return ownSounds_; }

    // 0x10274E90 (what the actor's vt+0x94 reaches): 0x10274DE0's play on another object, with the
    // follow (0x10039CE0) on the list, without the recorded item
    void playSoundAt(i32 item, SoundInstanceList& list, OBJ* at, i32 switchVariable, i32 switchValue, i32 kitRank);

    // 0x10274F20 (what the actor's vt+0x90 reaches): with the own list on (+0x1C8), bank item `item`
    // of the kit of rank `kitRank` played into the sound helper's own untracked list (0x1003A180)
    // at the kit's object; the recorded item's instance kept; then instance parameter 10 (+0x270)
    // and the follow (+0x1CC) set on the helper's tracked list, not on the one it played into
    // (docs/known-bugs.md #71)
    void playItem(i32 item, i32 kitRank);
    // Ours (co-op): another player's first person's sound signal, played again on this puppet (its body here)
    void signalSoundMirror(bool start, bool held, i32 soundId, i32 rank, u32 bank);

    // 0x10274DB0 (what the actor's vt+0x9C reaches): `next` (+0x1E0) of the kit of rank `nextKitRank`
    // (+0x1E8) to play once `item`'s instance (+0x1E4, kept by playItem into +0x1EC) has ended
    // (0x10274D00, in 0x10275000)
    void playAfter(i32 next, i32 nextKitRank, i32 item) {
        nextItem_ = next;
        nextKitRank_ = nextKitRank;
        recordedItem_ = item;
    }

    // 0x10274FB0: whether the own list plays (+0x1C8); off, the list stopped (0x1003A440) and its
    // item 0x52 asked for, which the off flag keeps from playing
    void soundsAlwaysSet(bool on);

    // +0x144 / +0x145: signal lists 1001 (a hit's window) and 1008 live at the last signals' read
    // (0x10271420, from the actor's AfterPhysics_CB)
    bool hitSignal() const { return hitSignal_; }
    bool signal1008() const { return signal1008_; }

    // --- The water (Rabbids/Puppet/PuppetEffects.cpp; docs/gameplay/water.md 3) ---
    // 0x102754D0: the water ray (2 m down from 2 m above the object, mask 0x40000: the floating
    // zones' boxes) sets the depth, the surface and the material, then the ripple, splash and sounds
    // (waterUpdate). The player's runs at the object pass's end (0x1007B6D0), a zombie's after the
    // physics (0x100867A0)
    void waterRay();

    // The init's part (0x10275DC0 at 0x10275EE2): the fields back to the constructor's, the
    // ripples' references forgotten
    void waterReset();
    bool inWater() const { return inWater_; }        // +0x28C
    f32 waterDepth() const { return waterDepth_; }    // +0x294: the surface's height above the object
    f32 waterLevel() const { return waterLevel_; }    // +0x298: the surface's z + 0.02
    i32 waterMaterial() const { return waterMaterial_; }  // +0x29C: its sound id (18 water, 20 mud; −1)

    // 0x102722B0 / 0x102722C0: deep water (+0x28D) on or off (behaviour 0x58's enter and exit)
    void deepWaterSet(bool on) { deepWater_ = on; }
    bool deepWaterFlag() const { return deepWater_; }

    // Its ripples (tools): the living one's (+0x2A0) and the dead body's (+0x2A4) references held
    bool rippleHeld() const { return ripple_ != nullptr; }
    bool deadRippleHeld() const { return deadRipple_ != nullptr; }

    // 0x10273F90: in water (+0x28C) deeper than `depth`
    bool waterDepthOver(f32 depth) const { return inWater_ && depth < waterDepth(); }

    // 0x10273F60: in deep water (+0x28D), or in water deeper than 1.2 m
    bool inDeepWater() const { return deepWater_ || (inWater_ && !(waterDepth() <= 1.2f)); }

    // --- The ragdoll (Rabbids/Puppet/PuppetRagdoll.cpp; docs/gameplay/melee.md 5.3, docs/formats/
    // motion.md 5.3) ---
    // 0x10276530: a ragdoll may run: m_bAuthorizeRagdoll (+0x44), and one runs already (+0x280,
    // +0x284) or the enemy manager's awake ragdolls (+0x298) are under its cap (+0x29C)
    bool ragdollAllowed() const;

    // +0x44 m_bAuthorizeRagdoll cleared by the jammer's and the stuck zombie's tuning (0x100994A0)
    void ragdollAuthorizeSet(bool on) { m_bAuthorizeRagdoll = on; }

    // 0x10275F30 (every movement step, the corpses' switch): with the object applied (OBJ_IsApply),
    // the ragdoll's (MOTION 1) bodies in mode 0 or 2 (vt+0x14C) counted: +0x280 some, +0x282 all;
    // +0x281 idle: each counted body asleep (vt+0xD8) or disabled (vt+0xE0); on its change the
    // enemy manager's live count (+0x298) up when it wakes, down when it sleeps
    void ragdollStateUpdate();

    // 0x10276F90: each repulsive zone (vt+0x134) of the object's MOTION 0 switched (vt+0xDC) on
    // with m_bAuthorizeForcefield (+0x45) unless fully ragdolled (+0x282)
    void repulsiveZonesUpdate();

    // +0x282: fully ragdolled (0x10275F30), which list 1007, the steering's follow (0x102806F0) and
    // the rest test (0x1008D780) read
    bool ragdollFull() const { return ragdollFull_; }

    // 0x10276160(out, body, up, down, side): the sight the lying body `body` gives (its pose by
    // 0x10276320 picking its matrix's row: 1, 2 Y; 3 X; 4, 5, 6 −X; else (1, 0, 0)), made
    // horizontal and unit; (1, 0, 0) without the body
    Gear::Vec3 ragdollSight(u32 body, f32 up, f32 down, f32 side) const;

    // 0x10276080: when allowed, an effector command to the ragdoll (the object's MOTION component of
    // index 1, physics::Interface vt+0x2C -> the entity's vt+0x48) with a value (a list 3000
    // signal's length, a time): 0x32 / 0x34 / 0x36 / 0x3D clear +0x285, 0x33 / 0x35 / 0x3C / 0x3E
    // set it
    void ragdollCommand(i32 command, f32 value);

    // +0x283 / +0x284 (the hits' falls write both, the ragdolled hit +0x284, the not-upright wait
    // clears both)
    void ragdollFlagsSet(bool b283, bool b284) {
        ragdoll283_ = b283;
        ragdollUsed_ = b284;
    }

    bool ragdollUsed() const { return ragdollUsed_; }  // +0x284

    // +0x284 alone (behaviour 9, the corpses, a scripted phase's m_Ragdoll)
    void ragdollUsedSet(bool on) { ragdollUsed_ = on; }

    // Tools: the commands sent to the ragdoll since the last take, and the flags +0x280..+0x285 as
    // bits 1, 2, 4, 8, 0x10, 0x20
    std::vector<std::pair<i32, f32>> ragdollCommandsTake() { return std::exchange(ragdollCommands_, {}); }

    // Tools: the ragdoll's bodies as 0x10275F30 sees them (ZombieState's ragdollBodies ...)
    void ragdollBodies(ZombieState& out) const;
    u32 ragdollFlagsGet() const {
        return u32(ragdollSome_) | u32(ragdollIdle_) << 1 | u32(ragdollFull_) << 2 | u32(ragdoll283_) << 3 |
               u32(ragdollUsed_) << 4 | u32(ragdollLimp_) << 5;
    }

    // 0x10276320(body, up, down, side): the pose of the ragdoll's (MOTION component 1) body `body`
    // by its matrix's rows' z (vt+0x7C): 1 row X above `up`, 2 below `down`, else 4 row Y at least
    // `side`, 3 at most −`side`, else 5 / 6 by row Z's sign; 0 without the body ("Stance %s", a
    // debug print)
    i32 stanceFromBody(u32 body, f32 up, f32 down, f32 side) const;

    // 0x10273300: the length of the action the generic-action map gives `generic` for the category
    // (0x100D14C0, 0x102731E0); 0 without a map
    f32 genericDuration(i32 generic) const;

    // vt+0x5C: list 5000's signal (the animation's effect ids; nothing for the Puppet and the survivors'
    // puppets (0x1019F8A0), BunnyPuppet's 0x100861D0)
    virtual void effectSignal(i32 id) { (void)id; }

    // vt+0x58: a list-4000 signal's id (the zombie puppet's effects, 0x10086280, the third person's
    // 0x1007DA00, the first person's 0x100746F0); nothing here
    virtual void effectSpawnSignal(i32 id) { (void)id; }

    // vt+0x60: a list-7000 signal's id (the first-person puppet's pad rumble, 0x100747E0); nothing here
    virtual void rumbleSignal(i32 id) { (void)id; }

    // vt+0x80 (0x10275160, from the actor's AfterPhysics_CB, 0x1025B140): vt+0x54 (the animation's
    // signals: Puppet 0x10271420, PuppetRagdoll.cpp), then 0x10275000 (the signal sounds that
    // ended forgotten), then vt+0x7C (nothing for the puppets here).
    void afterPhysics(f32 dt);
    // Ours (co-op, docs/after-finishing/coop.md 12.23): a guest's puppet of one of the host's zombies, posed by the host's states: its
    // animation's signals are read as any puppet's (its sounds, steps and effects), but not its ragdoll commands (list 3000), which are the
    // host's simulation's, nor its random stop timers (list 1003: its actions end as the host's do)
    void coopReplicaSet(bool on) { coopReplica_ = on; }

protected:
    // vt+0x10 (0x10276570): the request's state cleared, the category tree built (45 entries: 8, 9,
    // 14, 15 random children of 6, 16, 17, 41, 43 its others; 10, 11, 12, 24, 25, 26 random children
    // of 0, 13, 27, 34, 35 its others; 38, 39, 40 random children of 27; 18..21 random children of 2,
    // 22, 23, 29..32, 42, 44 its others; 28 a child of 7; each parent marked as having children),
    // then the category set to 0 (vt+0x120), the sounds into the own list (+0x1C8), the object's
    // visuals' draw mask bit 0x1000000 cleared (VIS_DrawMaskSet), the ground timer 0.1 s and the
    // speeds and rates 0. (The first-person puppet's vt+0x10 is this one too, slot 0x10322B08.)
    void puppetReset();

    // The tree's has-children flags (+0x134's +5), for vt+0x120's tests (0x10272110) and its random
    // children (0x10271E30 with the random flag +4)
    std::vector<u8> categoryRandom_, categoryHasChildren_;

    // vt+0x54: the animation's signals (Puppet 0x10271420, PuppetRagdoll.cpp); the first-person
    // puppet's 0x10074860 adds its lower body's
    virtual void signals() { signalsPlay(); }

    // Puppet 0x10271420's sound lists (PuppetRagdoll.cpp): 2000, the sounds, and 1002, the
    // footsteps
    void signalsPlay();

    // 0x10275000: the recorded item's replay (0x10274D00) and the signal sounds' lists that ended
    // (+0x1D4) stopped and forgotten
    void signalSoundsForget();

    // The init's part (0x10275DC0): the object's action kit (+0xE4), the generic-action map
    // (vt+0x144) and the action tree (vt+0x114), its table (+0x200), the sound helper (0x10039B30,
    // 0x10039B10) and its DYN (+0x1F8). [I] The first-person puppet takes its skeleton and DYN
    // itself (0x1007B560), in its own order.
    void initActions(PuppetActions::GenericMapGet genericMap) { actions_.init(object, genericMap); }

    // vt+0x48's 0x10272E20: the delegate, when it has a function
    void delegateRun() {
        if (delegateFn_) delegateFn_(delegateObject_);
    }

    Entity* actor_ = nullptr;       // +0xBC
    SteeringTarget target_;         // +0x68 (vt+0x110)
    Gear::Vec3 steeringCorrection_;  // +0xC0
    Gear::Vec3 keptSight_;           // +0xD4
    PuppetActions actions_;         // +0xE4 (the action kit)..+0x21C

    // The category (+0x130) and its parents (+0x134, 8-byte entries, the parent first)
    i32 category_ = 0;
    std::vector<i32> categoryParents_;
    MDF* dyn_ = nullptr;         // +0x1F8
    MDF* skeleton_ = nullptr;    // +0x1FC
    MDF* table_ = nullptr;       // +0x200: the object's table (OBJ_MDFGet class 7, the init 0x10275DC0)
    std::vector<OBJ*> unCol_;    // +0x254: the objects the DYN doesn't collide with
    void* delegateObject_ = nullptr;       // +0x220
    UpdateDelegate delegateFn_ = nullptr;  // +0x228

    // Sounds (the constructor 0x102708B0 and the init 0x10275DC0)
    SoundKitPlayer sounds_;          // +0x148
    SoundInstanceList ownSounds_{{0}, 0};  // +0x1B4 (one slot, 0)
    bool soundsAlways_ = true;          // +0x1C8: plays into its own list too
    i32 followMode_ = 0;                // +0x1CC: nonzero, each play follows the object with it
    bool soundParam10_ = false;         // +0x270: instance parameter 10 after each play (1 or 0)
    i32 nextItem_ = -1;                 // +0x1E0: the item played once the recorded one ends
    i32 recordedItem_ = -1;             // +0x1E4: the item whose instance +0x1EC keeps
    i32 nextKitRank_ = -1;              // +0x1E8
    i32 recordedInstance_ = -1;         // +0x1EC
    SoundInstanceList wetSounds_{{-1}, -1};   // +0x18C: untracked (0x10039B10 in the init)
    SoundInstanceList stepSounds_{{-1}, -1};  // +0x1A0: untracked, the footsteps' and landing's
    std::vector<SoundInstanceList> signalSounds_;  // +0x1D0: the stop-on-out signals' sounds
    i32 lastMaterial_ = -1;             // +0x1F4: the surface the footsteps last read
    u32 m_Footstep_Normal_SFXTemplate = 0;            // +0x48 m_Footstep_Normal_SFXTemplate
    u32 m_Footstep_Water_SFXTemplate = 0;             // +0x50 m_Footstep_Water_SFXTemplate
    MathCurve* m_Footstep_ProbabilityCurve = nullptr;  // +0x60 m_Footstep_ProbabilityCurve

    // State
    f32 groundTimer_ = 0;   // +0x234: 0.1 s while the DYN reports ground, then counts down (0x10272690)
    Gear::Vec3 groundNormal_;  // +0x238: the ground report's triangle normal (DYN_ReportGetV field 1)
    Gear::Vec3 groundSpeed_;   // +0x244: its speed (field 4)
    f32 speed_ = 0;         // +0x264: the steering's measured speed, for the animation weights
    f32 yawSpeed_ = 0;      // +0x268
    f32 pitchSpeed_ = 0;    // +0x26C
    bool commanded_ = false;  // +0x1F0: what 0x10272BF0 returns without a playable actor. [I] Its writer isn't traced
    u32 pafFlags_ = 0;  // +0x260 (0x102713F0)

    // The water (the constructor 0x102708B0 at 0x10270D5D, the init 0x10275DC0 at 0x10275EE2)
    void waterUpdate();  // 0x102754D0 after the ray
    bool inWater_ = false;  // +0x28C
    bool deepWater_ = false;  // +0x28D: behaviour 0x58 runs (0x102722B0 / 0x102722C0)
    bool handInWater_[2] = {};  // +0x28E, +0x28F: a zombie's hands dipped
    bool deepEnterPlayed_ = false;  // +0x290: the deep entry's sound played
    bool deepExitPlayed_ = true;  // +0x291: the deep exit's sound played
    f32 waterDepth_ = 0;  // +0x294
    f32 waterLevel_ = 0;  // +0x298
    i32 waterMaterial_ = -1;  // +0x29C
    OBJRef* ripple_ = nullptr;  // +0x2A0: the living puppet's ripple
    OBJRef* deadRipple_ = nullptr;  // +0x2A4: the dead body's (the blood under water)
    int kind_ = 0;  // +0x288: the puppet's kind (1 first person, 2 third person)
    u32 viewportMask_ = 0xFFFF;  // +0x230

    // The weapon (the registration 0x10276CF0's fields, read by the kinds that hold weapons)
    void weaponFieldsRead(const reflx::View& view);
    u32 m_Weapon_AttachmentBoneIndexes[3] = {u32(-1), u32(-1), u32(-1)};  // +0x30 m_Weapon_AttachmentBoneIndexes
    f32 m_Debug_Scale = 1, debugWeaponScale_ = 1;  // +0x3C m_Debug_Scale, +0x40 m_Debug_WeaponScale
    Weapon_Entity* weapon_ = nullptr;  // +0x27C
    i64 weaponLink_ = -1;  // +0x278: the weapon's table link
    bool kitMergeRequested_ = false;  // +0x2A8
    bool hitSignal_ = false;  // +0x144
    bool signal1008_ = false;  // +0x145

    // The ragdoll (PuppetRagdoll.cpp)
    void ragdollFieldRead(const reflx::View& puppetBase);
    bool m_bAuthorizeRagdoll = false;  // +0x44 m_bAuthorizeRagdoll
    bool m_bAuthorizeForcefield = false;  // +0x45 m_bAuthorizeForcefield
    bool ragdollSome_ = false;  // +0x280: some ragdoll body limp or powered (0x10275F30)
    bool ragdollIdle_ = true;  // +0x281: those bodies asleep or disabled (0x10275F30; the constructor 0x102708B0's 1)
    bool ragdollFull_ = false;  // +0x282: all of them (0x10275F30); list 1007 ignored
    bool coopReplica_ = false;  // ours (co-op): posed by another machine (coopReplicaSet)
    bool ragdoll283_ = false;  // +0x283
    bool ragdollUsed_ = false;  // +0x284
    bool ragdollLimp_ = false;  // +0x285: list 1007 ignored too
    std::vector<std::pair<i32, f32>> ragdollCommands_;  // (tools)
};

}  // namespace Rabbids
