#pragma once

#include <vector>

#include "Abi/UserManager.h"
#include "Abi/Physics.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"

// rabbids::BunnyPuppet (Zombie_Puppet_Fixed_Part_Ref.obj's AI, Fixed_Part_Puppet_AI.reflx; hash
// 0xC69212B6, size 0xB20, registration 0x1008E5E0, constructor 0x10085A50, vtable 0x10323A38; base
// rabbids::BaseEnemy_Puppet): a zombie's body, an outfit's copy with the fixed part's modifiers
// (rabbids::CharactersCyclingManager), its AI first in its list: each frame its AI updates (the
// ground timer, the steering, the action request), then its action kit applies and its after-apply
// callback pushes the steering into its DYN, then its DYN applies and its after-apply callback turns
// the body. docs/gameplay/zombies.md 2.3, 7.
// Its member functions are in BunnyPuppet.cpp (the core: built with -ffp-contract=off), BunnyPuppetSpecials.cpp (the
// special types) and BunnyPuppetActions.cpp (the generic actions and the anti-penetration).
// Was: BunnyPuppet.h (same name; wave 4.2).
namespace Rabbids {

class GenericActionMap;

class BunnyPuppet final : public BaseEnemy_Puppet {
public:
    static constexpr const char* kClassName = "rabbids::BunnyPuppet";

    explicit BunnyPuppet(const reflx::View& values);
    ~BunnyPuppet() override;

    // vt+0x10 (0x10276570, the Puppet's): the category tree (45 entries) and the category set to 0
    // (vt+0x120: a walk style drawn), the sounds into the puppet's own list (+0x1C8), the object's
    // visuals' draw mask bit 0x1000000 cleared, the ground timer 0.1 s, the speeds and rates 0
    void effectsReset(bool start) override; // 0x1008D920
    void reset() override;

    // vt+0x14 (0x1008E180): the BaseEnemy_Puppet's init (with the zombies' generic-action map, the
    // tree of one action node playing action 0), the skeleton (+0x1FC), the ZDE of id 4 (+0xA60),
    // vt+0x18C(1) (the effects started: their visual id, the category 0, the blood mouth), the
    // anti-penetration bones' lists (BunnyPuppetActions.cpp)
    void init() override;

    // vt+0x18 (0x1008DEB0): the target at its position, the callbacks (Callback_AfterAnim_Update on
    // the action kit, Callback_AfterDyna_Update on the DYN, Callback_AfterPhysics_Update on the
    // world's event 1), its user-manager listener (+0xA40, event 0x2000), the sound helper on its
    // object's sound kits again (0x10039B30: the voice merged after the init), the ragdoll's MTN
    // (+0xB1C) and start command (0xE), BeforeDestroy_CB (0x100866D0). [I] The Wii U aim scales
    // aren't mirrored (game flags 6 and 12, the versus modes': never set).
    void start() override;

    // vt+0xB4 (0x1008D780): the rest test, the ragdoll's when fully ragdolled (docs/formats/
    // motion.md 5.3)
    bool atRest() const override;

    // vt+0x1C (0x10251910): vt+0x48 (0x10086160: the delegate, the sound parameter), vt+0x4C
    // (0x10086180: the ground timer, the movement step vt+0x6C, the animation step vt+0x78)
    void update(f32 dt) override;

    // vt+0x120 (0x100865C0): 13 is 0; a category with children keeps the current one when it's one
    // of its random children, takes the forced one (+0xACC) for 0 and 27, else draws one of its
    // random children with the gamecode's generator; else the category as it is
    void categorySet(i32 requested) override;

    // +0xACC: the category a set of 0 or 27 takes (the rage's run, 0x10098430)
    void forcedCategorySet(i32 forced) { forcedCategory_ = forced; }

    // vt+0x144 (0x10086A70 -> 0x100872F0): the zombies' generic-action map (global map 0), filled
    // once from the kit (576 adds over 42 categories). (The hit-reaction map, +0x94C, waits for the
    // melee.)
    static GenericActionMap* genericActionsGet(MDF* kit);

    // vt+0x118 (0x10086540): the current item's custom flags (0x10271EC0), with a command the compass
    // rose's 0x16000 (the magic box's direction and speed) unless on a ladder
    u32 customFlags() const override;

    // vt+0x11C (0x10086590): with a command the compass rose's (the action node's magic box,
    // crossfades included), else the Puppet's (0x10271FE0)
    Gear::Vec3 mbMove() override;

    // vt+0x124 (0x10086570): the category a placement gives back: 0, or 4 (crawling) when the
    // crawl-ahead test failed (+0xAC8 clear)
    i32 categoryDefault() const override { return standRoom_ ? 0 : 4; }

    // vt+0x5C (0x100861D0): list 5000's id 1, the head's blow (the finishing blow's): the pad's
    // rumble (0x102BE6B0, [I] no pad), the head cut off (0x102663C0) and smashed (0x10267630); the
    // other ids nothing
    void effectSignal(i32 id) override;

    // vt+0x58 (0x10086280, BunnyPuppetSpecials.cpp): list 4000's ids, the SFX manager's templates
    // of that type (0x1028E7A0) spawned (0x102728D0, can be destroyed): 0x6A at the Head's matrix,
    // linked to it; 0x6B on the chin (+0x6CC); 0x70 on the chin turned π about its Z (the
    // spitter's mouth burst); 0x6C the jammer's ([I] not mirrored: the jammer's package)
    void effectSpawnSignal(i32 id) override;

    // vt+0x54 (0x10086420): the Puppet's signals (0x10271420), then with a kit the pushed id
    // (+0xA64) −1, and with m_needToUsedPushedAnim (+0xA49) the id of the last signal of list 5005
    // live: the push reactions' windows (id 1 their first part, 0 the rest), by which the actor's
    // update pushes its neighbours (BunnyActor 0x100953D0, docs/gameplay/melee.md 5.4)
    void signals() override;
    i32 pushedId() const { return pushedId_; }  // +0xA64

    // The anti-penetration's smoothed reach (+0xAF0) and the hips' shift (+0xAFC), for the tools
    Gear::Vec3 penetrationReach() const { return penetrationReach_; }
    Gear::Vec3 penetrationShift() const { return penetrationShift_; }

    // --- The hat and the armored zombie's helmet (BunnyPuppetSpecials.cpp; docs/gameplay/
    // zombie_types.md 4) ---
    // 0x1008CA20(dir, pos, sound): the hat comes off once (+0xACA): the worn part of body part 0x40
    // (the armored body's helmet, an outfit's hat), when rendered, copied from the table
    // (TBL_DuplicateShapeObj) and thrown by m_HatEjection_ImpulsionFactor along the hit and up
    // (MOTION: each body at the copy's matrix, the impulse at the hit's position; its collisions
    // with the zombie's MOTION component 0 off), the worn one hidden; with `sound`, item 0x1B and
    // the helmet's parameter 10 off
    void hatEject(Gear::Vec3 dir, Gear::Vec3 pos, bool sound);
    bool hatEjected() const { return hatEjected_; }  // +0xACA

    // 0x100869C0: +0x270 (the helmet worn) and the sounds' instance parameter 10 (id 0x78) on the
    // helper's list and the lists +0x1B4 and +0x18C; the update (vt+0x48) calls it with +0x270
    void helmetSet(bool on);

    // 0x10086A80: the armored zombie's generic map: the global map 1, made once from map 0 with
    // the kick's reaction 0x80025 its action 105 (HIT_KICK_FRONT_HEAVY_CRS)
    void armoredMapSet();

    // 0x10087170 (BunnyPuppetSpecials.cpp): the super zombie's generic map: the global map 3, made
    // once from map 0 with its rush in Rage, RageA and RageB; RageC cut out of the category tree
    // when the map is made (known-bugs.md #95)
    void superMapSet();

    // 0x10086BF0 (BunnyPuppetSpecials.cpp): the radar jammer's generic map: the global map 2, made
    // once from map 0 with her actions; every time, Rage's children cut out of the category tree
    void jammerMapSet();

    // The stuck zombie's generic maps (BunnyPuppetSpecials.cpp): each made once from map 0 with its
    // lying actions in category 0. 0x10086AE0: type 1's, the global map 4 (under a counter, the
    // wake a "booh"); 0x10086F50: type 2's, map 6 (under a shutter); 0x10087060: type 3's, map 5
    // (under a counter, the wake a getting up)
    void stuckMap1Set();
    void stuckMap2Set();
    void stuckMap3Set();

    // 0x10097D50 (the explosive zombie's gas leak, zombie_types.md 6.5): on, item 105 (0x69) of
    // the kit of rank 0 played into +0xA98 (0x10274DE0: unless that list's item still plays); off,
    // that list stopped (0x10274FF0 -> 0x1003A440)
    void gasLeakSet(bool on) {
        if (on)
            playSound(kGasLeakSoundItem, gasLeak_, -1, -1, 0);
        else
            soundListStop(gasLeak_);
    }

    // 0x1008D8E0 / 0x1008DA10 (its loot's open and close, docs/gameplay/loot.md 4): the search's
    // sound, item 0x38 in water deeper than 0.1 (0x10273F90) else 0x34, played into +0xA70
    // (0x10274DE0) / that list stopped (0x10274FF0)
    void lootSoundStart() {
        playSound(waterDepthOver(kLootWaterDepth) ? kLootSoundItemInWater : kLootSoundItem, lootSounds_, -1, -1, 0);
    }
    void lootSoundStop() { soundListStop(lootSounds_); }

    // 0x1008D770 / 0x1008D8B0 / 0x1008D9F0: proximity smell sound, item 6 of kit 0.
    bool smellSoundOn() const { return smellSoundOn_; }
    void smellSoundStart() {
        playSoundAt(kSmellSoundItem, smellSounds_, object, -1, -1, 0);
        smellSoundOn_ = true;
    }

    void smellSoundStop() {
        soundListStop(smellSounds_);
        smellSoundOn_ = false;
    }

    // 0x1008D940: the hung zombie's rope (its actor's m_Constraint object, +0xA68) and the rope's
    // skeleton (OBJ_MDFGet(rope, 6, 0), +0xA6C); null for none
    void ropeSet(OBJ* rope);

private:
    // The sound kit's items of kit rank 0 these inline functions play, and the loot search's water depth.
    static constexpr i32 kGasLeakSoundItem = 0x69;      // 105: the explosive zombie's gas leak (0x10097D50)
    static constexpr i32 kLootSoundItem = 0x34;         // the loot search's sound (0x1008D8E0)
    static constexpr i32 kLootSoundItemInWater = 0x38;  // the same in water deeper than kLootWaterDepth
    static constexpr f32 kLootWaterDepth = 0.1f;        // the depth the water's search sound starts at (0x10273F90)
    static constexpr i32 kSmellSoundItem = 6;           // the proximity smell sound (0x1008D770)

    SoundInstanceList smellSounds_;  // +0xA84
    bool smellSoundOn_ = false;      // +0xAAC

    // The listener the puppet registers with the user manager (+0xA40, vtable 0x10323C28): its event
    // 0x2000 (the object pass's end), vt+0x40 = 0x101FFEF0, an empty return (a zombie's water ray
    // runs after the physics instead, 0x100867A0)
    struct User final : LyNUser {
        void objectPassEnd() override {}
    };

    // Callback_AfterAnim_Update (0x100859C0 -> 0x10086720): the steering's 0x1027FAF0 (the root
    // motion, then the push into the DYN, 0x1027FB50)
    static void callbackAfterAnim(ai::Model* puppet);

    // Callback_AfterDyna_Update (0x100859F0 -> 0x10086760): vt+0x74 (0x100D0200)
    static void callbackAfterDyna(ai::Model* puppet);

    // Callback_AfterPhysics_Update (0x10085A20 -> 0x100867A0): the anti-penetration (0x1008CD50), the
    // look-at, the hung zombie's rope kept on its neck, the head's matrices, the effects' update, the
    // water ray (0x102754D0)
    static void callbackAfterPhysics(ai::Model* puppet);

    // BeforeDestroy_CB (0x100866D0, id 0xDFFFF on the AI modifier): the smell sound stopped (+0xA84,
    // 0x10274FF0), the modifier's world callbacks taken out (the engine's vt+0x58), the effects cleared
    // (0x10269930(0)), the user-manager listener removed
    static void callbackBeforeDestroy(ai::Model* puppet);

    // 0x1008CD50 (BunnyPuppetActions.cpp, docs/deviations.md T309): the hips moved off a
    // keyframed body the limbs lean into. The bones' lists (0x1008E180), the cast and its smoothed
    // state are released with the puppet
    void antiPenetration(f32 dt);
    void antiPenetrationInit();
    void antiPenetrationRelease();
    struct PenetrationBone {
        u32 bone;
        f32 radius;
    };

    std::vector<PenetrationBone> penetrationBones_;      // +0xAD0: a body on its feet (7)
    std::vector<PenetrationBone> penetrationBonesLow_;   // +0xAE0: category 7 or 4 (5)
    Gear::Vec3 penetrationReach_;                        // +0xAF0: the reach smoothed toward the wanted one
    Gear::Vec3 penetrationShift_;                        // +0xAFC: the hips' shift
    physics::Ray* penetrationRay_ = nullptr;             // +0xB08
    physics::QueryParams* penetrationParams_ = nullptr;  // +0xB0C
    physics::Result* penetrationResult_ = nullptr;       // +0xB10: the last frame's cast

    // vt+0x6C (0x1008DA80): the soft collision's push (its excluded bit 4 while the command's root
    // motion blend is positive) times the maximum speed; the obstacle avoidance's yaw (× (1 − the
    // blend)) while the DYN's feet sphere is on, else its reset; the compass rose's speed into the
    // steering's maximum (when positive); the steering's update (0x1027F580); +0x264 = the measured
    // speed; the ragdoll's state (0x10275F30) and the repulsive zones' switch (0x10276F90); then,
    // alive, the crawl-ahead test (+0xAC8 / +0xAC9)
    void movementStep(f32 dt);

    // vt+0x78 (0x1008DA20): the action request (vt+0x134, 0x10273880), then the compass rose
    // (0x1026CD60) with the command test and the speed category
    void animationStep(f32 dt);

    // 0x100867A0's rope block: the rope's object banked toward the neck (OBJ_BankingSet, its sight
    // kept) and its bottom bone (0xB09596B9) put at the neck (Neck 0x8023796D) with its rotation
    void ropeFollow();

    OBJ* rope_ = nullptr;          // +0xA68
    MDF* ropeSkeleton_ = nullptr;  // +0xA6C
    i32 forcedCategory_ = -1;      // +0xACC
    SoundInstanceList lootSounds_{{0}, 0};  // +0xA70 (one slot, 0, as the constructor's)
    SoundInstanceList gasLeak_{{0}, 0};     // +0xA98 (one slot, 0, as the constructor's)
    bool hatEjected_ = false;               // +0xACA
    f32 m_HatEjection_ImpulsionFactor = 0;  // +0xA4C m_HatEjection_ImpulsionFactor
    bool m_needToUsedPushedAnim = false;    // +0xA49 m_needToUsedPushedAnim
    i32 pushedId_ = -1;                     // +0xA64 (the constructor's −1)
    MDF* zde4_ = nullptr;                   // +0xA60
    MDF* ragdollMotion_ = nullptr;          // +0xB1C: the ragdoll's MOTION component (rank 1)
    User user_;                             // +0xA40
    f32 shouldCrawlFactor_ = 0;             // +0xA50 m_ShouldCrawl_Factor

    // +0xAC8: room to stand ahead (no leg missing, 0x10266E60, and no zone of ID 14 at the position
    // m_ShouldCrawl_Factor ahead); +0xAC9: such a zone was found
    bool standRoom_ = true;
    bool crawlZone_ = false;
};

}  // namespace Rabbids
