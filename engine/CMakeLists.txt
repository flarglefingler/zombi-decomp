cmake_minimum_required(VERSION 3.25)
project(zombi_engine LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

# The base code both sides compile in (the DLL imports only system DLLs, so LyN's base code is
# linked into it as well): types, byte readers, math, logging, the random table.
add_library(zd_core STATIC src/core/log.cpp src/core/random.cpp)

# The gamecode's include root: only src/abi, src/core, src/reflx and src/rabbids, so the gamecode
# and its reflection reader can't include an engine module (docs/conventions.md, 2). Symlinks
# into src/, made at configure time.
set(ZD_GAMECODE_INCLUDE ${CMAKE_BINARY_DIR}/gamecode_include)
file(MAKE_DIRECTORY ${ZD_GAMECODE_INCLUDE})
foreach(dir abi core reflx rabbids)
  file(CREATE_LINK ${CMAKE_SOURCE_DIR}/src/${dir} ${ZD_GAMECODE_INCLUDE}/${dir} SYMBOLIC)
endforeach()
target_include_directories(zd_core PRIVATE ${ZD_GAMECODE_INCLUDE})

# The gamecode's reflection reader (reflx::, docs/formats/reflection.md): linked into the gamecode
# library and the tools, never into the engine.
add_library(zd_reflx STATIC src/reflx/reflection.cpp)
target_include_directories(zd_reflx PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(zd_reflx PUBLIC zd_core)

# Engine core: data formats and systems, no platform code. Mirrors LyN's modules. The gamecode
# isn't in it: it reaches the engine through the AI function table and the interfaces in src/abi,
# which the engine implements (the natives with their modules, registered in ai/function_table).
add_library(zd_engine STATIC
  src/big/lzo.cpp
  src/big/archive.cpp
  src/res/resource.cpp
  src/ai/instance.cpp
  src/ai/reflection_files.cpp
  src/ai/modifier.cpp
  src/ai/class_registrator.cpp
  src/ai/curves.cpp
  src/ai/engine.cpp
  src/ai/function_table.cpp
  src/ai/interface_registry.cpp
  src/ai/library.cpp
  src/anim/track_list.cpp
  src/edge/skeleton.cpp
  src/edge/animation.cpp
  src/edge/blend.cpp
  src/act/action.cpp
  src/act/kit.cpp
  src/act/node.cpp
  src/act/node_action.cpp
  src/act/node_item.cpp
  src/act/node_anim.cpp
  src/act/node_mix.cpp
  src/act/node_blend.cpp
  src/act/tree.cpp
  src/act/modifier.cpp
  src/act/natives.cpp
  src/act/cur_signals.cpp
  src/act/magic_box.cpp
  src/cam/view.cpp
  src/io/input.cpp
  src/time/time.cpp
  src/lyn/user_manager.cpp
  src/mth/trmatrix.cpp
  src/mth/matrix.cpp
  src/mth/matrix_interp.cpp
  src/mth/vec_angle.cpp
  src/mth/wml.cpp
  src/mth/float.cpp
  src/mth/float_curve.cpp
  src/mth/float_math.cpp
  src/mth/vec_math.cpp
  src/cob/gmat.cpp
  src/cob/cob.cpp
  src/cob/reaper.cpp
  src/cob/modifier.cpp
  src/dyn/dyn.cpp
  src/dyn/modifier.cpp
  src/dyn/natives.cpp
  src/physics/queries.cpp
  src/physics/capsule_cast.cpp
  src/pilot/nav_mesh.cpp
  src/pilot/nav_mesh_locate.cpp
  src/pilot/geometry.cpp
  src/pilot/nav_mesh_manager.cpp
  src/pilot/astar_node_hash_map.cpp
  src/pilot/astar_open_list.cpp
  src/pilot/astar_with_fanning.cpp
  src/pilot/pathfinder.cpp
  src/pilot/pathfinder_corners.cpp
  src/pilot/global_nav_links_manager.cpp
  src/pilot/nav_link_builder.cpp
  src/navigation/implementation.cpp
  src/navigation/path.cpp
  src/navigation/editor_implementation.cpp
  src/nav/nav_file.cpp
  src/nav/modifier.cpp
  src/nav/nmob.cpp
  src/motion/file.cpp
  src/motion/collision_group.cpp
  src/motion/world.cpp
  src/motion/modifier.cpp
  src/motion/geometry.cpp
  src/motion/game_materials.cpp
  src/motion/motion_body.cpp
  src/motion/joint.cpp
  src/motion/mtn_constraint.cpp
  src/motion/physics.cpp
  src/motion/physics_world.cpp
  src/motion/physics_entity.cpp
  src/motion/physics_body.cpp
  src/motion/physics_shape.cpp
  src/motion/effector.cpp
  src/motion/contact_report.cpp
  src/motion/contact_analysis.cpp
  src/motion/extraction.cpp
  src/mot/world.cpp
  src/mot/entity.cpp
  src/mot/body.cpp
  src/mot/rigid_body.cpp
  src/mot/shape_sphere.cpp
  src/mot/shape_box.cpp
  src/mot/shape_capsule.cpp
  src/mot/shape_convex.cpp
  src/mot/shape_mesh.cpp
  src/mot/mesh_data.cpp
  src/mot/closest_point_triangle.cpp
  src/mot/collide_triangle_sphere.cpp
  src/mot/collide_triangle_capsule.cpp
  src/mot/mesh_patch_filter.cpp
  src/mot/collide_mesh_sphere.cpp
  src/mot/collide_mesh_capsule.cpp
  src/mot/collision_dispatcher.cpp
  src/mot/rotation.cpp
  src/mot/manifold.cpp
  src/mot/contact_record.cpp
  src/mot/broadphase.cpp
  src/mot/narrowphase.cpp
  src/mot/island.cpp
  src/mot/island_manager.cpp
  src/mot/solver_rows.cpp
  src/mot/solver_contacts.cpp
  src/mot/solver.cpp
  src/mot/constraint.cpp
  src/mot/joint_rows.cpp
  src/mot/body_contacts.cpp
  src/mot/cone_limit.cpp
  src/mot/joint_point_to_point.cpp
  src/mot/joint_hinge.cpp
  src/mot/joint_spherical.cpp
  src/crt/libm.cpp
  src/crt/qsort.cpp
  src/skl/skeleton.cpp
  src/skl/modifier.cpp
  src/skl/natives.cpp
  src/tbl/group.cpp
  src/tbl/shape.cpp
  src/tbl/modifier.cpp
  src/tbl/natives.cpp
  src/obj/object.cpp
  src/obj/group.cpp
  src/txt/modifier.cpp
  src/txt/text_file.cpp
  src/txt/dialog_sdk.cpp
  src/zde/zone.cpp
  src/zde/modifier.cpp
  src/zde/natives.cpp
  src/zde/world.cpp
  src/scr/natives.cpp
  src/obj/modifier.cpp
  src/obj/modifier_header.cpp
  src/obj/game_object.cpp
  src/obj/natives.cpp
  src/wor/world.cpp
  src/wor/sector.cpp
  src/wor/group.cpp
  src/wor/objects.cpp
  src/wor/world_callbacks.cpp
  src/wor/query_filters.cpp
  src/k3d/texture.cpp
  src/k3d/material.cpp
  src/k3d/visual.cpp
  src/k3d/curve.cpp
  src/k3d/events.cpp
  src/k3d/lensflare.cpp
  src/k3d/light.cpp
  src/k3d/light_modifier.cpp
  src/k3d/skin.cpp
  src/k3d/visual_modifier.cpp
  src/k3d/visual_modifier_mat_anim.cpp
  src/k3d/material_anim.cpp
  src/k3d/material_anim_layer.cpp
  src/k3d/material_anim_projector.cpp
  src/k3d/material_anim_commands.cpp
  src/k3d/material_anim_natives.cpp
  src/k3d/natives.cpp
  src/k3d/lightmap.cpp
  src/k3d/visibility.cpp
  src/k3d/object_volume.cpp
  src/k3d/scene.cpp
  src/snd/wave.cpp
  src/snd/set.cpp
  src/snd/smp.cpp
  src/snd/smx.cpp
  src/snd/attenuation.cpp
  src/snd/mixer.cpp
  src/snd/stream.cpp
  src/snd/system.cpp
  src/snd/kit.cpp
  src/snd/field.cpp
  src/snd/bind_shape.cpp
  src/snd/world.cpp
  src/snd/kit_modifier.cpp
  src/snd/slib_ai.cpp
  src/snd/snk_interface.cpp
  src/snd/snf_interface.cpp
  src/snd/natives.cpp
  src/vfx/par.cpp
  src/vfx/pam.cpp
  src/vfx/particles.cpp
  src/vfx/modifier.cpp
  src/vfx/natives.cpp
  src/k3d/texture_projector.cpp
  src/k3d/texture_projector_manager.cpp
  src/fire/records.cpp
  src/fire/shape.cpp
  src/fire/morph_shape.cpp
  src/fire/edit_text.cpp
  src/fire/place_object.cpp
  src/fire/movie.cpp
  src/fire/font.cpp
  src/fire/manager_file.cpp
  src/fire/manager.cpp
  src/fire/dps_registry.cpp
  src/fire/interface.cpp
  src/fire/display_object.cpp
  src/fire/movie_clip.cpp
  src/fire/text_field.cpp
  src/fire/tessellator.cpp
  src/fire/html_text.cpp
  src/fire/text_layout.cpp
  src/fire/draw.cpp
  src/fire/player.cpp
  src/fire/movie_element.cpp
  src/fire/debug_run.cpp
  src/fire/as/conversions.cpp
  src/fire/as/gc.cpp
  src/fire/as/object.cpp
  src/fire/as/array_object.cpp
  src/fire/as/function.cpp
  src/fire/as/scope.cpp
  src/fire/as/super_object.cpp
  src/fire/as/operators.cpp
  src/fire/as/action_names.cpp
  src/fire/as/activation.cpp
  src/fire/as/action_queue.cpp
  src/fire/as/runtime.cpp
  src/fire/as/stage_object.cpp
  src/fire/as/display_bounds.cpp
  src/fire/as/extended_events.cpp
  src/fire/as/intervals.cpp
  src/fire/as/timeline_scripts.cpp
  src/fire/as/builtins/builtins.cpp
  src/fire/as/builtins/object_class.cpp
  src/fire/as/builtins/function_class.cpp
  src/fire/as/builtins/array.cpp
  src/fire/as/builtins/string_class.cpp
  src/fire/as/builtins/number_class.cpp
  src/fire/as/builtins/boolean_class.cpp
  src/fire/as/builtins/math.cpp
  src/fire/as/builtins/global_functions.cpp
  src/fire/as/builtins/as_broadcaster.cpp
  src/fire/as/builtins/movie_clip.cpp
  src/fire/as/builtins/text_field.cpp
  src/fire/as/builtins/text_format.cpp
  src/fire/as/builtins/error.cpp
  src/fire/as/builtins/color.cpp
  src/fire/as/builtins/sound.cpp
  src/fire/as/builtins/fire_globals.cpp
)
target_include_directories(zd_engine PUBLIC src)
target_link_libraries(zd_engine PUBLIC zd_core)
# Physics (docs/formats/physics.md) mirrors the exe's SSE single-precision arithmetic operation by
# operation: no fused multiply-adds, so every product and sum rounds on its own as it does there.
set_source_files_properties(src/mth/trmatrix.cpp src/mth/wml.cpp src/cob/gmat.cpp src/cob/cob.cpp src/cob/reaper.cpp
                            src/dyn/dyn.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# So do the animation job (Edge's SSE code), the action tree's timing and the skeleton's matrices
# (docs/formats/animation.md).
set_source_files_properties(src/edge/animation.cpp src/edge/blend.cpp src/act/node_action.cpp src/act/node_item.cpp
                            src/act/node_anim.cpp src/act/node_mix.cpp src/act/node_blend.cpp src/act/node.cpp
                            src/act/tree.cpp src/act/modifier.cpp src/act/cur_signals.cpp src/act/magic_box.cpp src/mth/matrix.cpp
                            src/mth/matrix_interp.cpp src/mth/vec_angle.cpp src/skl/modifier.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And MOTION: the engine's layer, the library and the CRT's maths they use (docs/formats/motion.md 11.1).
set_source_files_properties(src/motion/motion_body.cpp src/motion/joint.cpp src/motion/mtn_constraint.cpp src/motion/physics.cpp src/motion/physics_world.cpp
                            src/motion/physics_entity.cpp src/motion/physics_body.cpp src/motion/physics_shape.cpp
                            src/motion/effector.cpp src/motion/contact_report.cpp src/motion/contact_analysis.cpp
                            src/motion/extraction.cpp src/mot/body_contacts.cpp
                            src/mot/world.cpp src/mot/entity.cpp src/mot/body.cpp src/mot/rigid_body.cpp
                            src/mot/shape_sphere.cpp src/mot/shape_box.cpp src/mot/shape_capsule.cpp
                            src/mot/shape_convex.cpp src/mot/shape_mesh.cpp src/mot/mesh_data.cpp src/crt/libm.cpp
                            src/mot/closest_point_triangle.cpp src/mot/collide_triangle_sphere.cpp
                            src/mot/collide_triangle_capsule.cpp src/mot/mesh_patch_filter.cpp
                            src/mot/collide_mesh_sphere.cpp src/mot/collide_mesh_capsule.cpp
                            src/mot/collision_dispatcher.cpp src/mot/rotation.cpp src/mot/manifold.cpp
                            src/mot/contact_record.cpp src/mot/broadphase.cpp src/mot/narrowphase.cpp
                            src/mot/island.cpp src/mot/island_manager.cpp src/mot/solver_rows.cpp
                            src/mot/solver_contacts.cpp src/mot/solver.cpp src/crt/qsort.cpp
                            src/mot/constraint.cpp src/mot/joint_rows.cpp src/mot/cone_limit.cpp
                            src/mot/joint_point_to_point.cpp src/mot/joint_hinge.cpp src/mot/joint_spherical.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the skin palette (0x5199A0, k3d/skin.h), and the sound fields' bind shapes (snd/bind_shape.h).
set_source_files_properties(src/k3d/skin.cpp src/snd/bind_shape.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And Pilot's navmesh locate, A* and string pull (pilot/vec4.h: the exe's SSE lanes), docs/formats/nav.md 3.
set_source_files_properties(src/pilot/nav_mesh.cpp src/pilot/nav_mesh_locate.cpp src/pilot/geometry.cpp
                            src/pilot/nav_mesh_manager.cpp src/pilot/astar_with_fanning.cpp src/pilot/pathfinder.cpp src/pilot/nav_link_builder.cpp
                            src/pilot/pathfinder_corners.cpp src/navigation/path.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# The gamecode (rabbids::, Rabbids.win32.f.dll) as its own shared library, librabbids.dylib next
# to the executables, which load it at start-up (ai/library.h). Its includes reach only src/abi,
# src/core, src/reflx and src/rabbids (docs/conventions.md, 2); it exports rabbids_Library_start
# and the tools' zd_rabbids_ToolsGet.
add_library(rabbids SHARED
  src/rabbids/library.cpp
  src/rabbids/sfx_particule_auto_destroy.cpp
  src/rabbids/sfx_manager.cpp
  src/rabbids/puppet_effects.cpp
  src/rabbids/character_vfx.cpp
  src/rabbids/character_vfx_hits.cpp
  src/rabbids/character_vfx_cut.cpp
  src/rabbids/gore_log.cpp
  src/rabbids/tools.cpp
  src/rabbids/steering.cpp
  src/rabbids/human_puppet_fps.cpp
  src/rabbids/puppet_actions.cpp
  src/rabbids/playable_actor.cpp
  src/rabbids/playable_actor_flash_light.cpp
  src/rabbids/playable_actor_blood.cpp
  src/rabbids/cam_playable_actor_camera.cpp
  src/rabbids/cam_playable_actor_camera_modes.cpp
  src/rabbids/player_manager.cpp
  src/rabbids/player_manager_keys.cpp
  src/rabbids/characters_cycling_manager.cpp
  src/rabbids/sound_bank_object.cpp
  src/rabbids/sound_kit_player.cpp
  src/rabbids/gmat_manager.cpp
  src/rabbids/human_puppet_fps_footsteps.cpp
  src/rabbids/puppet_signals.cpp
  src/rabbids/puppet_ragdoll.cpp
  src/rabbids/playable_actor_landing.cpp
  src/rabbids/playable_actor_breath.cpp
  src/rabbids/playable_actor_explore.cpp
  src/rabbids/playable_actor_behaviours.cpp
  src/rabbids/playable_actor_weapon.cpp
  src/rabbids/playable_actor_reload.cpp
  src/rabbids/player_controller.cpp
  src/rabbids/state_machine.cpp
  src/rabbids/behaviour_manager.cpp
  src/rabbids/behaviour_table.cpp
  src/rabbids/behaviour_arms.cpp
  src/rabbids/behaviour_arms_aim.cpp
  src/rabbids/behaviour_walk.cpp
  src/rabbids/behaviour_stand_still.cpp
  src/rabbids/behaviour_run.cpp
  src/rabbids/behaviour_stamina_refill.cpp
  src/rabbids/behaviour_after_raise.cpp
  src/rabbids/behaviour_interaction.cpp
  src/rabbids/behaviour_crouch_in.cpp
  src/rabbids/behaviour_crouched.cpp
  src/rabbids/behaviour_obstacle.cpp
  src/rabbids/entity_command.cpp
  src/rabbids/generic_action_map.cpp
  src/rabbids/human_puppet_fps_generic_actions.cpp
  src/rabbids/human_puppet_fps_crouch.cpp
  src/rabbids/human_puppet_fps_recoil.cpp
  src/rabbids/human_puppet_fps_arms.cpp
  src/rabbids/playable_actor_interaction.cpp
  src/rabbids/ai_manager.cpp
  src/rabbids/interactive_objects_manager.cpp
  src/rabbids/interactive_template.cpp
  src/rabbids/crouch_area.cpp
  src/rabbids/obstacle_low.cpp
  src/rabbids/slide_area.cpp
  src/rabbids/behaviour_slide.cpp
  src/rabbids/interactive_callback.cpp
  src/rabbids/ladder.cpp
  src/rabbids/behaviour_ladder.cpp
  src/rabbids/behaviour_commode.cpp
  src/rabbids/string_struct.cpp
  src/rabbids/hud.cpp
  src/rabbids/hud_element.cpp
  src/rabbids/hud_crosshair.cpp
  src/rabbids/hud_hit_screen.cpp
  src/rabbids/string_format.cpp
  src/rabbids/playable_actor_hud.cpp
  src/rabbids/weapon_entity_crosshair.cpp
  src/rabbids/game_manager.cpp
  src/rabbids/game_manager_weapons.cpp
  src/rabbids/game_flow.cpp
  src/rabbids/fire_manager.cpp
  src/rabbids/shape_manager.cpp
  src/rabbids/human_puppet_fps_lower_body.cpp
  src/rabbids/entity.cpp
  src/rabbids/actor.cpp
  src/rabbids/actor_damage.cpp
  src/rabbids/actor_corpse.cpp
  src/rabbids/paf.cpp
  src/rabbids/mat_anim_group.cpp
  src/rabbids/shape_manager_channels.cpp
  src/rabbids/behaviour_action.cpp
  src/rabbids/behaviour_hit.cpp
  src/rabbids/behaviour_hit_reaction.cpp
  src/rabbids/behaviour_hit_reaction_ragdoll.cpp
  src/rabbids/hit_action_map.cpp
  src/rabbids/behaviour_finish_him_freeze.cpp
  src/rabbids/behaviour_finish_him.cpp
  src/rabbids/bunny_controller_finish_him.cpp
  src/rabbids/bunny_actor_finish_him.cpp
  src/rabbids/bunny_actor_push.cpp
  src/rabbids/behaviour_player_hit.cpp
  src/rabbids/behaviour_death.cpp
  src/rabbids/behaviour_prepare_attack.cpp
  src/rabbids/behaviour_punch.cpp
  src/rabbids/behaviour_wait_upright.cpp
  src/rabbids/behaviour_grab.cpp
  src/rabbids/behaviour_paired_action.cpp
  src/rabbids/behaviour_paired_bunny.cpp
  src/rabbids/behaviour_paired_player.cpp
  src/rabbids/playable_actor_attacked.cpp
  src/rabbids/playable_actor_health.cpp
  src/rabbids/bunny_actor_damage.cpp
  src/rabbids/attack_type.cpp
  src/rabbids/weapon_entity.cpp
  src/rabbids/weapon_entity_hand_to_hand.cpp
  src/rabbids/weapon_entity_hand_to_hand_sweeps.cpp
  src/rabbids/weapon_entity_press_hits.cpp
  src/rabbids/weapon_entity_reload.cpp
  src/rabbids/projectile_base.cpp
  src/rabbids/projectile_ray.cpp
  src/rabbids/effect_base.cpp
  src/rabbids/effect_bullet_impact.cpp
  src/rabbids/weapon_puppet.cpp
  src/rabbids/behaviour_aim.cpp
  src/rabbids/behaviour_shoot.cpp
  src/rabbids/behaviour_melee_attack.cpp
  src/rabbids/behaviour_push.cpp
  src/rabbids/behaviour_reload.cpp
  src/rabbids/player_controller_weapon.cpp
  src/rabbids/actor_detector.cpp
  src/rabbids/puppet.cpp
  src/rabbids/local_time.cpp
  src/rabbids/enum_object_manager.cpp
  src/rabbids/enum_list_enum_manager.cpp
  src/rabbids/enum_mta_manager.cpp
  src/rabbids/enum_skin_set_manager.cpp
  src/rabbids/door.cpp
  src/rabbids/crossable_gen.cpp
  src/rabbids/door_states.cpp
  src/rabbids/door_zombies.cpp
  src/rabbids/door_blocker.cpp
  src/rabbids/sound_manager.cpp
  src/rabbids/sound_area_for_manager.cpp
  src/rabbids/entity_manager.cpp
  src/rabbids/enemy_manager.cpp
  src/rabbids/zombi_tunning.cpp
  src/rabbids/ai_spawner_template.cpp
  src/rabbids/bunny_actor.cpp
  src/rabbids/bunny_actor_links.cpp
  src/rabbids/base_enemy_puppet.cpp
  src/rabbids/bunny_puppet.cpp
  src/rabbids/bunny_puppet_generic_actions.cpp
  src/rabbids/compass_rose.cpp
  src/rabbids/obstacle_avoidance.cpp
  src/rabbids/soft_col.cpp
  src/rabbids/bunny_behaviour_table.cpp
  src/rabbids/bunny_controller.cpp
  src/rabbids/bunny_controller_states.cpp
  src/rabbids/behaviour_play_action.cpp
  src/rabbids/behaviour_generic_action.cpp
  src/rabbids/behaviour_delayed_action.cpp
  src/rabbids/behaviour_path_move.cpp
  src/rabbids/behaviour_path_move_links.cpp
  src/rabbids/behaviour_chase.cpp
  src/rabbids/behaviour_move_and_play.cpp
  src/rabbids/behaviour_scripted_move.cpp
  src/rabbids/actor_detector_perception.cpp
  src/rabbids/interest_manager.cpp
  src/rabbids/playable_actor_stimuli.cpp
)
target_include_directories(rabbids PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(rabbids PRIVATE zd_reflx zd_core)
# Only the two exports are visible: the base code linked in stays the library's own.
set_target_properties(rabbids zd_reflx zd_core PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
# The torch's placement, the ground ray and the footsteps, landing, first move and breath follow the DLL's SSE
# arithmetic (rabbids/matrix.h): no fused multiply-adds
set_source_files_properties(src/rabbids/playable_actor_flash_light.cpp src/rabbids/puppet_actions.cpp
                            src/rabbids/playable_actor_blood.cpp
                            src/rabbids/gmat_manager.cpp src/rabbids/human_puppet_fps_footsteps.cpp
                            src/rabbids/playable_actor_landing.cpp src/rabbids/behaviour_walk.cpp
                            src/rabbids/playable_actor_breath.cpp src/rabbids/playable_actor_interaction.cpp
                            src/rabbids/playable_actor_explore.cpp src/rabbids/entity_command.cpp
                            src/rabbids/behaviour_crouch_in.cpp src/rabbids/behaviour_obstacle.cpp
                            src/rabbids/behaviour_stand_still.cpp src/rabbids/human_puppet_fps_crouch.cpp
                            src/rabbids/human_puppet_fps_recoil.cpp src/rabbids/human_puppet_fps_arms.cpp
                            src/rabbids/interactive_objects_manager.cpp src/rabbids/interactive_template.cpp
                            src/rabbids/crouch_area.cpp src/rabbids/obstacle_low.cpp
                            src/rabbids/slide_area.cpp src/rabbids/behaviour_slide.cpp
                            src/rabbids/interactive_callback.cpp src/rabbids/ladder.cpp src/rabbids/behaviour_ladder.cpp
                            src/rabbids/door.cpp src/rabbids/door_states.cpp src/rabbids/entity.cpp src/rabbids/crossable_gen.cpp
                            src/rabbids/door_zombies.cpp src/rabbids/behaviour_path_move_links.cpp
                            src/rabbids/door_blocker.cpp src/rabbids/behaviour_commode.cpp
                            src/rabbids/enum_object_manager.cpp src/rabbids/enum_list_enum_manager.cpp
                            src/rabbids/shape_manager.cpp src/rabbids/ai_spawner_template.cpp
                            src/rabbids/bunny_actor.cpp src/rabbids/base_enemy_puppet.cpp src/rabbids/bunny_puppet.cpp
                            src/rabbids/compass_rose.cpp src/rabbids/obstacle_avoidance.cpp src/rabbids/soft_col.cpp
                            src/rabbids/enemy_manager.cpp src/rabbids/actor.cpp src/rabbids/actor_detector.cpp
                            src/rabbids/bunny_controller.cpp src/rabbids/bunny_controller_states.cpp
                            src/rabbids/behaviour_path_move.cpp src/rabbids/behaviour_chase.cpp
                            src/rabbids/behaviour_move_and_play.cpp src/rabbids/behaviour_scripted_move.cpp
                            src/rabbids/behaviour_generic_action.cpp src/rabbids/actor_detector_perception.cpp
                            src/rabbids/interest_manager.cpp src/rabbids/playable_actor_stimuli.cpp
                            src/rabbids/behaviour_prepare_attack.cpp src/rabbids/behaviour_punch.cpp
                            src/rabbids/behaviour_grab.cpp src/rabbids/behaviour_paired_action.cpp
                            src/rabbids/behaviour_paired_bunny.cpp src/rabbids/behaviour_paired_player.cpp
                            src/rabbids/cam_playable_actor_camera.cpp src/rabbids/cam_playable_actor_camera_modes.cpp
                            src/rabbids/puppet_effects.cpp src/rabbids/sfx_particule_auto_destroy.cpp
                            src/rabbids/sfx_manager.cpp src/rabbids/sound_manager.cpp
                            src/rabbids/character_vfx.cpp src/rabbids/character_vfx_hits.cpp src/rabbids/character_vfx_cut.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# What zd_player and zd_viewer share to run the player (tools only): the gamecode library loaded
# and driven through the engine, and the scripted input.
add_library(zd_play STATIC src/tools/player_session.cpp src/tools/input_script.cpp src/tools/motion_listing.cpp)
target_link_libraries(zd_play PUBLIC zd_engine)
add_dependencies(zd_play rabbids)

# Command-line tools for checking the engine against the Python tools.
add_executable(zd_dump src/tools/dump.cpp)
target_link_libraries(zd_dump PRIVATE zd_engine zd_reflx)
add_executable(zd_scene src/tools/scene.cpp)
target_link_libraries(zd_scene PRIVATE zd_engine)
add_executable(zd_sound src/tools/sound.cpp)
target_link_libraries(zd_sound PRIVATE zd_engine)
add_executable(zd_player src/tools/player.cpp)
target_link_libraries(zd_player PRIVATE zd_play)
add_executable(zd_physics src/tools/physics.cpp src/tools/motion_listing.cpp src/tools/motion_drop.cpp src/tools/motion_chain.cpp)
target_link_libraries(zd_physics PRIVATE zd_engine)
add_executable(zd_fire src/tools/fire.cpp)
target_link_libraries(zd_fire PRIVATE zd_engine)
add_executable(zd_nav src/tools/nav.cpp)
target_link_libraries(zd_nav PRIVATE zd_engine)

# Metal renderer and macOS platform layer. The renderer's files share Renderer::Impl through
# render/metal/renderer_impl.h (docs/engine.md, Renderer).
set(ZD_RENDER_SOURCES
  src/render/metal/renderer.mm
  src/render/metal/device.mm
  src/render/metal/resources.mm
  src/render/metal/scene.mm
  src/render/metal/lights.mm
  src/render/metal/visual_items.mm
  src/render/metal/shadows.mm
  src/render/metal/gbuffer.mm
  src/render/metal/forward.mm
  src/render/metal/projector_material.mm
  src/render/metal/particles.mm
  src/render/metal/texture_projection.mm
  src/render/metal/effects.mm
  src/render/metal/postprocess.mm
  src/render/metal/view_settings.mm
  src/render/metal/debug.mm
  src/render/metal/gpu_profiler.mm
  src/render/metal/fire.mm
)
add_library(zd_render STATIC ${ZD_RENDER_SOURCES})
target_link_libraries(zd_render PUBLIC zd_engine "-framework Metal" "-framework CoreGraphics" "-framework ImageIO"
                      "-framework Foundation")
add_library(zd_platform STATIC src/platform/macos/app.mm src/platform/macos/audio.cpp)
target_link_libraries(zd_platform PUBLIC zd_engine "-framework AppKit" "-framework Metal" "-framework MetalKit"
                      "-framework QuartzCore" "-framework AudioToolbox" "-framework CoreAudio")
set_source_files_properties(${ZD_RENDER_SOURCES} src/platform/macos/app.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# The viewer. It loads the shader libraries from shaders/ next to the executable.
add_executable(zd_viewer src/app/viewer.cpp)
target_link_libraries(zd_viewer PRIVATE zd_render zd_platform zd_play)
# Shaders: laid out like the game's Shaders/ folders (docs/engine.md, Shaders). Like the game,
# which compiles each .fx on its own, each .metal file becomes its own library,
# shaders/<dir>/<name>.metallib next to the executables, so files can reuse entry-point names
# (GM_ps_Main, FW_vs_Main, ...). -fpreserve-invariance with [[position, invariant]], like the
# game's ISOLATE around its position transforms: an object's layers draw the same geometry through
# different shaders and pipelines (a refracting SplashRabbids copy, then its other layers, which may
# be BasicRabbids) with LESSEQUAL against the depth the first wrote, so positions must match exactly.
file(GLOB_RECURSE ZD_SHADER_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/shaders/*.metal)
file(GLOB_RECURSE ZD_SHADER_HEADERS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/shaders/*.h)
set(ZD_SHADER_LIBS)
foreach(src ${ZD_SHADER_SOURCES})
  file(RELATIVE_PATH rel ${CMAKE_SOURCE_DIR}/shaders ${src})
  string(REGEX REPLACE "\\.metal$" "" name ${rel})
  get_filename_component(dir ${CMAKE_BINARY_DIR}/shaders/${name} DIRECTORY)
  set(air ${CMAKE_BINARY_DIR}/shaders/air/${name}.air)
  set(lib ${CMAKE_BINARY_DIR}/shaders/${name}.metallib)
  get_filename_component(airDir ${air} DIRECTORY)
  file(MAKE_DIRECTORY ${dir} ${airDir})
  add_custom_command(OUTPUT ${lib}
    COMMAND xcrun -sdk macosx metal -c -fpreserve-invariance -I ${CMAKE_SOURCE_DIR}/shaders ${src} -o ${air}
    COMMAND xcrun -sdk macosx metallib ${air} -o ${lib}
    DEPENDS ${src} ${ZD_SHADER_HEADERS}
    COMMENT "Compiling shader ${rel}" VERBATIM)
  list(APPEND ZD_SHADER_LIBS ${lib})
endforeach()
add_custom_target(zd_shaders ALL DEPENDS ${ZD_SHADER_LIBS} SOURCES ${ZD_SHADER_SOURCES} ${ZD_SHADER_HEADERS})
add_dependencies(zd_viewer zd_shaders)
