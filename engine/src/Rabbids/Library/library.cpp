// The gamecode library's start (Rabbids.win32.f.dll's one export) and the engine interfaces it
// keeps (Rabbids/Library/interfaces.h).

#include "Abi/library.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/Flow/Loading/dyn_loading.h"
#include "Rabbids/Flow/Loading/synchro_loading.h"
#include "Rabbids/Flow/Loading/shortcut_loading.h"
#include "Rabbids/Flow/map_overwriter.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Flow/player_zombie_spawner.h"
#include "Rabbids/Managers/ai_director.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Managers/weather_manager.h"
#include "Rabbids/Managers/outgame_manager.h"
#include "Rabbids/Managers/level_manager.h"
#include "Rabbids/Camera/cam_cinematic_camera.h"
#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/Zombies/Spawning/ai_spawner_template.h"
#include "Rabbids/Zombies/Horde/ai_horde.h"
#include "Rabbids/Gameplay/Props/cctv_office.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Gameplay/Traversal/crossable_gen.h"
#include "Rabbids/Gameplay/Props/check_point.h"
#include "Rabbids/Gameplay/Props/prohibited_player_zombie.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Interactive/interactive_bed.h"
#include "Rabbids/Gameplay/Props/workbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Doors/door.h"
#include "Rabbids/Managers/enemy_manager.h"
#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Managers/achievement_manager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_helper.h"
#include "Rabbids/Weapons/AimingHelp/obj_owner.h"
#include "Rabbids/Managers/interest_point.h"
#include "Rabbids/Managers/items_drop_manager.h"
#include "Rabbids/Managers/ressources_manager.h"
#include "Rabbids/Gameplay/Props/hub_cctv.h"
#include "Rabbids/Gameplay/Props/ressource_spawner.h"
#include "Rabbids/Library/msvc_algorithm.h"
#include "Rabbids/Managers/entity_manager.h"
#include "Rabbids/Managers/enum_list_enum_manager.h"
#include "Rabbids/Managers/enum_mta_manager.h"
#include "Rabbids/Managers/enum_color_manager.h"
#include "Rabbids/Managers/enum_object_manager.h"
#include "Rabbids/Managers/enum_skin_set_manager.h"
#include "Rabbids/Managers/enum_textile_set_manager.h"
#include "Rabbids/Managers/material_association_manager.h"
#include "Rabbids/UserInterface/Hud/fire_localizer.h"
#include "Rabbids/UserInterface/Hud/fire_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Gameplay/Scanner/minimap_objective.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Gameplay/MiniMap/minimap_area_text.h"
#include "Rabbids/Gameplay/MiniMap/minimap_danger.h"
#include "Rabbids/Gameplay/Hazards/c4_wall.h"
#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/Gameplay/Raven/gpe_raven.h"
#include "Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.h"
#include "Rabbids/Gameplay/Props/torch_light.h"
#include "Rabbids/Gameplay/MiniMap/minimap_sector.h"
#include "Rabbids/Gameplay/MiniMap/nav_geometry_ghost.h"
#include "Rabbids/Gameplay/MiniMap/sonar_actor_mdl.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects.h"
#include "Rabbids/Gameplay/Mover/ai_mover.h"
#include "Rabbids/Audio/Sondra/sondra.h"
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Traversal/obstacle_low.h"
#include "Rabbids/Managers/characters_cycling_manager.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/UserInterface/GamePad/app_character_id.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/UserInterface/GamePad/app_mashing.h"
#include "Rabbids/UserInterface/GamePad/DoorPicking/app_door_picking.h"
#include "Rabbids/UserInterface/GamePad/Digicode/app_digicode.h"
#include "Rabbids/UserInterface/GamePad/Cctv/app_cctv.h"
#include "Rabbids/UserInterface/GamePad/Workbench/app_workbench.h"
#include "Rabbids/UserInterface/GamePad/GameManual/app_game_manual.h"
#include "Rabbids/UserInterface/GamePad/Notebook/app_notebook.h"
#include "Rabbids/UserInterface/GamePad/app_slider.h"
#include "Rabbids/UserInterface/GamePad/app_weapon_level.h"
#include "Rabbids/UserInterface/GamePad/MissionRecap/mission_recap.h"
#include "Rabbids/Gameplay/Props/pickable_object.h"
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
#include "Rabbids/Gameplay/Hazards/zone_paf.h"
#include "Rabbids/Gameplay/Hazards/destructible.h"
#include "Rabbids/Gameplay/Props/radar_jammer.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/HumanPuppetThird/human_puppet_third.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Flow/Missions/mission_manager.h"
#include "Rabbids/UserInterface/Dialogue/dialog.h"
#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Managers/tutorial_manager.h"
#include "Rabbids/Weapons/paf.h"
#include "Rabbids/Library/random.h"
#include "Rabbids/Triggers/sequencer_ld.h"
#include "Rabbids/Gameplay/Traversal/section_ld.h"
#include "Rabbids/Triggers/activator_event.h"
#include "Rabbids/Triggers/trigger_exec.h"
#include "Rabbids/Triggers/trigger_test.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Effects/sfx_particule_auto_destroy.h"
#include "Rabbids/Effects/gfx_light_anim.h"
#include "Rabbids/Effects/sfx_material_setup.h"
#include "Rabbids/Effects/synchronized_blink.h"
#include "Rabbids/Managers/shape_manager.h"
#include "Rabbids/Gameplay/Traversal/slide_area.h"
#include "Rabbids/Audio/Music/MusicManager.h"
#include "Rabbids/Audio/Music/MusicPlayer.h"
#include "Rabbids/Audio/Sound/sound_area_for_manager.h"
#include "Rabbids/Audio/Sound/sound_bank_object.h"
#include "Rabbids/Audio/Sound/snd_distance_player.h"
#include "Rabbids/Audio/Sound/sound_manager.h"
#include "Rabbids/Weapons/Projectiles/projectile_bullet.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Weapons/Projectiles/projectile_arrow.h"
#include "Rabbids/Weapons/Projectiles/effect_bullet_impact.h"
#include "Rabbids/Weapons/Projectiles/effect_explosion.h"
#include "Rabbids/Weapons/Projectiles/projectile_sent_from_hand.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity_disposable.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity_hand_to_hand.h"
#include "Rabbids/Weapons/weapon_puppet.h"
#include "Rabbids/Save/Records/records.h"

namespace rabbids {

void soundActionRegister();

const ai::AIFunctionTable* g_AIFunctionTable = nullptr;
io::Interface* g_io_Interface = nullptr;
ai::EngineInterface* g_ai_EngineInterface = nullptr;
physics::Interface* g_physics_Interface = nullptr;
reflx::ClassRegistratorInterface* g_reflx_ClassRegistratorInterface = nullptr;
reflx::IdentifiableServicesInterface* g_reflx_IdentifiableServicesInterface = nullptr;
LyNUserManagerInterface* g_LyNUserManagerInterface = nullptr;
slib::ai* g_slib_ai = nullptr;
snk::Interface* g_snk_Interface = nullptr;
snf::Interface* g_snf_Interface = nullptr;
snl::Interface* g_snl_Interface = nullptr;
TeXTs::DialogSDK* g_TeXTs_DialogSDK_Interface = nullptr;
navigation::Interface* g_navigation_Interface = nullptr;
FIRe::FIRe_Interface* g_FIRe_FIRe_Interface = nullptr;
K3D_TextureProjectorManager* g_Interface = nullptr;
loading::Interface* g_loading_Interface = nullptr;
lynutils::DisplayInterface* g_lynutils_DisplayInterface = nullptr;
savegame::SaveInterface* g_savegame_SaveInterface = nullptr;
bootEnvironment::Interface* g_bootEnvironment_Interface = nullptr;
msvcr110::Interface* g_msvcr110_Interface = nullptr;
core::Rand17 g_zd_Random;
RandomTable g_zd_RandomTable;
CrtRand g_zd_CrtRand;

}  // namespace rabbids

// rabbids_Library_start (0x1000C320): the interfaces from the engine's registry by name (the
// original asks for 44; these are the ones the gamecode uses so far), the AI function table from
// ai::EngineInterface, then the classes registered with the engine's class registrator. [I] In
// the DLL the classes' registration functions run from its static initialisers.
extern "C" __attribute__((visibility("default"))) int rabbids_Library_start(void*, LibraryContext* context) {
    using namespace rabbids;
    InterfaceRegistry& registry = *context->registry;
    g_reflx_ClassRegistratorInterface =
        static_cast<reflx::ClassRegistratorInterface*>(registry.interfaceGet("reflx::ClassRegistratorInterface"));
    g_reflx_IdentifiableServicesInterface = static_cast<reflx::IdentifiableServicesInterface*>(
        registry.interfaceGet("reflx::IdentifiableServicesInterface"));
    rabbids_save::optionsRecordsRegister();
    rabbids_save::profileRecordsRegister();
    rabbids_save::worldRecordsRegister();
    g_ai_EngineInterface = static_cast<ai::EngineInterface*>(registry.interfaceGet("ai::EngineInterface"));
    g_io_Interface = static_cast<io::Interface*>(registry.interfaceGet("io::Interface"));
    g_physics_Interface = static_cast<physics::Interface*>(registry.interfaceGet("physics::Interface"));
    g_LyNUserManagerInterface = static_cast<LyNUserManagerInterface*>(registry.interfaceGet("LyNUserManagerInterface"));
    g_slib_ai = static_cast<slib::ai*>(registry.interfaceGet("slib::ai"));
    g_snk_Interface = static_cast<snk::Interface*>(registry.interfaceGet("snk::Interface"));
    g_snf_Interface = static_cast<snf::Interface*>(registry.interfaceGet("snf::Interface"));
    g_snl_Interface = static_cast<snl::Interface*>(registry.interfaceGet("snl::Interface"));  // 0x1000C5FC
    g_TeXTs_DialogSDK_Interface = static_cast<TeXTs::DialogSDK*>(registry.interfaceGet("TeXTs::DialogSDK"));

    // 0x1000C584
    g_navigation_Interface = static_cast<navigation::Interface*>(registry.interfaceGet("navigation::Interface"));
    g_FIRe_FIRe_Interface = static_cast<FIRe::FIRe_Interface*>(registry.interfaceGet("FIRe::FIRe_Interface"));

    // 0x1000C601: the texture projectors' manager (the exe's K3D_TextureProjectorManager)
    g_Interface = static_cast<K3D_TextureProjectorManager*>(registry.interfaceGet("Interface"));
    g_loading_Interface = static_cast<loading::Interface*>(registry.interfaceGet("loading::Interface"));
    g_lynutils_DisplayInterface =
        static_cast<lynutils::DisplayInterface*>(registry.interfaceGet("lynutils::DisplayInterface"));
    g_savegame_SaveInterface = static_cast<savegame::SaveInterface*>(registry.interfaceGet("savegame::SaveInterface"));
    g_bootEnvironment_Interface =
        static_cast<bootEnvironment::Interface*>(registry.interfaceGet("bootEnvironment::Interface"));

    // [I] The CRT's rand(), shared with the exe through MSVCR110.DLL in the original (T335)
    g_msvcr110_Interface = static_cast<msvcr110::Interface*>(registry.interfaceGet("msvcr110::Interface"));
    g_AIFunctionTable = g_ai_EngineInterface->functionTableGet();  // vt+0xC -> 0x1035C308
    g_reflx_ClassRegistratorInterface->triggerStockRegister(&ai::triggerStockCreate);
    g_reflx_ClassRegistratorInterface->eventTriggerRegister(&ai::eventTriggerRun);
    g_reflx_ClassRegistratorInterface->eventDialogueRegister(&ai::eventDialogueRun);
    context->library = nullptr;  // (the DLL gives back its descriptor, 0x1039A0A8; nothing reads it here)

    // 0x1000C870: the random table filled (0x102FDE30), then 0x102FDE80's other tables (the sine
    // table at 0x1039A568, not used here) and the table filled again
    g_zd_RandomTable.fill(g_zd_Random);
    g_zd_RandomTable.fill(g_zd_Random);
    pafListenersRegister();  // 0x1000ED60's end

    registerClass<PlayableActor>();             // 0x100E88A0
    registerClass<HumanPuppetFPS>();            // 0x1007BC20
    registerClass<HumanPuppetThird>();          // 0x10084230
    registerClass<CAM_BaseCamera>();            // 0x10190EF0
    registerClass<CAM_CinematicCamera>();       // 0x10192210
    registerClass<CAM_PlayableActorCamera>();   // 0x10195CD0
    registerClass<ViewportManager>();           // 0x102E0D80
    registerClass<PlayerManager>();             // 0x102DE340
    PlayerManager::methodsRegister();
    registerClass<CharactersCyclingManager>();  // 0x102BD9F0
    registerClass<SoundBankObject>();           // 0x102BDDC0
    registerClass<GMatManager>();               // 0x102A92A0
    registerClass<AIManager>();                 // 0x102850A0
    registerClass<AIDirector>();                // 0x102A0AA0
    AIDirector::methodsRegister();
    registerClass<WeatherManager>();            // 0x102BB210
    WeatherManager::methodsRegister();
    registerClass<OutgameManager>();            // 0x102EECA0
    registerClass<BasicGlobal>();               // 0x1018DB00, class 0x86A54A12
    registerClass<InteractiveObjectsManager>(); // 0x102B69D0
    registerClass<InteractiveObjects>();        // 0x101603A0
    InteractiveObjects::methodsRegister();
    registerClass<AI_Mover>();  // 0x1014A270
    AI_Mover::methodsRegister();
    registerClass<Sondra>();  // 0x1018CF40
    soundActionRegister();
    registerClass<CrouchArea>();                // 0x10179DC0
    registerClass<CheckPoint>();                // 0x10287140
    registerClass<ProhibitedPlayerZombie>();    // 0x1018D910
    registerClass<InteractiveBed>();            // 0x1017CCB0
    registerClass<GPE_Workbench>();             // 0x1017EAA0
    registerClass<ObstacleLow>();               // 0x1016B360
    registerClass<SlideArea>();                 // 0x1017C0F0
    registerClass<Ladder>();                    // 0x101757B0
    registerClass<Shape_Manager>();             // 0x1027D410
    registerClass<Door>();                      // 0x10158460
    Door::methodsRegister();
    registerClass<Crossable_Gen>();             // 0x1014CA40
    Crossable_Gen::methodsRegister();
    registerClass<ScannerPickable>();           // 0x101E1900
    registerClass<AI_InteractiveObjectCallback>();  // 0x10178970
    AI_InteractiveObjectCallback::methodsRegister();
    registerClass<MiniMap_Objective>();         // 0x101F03C0
    MiniMap_Objective::methodsRegister();
    registerClass<NavGeometryGhost>();          // 0x1010C0D0
    registerClass<MiniMap_Sector>();            // 0x101EFBB0
    registerClass<MiniMap_Danger>();            // 0x101F0CA0
    MiniMap_Danger::methodsRegister();
    registerClass<C4_Wall>();                   // 0x101837C0
    C4_Wall::methodsRegister();
    registerClass<MountedWeapon>();            // 0x1015B8B0
    MountedWeapon::methodsRegister();
    registerClass<MountedWeapon_Gun>();        // 0x1015C5E0
    registerClass<AppMountedWeapon>();         // 0x1020D930
    registerClass<GPE_Raven>();                // 0x10182C70
    GPE_Raven::methodsRegister();
    registerClass<GPE_TorchLight>();            // 0x10180960
    GPE_TorchLight::methodsRegister();
    registerClass<MiniMap_AreaText>();          // 0x101F1EA0
    MiniMap_AreaText::methodsRegister();
    registerClass<SonarActorMdl>();             // 0x101F1570
    SonarActorMdl::methodsRegister();
    registerClass<SND_DistancePlayer>();        // 0x10250F70, with its method
    SND_DistancePlayer::methodsRegister();
    registerClass<SoundManager>();              // 0x102A5BC0
    registerClass<SoundAreaForManager>();       // 0x102A6020
    registerClass<MusicManager>();              // 0x102BBC10
    registerClass<MusicPlayer>();               // 0x10250790
    registerClass<EnumObjectManager>();         // 0x102C7B80
    registerClass<EnumListEnumManager>();       // 0x102C6AA0
    registerClass<EnumMtaManager>();            // (0x102C71B0)
    registerClass<EnumColorManager>();          // 0x102C60A0's manager
    registerClass<EnumSkinSetManager>();        // (0x102C80E0)
    registerClass<EnumTextileSetManager>();     // 0x102C85D0
    registerClass<MaterialAssociationManager>(); // 0x102C8AB0
    registerClass<EntityManager>();             // 0x102A7C00
    registerClass<EnemyManager>();              // 0x10293ED0
    EnemyManager::methodsRegister();
    registerClass<InterestManager>();           // 0x10296F70
    registerClass<InterestPoint>();             // 0x10297050
    registerClass<AimingHelpManager>();         // 0x102B4770
    registerClass<AimingHelper>();              // 0x102B3B80
    registerClass<ObjOwner>();                  // 0x102479C0
    registerClass<ItemsDropManager>();          // 0x102CB8F0
    registerClass<RessourcesManager>();         // 0x102C5270
    RessourcesManager::methodsRegister();
    registerClass<AchievementManager>();        // 0x102B1770
    registerClass<ScoreManager>();              // 0x102A84C0
    registerClass<AI_Spawner_Template>();       // 0x1023DEF0
    registerClass<PlayerZombieSpawner>();       // 0x10237C10's update
    AI_Spawner_Template::methodsRegister();
    registerClass<AI_Horde>();                  // 0x10173320
    AI_Horde::methodsRegister();
    registerClass<BunnyActor>();                // 0x1009BF30
    registerClass<BunnyPuppet>();               // 0x1008E5E0
    registerClass<Weapon_Entity>();             // 0x1005AD70
    registerClass<Weapon_Entity_Disposable>();  // 0x1006B6E0
    registerClass<Weapon_Entity_HandToHand>();  // 0x10068670
    registerClass<Weapon_Puppet>();             // 0x1005F9B0
    registerClass<Projectile_Bullet>();         // 0x1004C250
    registerClass<Projectile_Arrow>();          // 0x1004C020
    registerClass<Effect_BulletImpact>();       // 0x1003CBA0
    registerClass<Projectile_Throwing>();       // 0x1004B300
    registerClass<Projectile_SentFromHand>();   // 0x1004AAC0
    registerClass<Effect_Explosion>();          // 0x10042610 (and Effect_Zone, 0x1003DAF0, its base)
    registerClass<GameManager>();               // 0x1028A1F0
    registerClass<FireManager>();               // 0x102F3760
    registerClass<FireLocalizer>();             // 0x1024FA40
    registerClass<SFX_ParticuleAutoDestroy>();  // 0x10120670
    registerClass<GFX_LightAnim>();              // 0x1013D520
    registerClass<SynchronizedBlink>();         // 0x1024C1B0
    registerClass<SFX_MaterialSetup>();         // 0x1011EF70
    registerClass<SFXManager>();                // 0x1028F060
    registerClass<Inventory>();                 // 0x1024A8A0
    registerClass<AppInventory>();              // 0x101FFF00, with its methods
    AppInventory::methodsRegister();
    registerClass<CCTV_Office>();               // 0x10183570
    CCTV_Office::methodsRegister();
    registerClass<DRCManager>();                // 0x102AFF70
    DRCManager::methodsRegister();
    registerClass<PickableObject>();            // 0x1016A100
    registerClass<RessourceSpawner>();          // 0x10239030
    registerClass<HUB_CCTV>();                  // 0x10251710
    registerClass<GPE_ZonePaf>();  // 0x101857A0
    GPE_ZonePaf::methodsRegister();
    registerClass<AI_Trap>();
    registerClass<AI_Paffable>();                // 0x10134AE0
    AI_Paffable::methodsRegister();              // Test_PaffableOnPaf, which nothing registered before
    registerClass<RadarJammer>();                // 0x1017D300
    registerClass<GPE_Destructible>();         // 0x101401D0
    registerClass<GPE_Destructible_Gen>();     // 0x10143740
    GPE_Destructible_Gen::methodsRegister();
    registerClass<AI_MineTrap>();
    AI_MineTrap::methodsRegister();            // 0x10166060: Exec_ActivateTrap
    registerClass<APPAim>();                    // 0x101DD630
    registerClass<APPQuestItems>();             // 0x10212300
    registerClass<APPMacroMap>();               // 0x10218430
    APPMacroMap::methodsRegister();
    registerClass<MiniMap>();                   // 0x101EE9D0
    MiniMap::methodsRegister();
    registerClass<AppSlider>();                 // 0x10206200
    registerClass<AppDoorPicking>();           // 0x102088F0
    registerClass<APPDigicode>();              // 0x1022F0B0
    registerClass<APPMashing>();                // 0x102303B0
    registerClass<APP_CCTV>();                   // 0x10228C40
    APP_CCTV::methodsRegister();
    registerClass<APPWorkbench>();              // 0x10222B70
    registerClass<MissionRecap>();              // 0x1020FB80
    registerClass<APPWeaponLevel>();            // 0x10210450
    registerClass<APPNotebook>();               // 0x1021CE10
    APPNotebook::methodsRegister();
    registerClass<APPCharacterID>();            // 0x1021D770
    registerClass<APPGameManual>();             // 0x10235EA0
    APPGameManual::methodsRegister();
    registerClass<Universe>();                  // 0x1018F890
    registerClass<LevelManager>();              // 0x10286D50
    registerClass<MapOverwriter>();             // 0x10244230
    registerClass<MapOverwriter_PlayerStart>(); // 0x102448E0
    registerClass<MissionManager>();            // 0x102E9D50
    registerClass<Dialog>();                    // 0x1017AF00
    Dialog::methodsRegister();
    registerClass<DialogManager>();             // 0x10299A40
    DialogManager::methodsRegister();
    registerClass<TutorialManager>();           // 0x102F1CD0
    TutorialManager::methodsRegister();
    registerClass<SynchroLoading>();            // 0x101B4910
    SynchroLoading::methodsRegister();
    registerClass<ShortcutLoading>();           // 0x101B3F60
    registerClass<DynLoading>();                // 0x101B1520
    DynLoading::methodsRegister();

    // A script class's registration also registers its methods (vt+0x28)
    registerClass<Sequencer_LD>();              // 0x10249500
    Sequencer_LD::methodsRegister();
    registerClass<Section_LD>();                // 0x10247710
    Section_LD::methodsRegister();
    registerClass<ActivatorEvent>();            // 0x1014EA50
    registerClass<sharedLib::TriggerExec>();    // 0x10027890
    sharedLib::TriggerExec::methodsRegister();
    registerClass<sharedLib::TriggerTest>();    // 0x10036F60
    sharedLib::TriggerTest::methodsRegister();
    return 0;
}
