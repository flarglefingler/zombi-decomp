cmake_minimum_required(VERSION 3.25)
# The version ZOMBI.app carries in its Info.plist: the reimplementation's own
project(zombi_engine VERSION 0.1.0 LANGUAGES C CXX OBJCXX)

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
add_library(zd_core STATIC src/Gear/log.cpp src/Gear/random.cpp src/Gear/fatal.cpp src/Gear/debug_switches.cpp)

# The gamecode's include root: only src/Abi, src/Gear and src/Rabbids (its reflection reader
# is src/Rabbids/reflx), so the gamecode can't include an engine or host module
# (docs/conventions.md, 2). Symlinks into src/, made at configure time.
set(ZD_GAMECODE_INCLUDE ${CMAKE_BINARY_DIR}/gamecode_include)
file(MAKE_DIRECTORY ${ZD_GAMECODE_INCLUDE})
foreach(dir Abi Gear Rabbids)
  get_filename_component(name ${dir} NAME)
  file(CREATE_LINK ${CMAKE_SOURCE_DIR}/src/${dir} ${ZD_GAMECODE_INCLUDE}/${name} SYMBOLIC)
endforeach()
target_include_directories(zd_core PRIVATE ${ZD_GAMECODE_INCLUDE})

# The gamecode's reflection reader (reflx::, docs/formats/reflection.md): linked into the gamecode
# library and the tools, never into the engine.
add_library(zd_reflx STATIC src/Rabbids/reflx/reflection.cpp)
target_include_directories(zd_reflx PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(zd_reflx PUBLIC zd_core)

# The codec behind the original Bink call layer, built from a pinned, unmodified release.
include(src/LyN/bink/ffmpeg.cmake)
# The demuxer and codecs live beside the dev tools in the build directory (ZOMBI.app carries its
# own copies, src/Host/app/zombi_app.cmake). Imported dylibs do not supply a build rpath to our
# tool targets on macOS.
if(APPLE)
  set(CMAKE_BUILD_RPATH "@executable_path/ffmpeg/lib")
endif()

# Engine core: data formats and systems, no platform code. Mirrors LyN's modules. The gamecode
# isn't in it: it reaches the engine through the AI function table and the interfaces in src/Abi,
# which the engine implements (the natives with their modules, registered in ai/function_table).
add_library(zd_engine STATIC
  src/LyN/big/lzo.cpp
  src/LyN/big/archive.cpp
  src/LyN/big/chunk_cache.cpp
  src/LyN/big/open_files.cpp
  src/LyN/res/resource.cpp
  src/LyN/reflx/node_stream.cpp
  src/LyN/reflx/identifiable_services.cpp
  src/LyN/bink/stream.cpp
  src/LyN/bink/binkw32.cpp
  src/LyN/bink/player.cpp
  src/LyN/boot_environment/boot_sequence.cpp
  src/LyN/boot_environment/implementation.cpp
  src/LyN/ai/instance.cpp
  src/LyN/ai/reflection_files.cpp
  src/LyN/ai/config.cpp
  src/LyN/ai/modifier.cpp
  src/LyN/ai/class_registrator.cpp
  src/LyN/ai/curves.cpp
  src/LyN/ai/engine.cpp
  src/LyN/ai/function_table.cpp
  src/LyN/ai/interface_registry.cpp
  src/LyN/ai/library.cpp
  src/LyN/ai/universe.cpp
  src/LyN/edgeanim/track_list.cpp
  src/LyN/edgeanim/skeleton.cpp
  src/LyN/edgeanim/animation.cpp
  src/LyN/edgeanim/blend.cpp
  src/LyN/act/action.cpp
  src/LyN/act/kit.cpp
  src/LyN/act/tree/node.cpp
  src/LyN/act/tree/node_action.cpp
  src/LyN/act/tree/node_item.cpp
  src/LyN/act/tree/node_anim.cpp
  src/LyN/act/tree/node_mix.cpp
  src/LyN/act/tree/node_blend.cpp
  src/LyN/act/tree/tree.cpp
  src/LyN/act/modifier.cpp
  src/LyN/act/signal_sounds.cpp
  src/LyN/act/natives.cpp
  src/LyN/act/cur_signals.cpp
  src/LyN/act/magic_box.cpp
  src/LyN/ani/modifier.cpp
  src/LyN/eve/track_list.cpp
  src/LyN/eve/transport.cpp
  src/LyN/eve/event_modifier.cpp
  src/LyN/eve/natives.cpp
  src/LyN/eve/tracks/track.cpp
  src/LyN/eve/tracks/animation.cpp
  src/LyN/eve/tracks/action.cpp
  src/LyN/eve/tracks/camera_order.cpp
  src/LyN/eve/tracks/cina.cpp
  src/LyN/eve/tracks/script.cpp
  src/LyN/eve/tracks/snapshot.cpp
  src/LyN/eve/tracks/sound.cpp
  src/LyN/eve/tracks/parameter.cpp
  src/LyN/eve/tracks/transform.cpp
  src/LyN/eve/tracks/trigger.cpp
  src/LyN/eve/tracks/video.cpp
  src/LyN/cam/view.cpp
  src/LyN/cam/natives.cpp
  src/LyN/cam/modifier.cpp
  src/LyN/cam/display_interface.cpp
  src/LyN/io/input.cpp
  src/LyN/io/last_device.cpp
  src/LyN/io/pad.cpp
  src/LyN/time/time.cpp
  src/LyN/lyn/user_manager.cpp
  src/LyN/mth/trmatrix.cpp
  src/LyN/mth/matrix.cpp
  src/LyN/mth/matrix_interp.cpp
  src/LyN/mth/vec_angle.cpp
  src/LyN/mth/wml.cpp
  src/LyN/mth/float.cpp
  src/LyN/mth/float_curve.cpp
  src/LyN/mth/float_math.cpp
  src/LyN/mth/random_seed.cpp
  src/LyN/mth/vec_math.cpp
  src/LyN/mth/natives.cpp
  src/LyN/mth/quaternion.cpp
  src/LyN/cob/gmat.cpp
  src/LyN/cob/cob.cpp
  src/LyN/cob/reaper.cpp
  src/LyN/cob/modifier.cpp
  src/LyN/dyn/dyn.cpp
  src/LyN/dyn/modifier.cpp
  src/LyN/dyn/natives.cpp
  src/LyN/net/modifier.cpp
  src/LyN/net/natives.cpp
  src/LyN/physics/queries.cpp
  src/LyN/physics/capsule_cast.cpp
  src/LyN/pilot/nav_mesh.cpp
  src/LyN/pilot/nav_mesh_locate.cpp
  src/LyN/pilot/geometry.cpp
  src/LyN/pilot/nav_mesh_manager.cpp
  src/LyN/pilot/astar_node_hash_map.cpp
  src/LyN/pilot/astar_open_list.cpp
  src/LyN/pilot/astar_with_fanning.cpp
  src/LyN/pilot/pathfinder.cpp
  src/LyN/pilot/pathfinder_corners.cpp
  src/LyN/pilot/global_nav_links_manager.cpp
  src/LyN/pilot/nav_link_builder.cpp
  src/LyN/pilot/nav_link_id.cpp
  src/LyN/pilot/edge_link_builder.cpp
  src/LyN/pilot/edge_link_geometry.cpp
  src/LyN/pilot/nav_mesh_query.cpp
  src/LyN/navigation/implementation.cpp
  src/LyN/navigation/path.cpp
  src/LyN/navigation/editor_implementation.cpp
  src/LyN/nav/nav_file.cpp
  src/LyN/nav/modifier.cpp
  src/LyN/nav/nmob.cpp
  src/LyN/nav/nmob/modifier.cpp
  src/LyN/nav/nmob/delayed_placement.cpp
  src/LyN/pilot/actor_manager.cpp
  src/LyN/pilot/nav_mesh_frame.cpp
  src/LyN/motion/mtn/file.cpp
  src/LyN/motion/collision_group.cpp
  src/LyN/motion/mtn/modifier.cpp
  src/LyN/motion/geometry.cpp
  src/LyN/motion/hit_surface.cpp
  src/LyN/motion/game_materials.cpp
  src/LyN/motion/mtn/motion_body.cpp
  src/LyN/motion/joint.cpp
  src/LyN/motion/mtn/mtn_constraint.cpp
  src/LyN/motion/physics.cpp
  src/LyN/motion/physics_world.cpp
  src/LyN/motion/physics_entity.cpp
  src/LyN/motion/physics_body.cpp
  src/LyN/motion/physics_body_ignore.cpp
  src/LyN/motion/body_box_query.cpp
  src/LyN/motion/zone_repulsive.cpp
  src/LyN/motion/zone_door.cpp
  src/LyN/motion/zone_floating.cpp
  src/LyN/motion/sound_play.cpp
  src/LyN/motion/physics_shape.cpp
  src/LyN/motion/mtn/effector.cpp
  src/LyN/motion/contact_report.cpp
  src/LyN/motion/contact_analysis.cpp
  src/LyN/motion/extraction.cpp
  src/LyN/mot/world.cpp
  src/LyN/mot/entity.cpp
  src/LyN/mot/body.cpp
  src/LyN/mot/rigid_body.cpp
  src/LyN/mot/shapes/shape_sphere.cpp
  src/LyN/mot/shapes/shape_box.cpp
  src/LyN/mot/shapes/shape_capsule.cpp
  src/LyN/mot/shapes/shape_convex.cpp
  src/LyN/mot/shapes/convex/quickhull.cpp
  src/LyN/mot/shapes/convex/convex_polytope.cpp
  src/LyN/mot/shapes/convex/face_planes.cpp
  src/LyN/mot/shapes/convex/mass_properties.cpp
  src/LyN/mot/shapes/convex/support_map.cpp
  src/LyN/mot/shapes/shape_mesh.cpp
  src/LyN/mot/shapes/mesh_data.cpp
  src/LyN/mot/shapes/mesh_tree.cpp
  src/LyN/mot/shapes/mesh_tree_walk.cpp
  src/LyN/mot/collision/closest_point_triangle.cpp
  src/LyN/mot/collision/collide_triangle_sphere.cpp
  src/LyN/mot/collision/collide_triangle_capsule.cpp
  src/LyN/mot/collision/mesh_patch_filter.cpp
  src/LyN/mot/collision/collide_mesh_sphere.cpp
  src/LyN/mot/collision/collide_mesh_capsule.cpp
  src/LyN/mot/collision/collide_mesh_box.cpp
  src/LyN/mot/collision/mpr.cpp
  src/LyN/mot/collision/polygon_clip.cpp
  src/LyN/mot/collision/collide_box_box.cpp
  src/LyN/mot/collision/collide_sphere_box.cpp
  src/LyN/mot/collision/collide_sphere_sphere.cpp
  src/LyN/mot/collision/collide_sphere_capsule.cpp
  src/LyN/mot/collision/collide_capsule_capsule.cpp
  src/LyN/mot/collision/collide_triangle_hull.cpp
  src/LyN/mot/collision/collide_mesh_hull.cpp
  src/LyN/mot/collision/collide_box_hull.cpp
  src/LyN/mot/collision/collide_hull_hull.cpp
  src/LyN/mot/collision/box_polytope.cpp
  src/LyN/mot/collision/polytope_sat.cpp
  src/LyN/mot/collision/polytope_contacts.cpp
  src/LyN/mot/collision/collide_triangle_box.cpp
  src/LyN/mot/collision/gjk_simplex.cpp
  src/LyN/mot/collision/gjk_box_segment.cpp
  src/LyN/mot/collision/gjk_hull.cpp
  src/LyN/mot/collision/collide_box_capsule.cpp
  src/LyN/mot/collision/polytope_segment.cpp
  src/LyN/mot/collision/collide_sphere_hull.cpp
  src/LyN/mot/collision/collide_capsule_hull.cpp
  src/LyN/mot/collision/collision_dispatcher.cpp
  src/LyN/mot/rotation.cpp
  src/LyN/mot/collision/manifold.cpp
  src/LyN/mot/collision/contact_record.cpp
  src/LyN/mot/collision/broadphase.cpp
  src/LyN/mot/collision/narrowphase.cpp
  src/LyN/mot/collision/narrowphase_overlaps.cpp
  src/LyN/mot/collision/overlap_record.cpp
  src/LyN/mot/collision/overlap_tests.cpp
  src/LyN/mot/collision/overlap_mesh_box.cpp
  src/LyN/mot/collision/overlap_mesh_sphere.cpp
  src/LyN/mot/collision/overlap_triangle_box.cpp
  src/LyN/mot/solver/island.cpp
  src/LyN/mot/solver/island_manager.cpp
  src/LyN/mot/solver/solver_rows.cpp
  src/LyN/mot/solver/solver_contacts.cpp
  src/LyN/mot/solver/solver.cpp
  src/LyN/mot/joints/constraint.cpp
  src/LyN/mot/joints/joint_rows.cpp
  src/LyN/mot/body_contacts.cpp
  src/LyN/mot/body_overlaps.cpp
  src/LyN/mot/joints/cone_limit.cpp
  src/LyN/mot/joints/joint_point_to_point.cpp
  src/LyN/mot/joints/joint_hinge.cpp
  src/LyN/mot/joints/joint_spherical.cpp
  src/LyN/mot/queries/ray_near.cpp
  src/LyN/mot/queries/ray_sphere.cpp
  src/LyN/mot/queries/ray_box.cpp
  src/LyN/mot/queries/ray_capsule.cpp
  src/LyN/mot/queries/ray_hull.cpp
  src/LyN/mot/queries/ray_mesh.cpp
  src/LyN/mot/queries/world_query.cpp
  src/LyN/mot/queries/world_sweeps.cpp
  src/LyN/mot/queries/contact_query.cpp
  src/LyN/mot/queries/contact_shapes.cpp
  src/LyN/mot/queries/contact_round.cpp
  src/LyN/mot/queries/contact_polytope.cpp
  src/LyN/mot/queries/contact_mesh.cpp
  src/LyN/mot/queries/contact_box.cpp
  src/LyN/mot/queries/box_descriptor.cpp
  src/LyN/mot/joints/joint_ccd.cpp
  src/LyN/mot/ccd/ccd_pass.cpp
  src/LyN/mot/queries/world_overlaps.cpp
  src/LyN/mot/queries/sweep_shapes.cpp
  src/LyN/mot/queries/sweep_mesh.cpp
  src/LyN/crt/libm.cpp
  src/LyN/crt/qsort.cpp
  src/LyN/skl/skeleton.cpp
  src/LyN/skl/modifier.cpp
  src/LyN/skl/natives.cpp
  src/LyN/tbl/group.cpp
  src/LyN/tbl/shape.cpp
  src/LyN/tbl/modifier.cpp
  src/LyN/tbl/natives.cpp
  src/LyN/obj/object.cpp
  src/LyN/obj/group.cpp
  src/LyN/obj/group/modifier.cpp
  src/LyN/txt/modifier.cpp
  src/LyN/txt/text_file.cpp
  src/LyN/txt/dialog_sdk.cpp
  src/LyN/zde/zone.cpp
  src/LyN/zde/zone_point.cpp
  src/LyN/zde/modifier.cpp
  src/LyN/zde/natives.cpp
  src/LyN/zde/world.cpp
  src/LyN/scr/natives.cpp
  src/LyN/scr/format.cpp
  src/LyN/scr/program.cpp
  src/LyN/scr/evaluator.cpp
  src/LyN/scr/environment.cpp
  src/LyN/scr/registry.cpp
  src/LyN/scr/modifier.cpp
  src/LyN/scr/rule_states.cpp
  src/LyN/scr/runtime.cpp
  src/LyN/scr/world_reinit.cpp
  src/LyN/str/font_data.cpp
  src/LyN/str/natives.cpp
  src/LyN/str/layout.cpp
  src/LyN/str/system.cpp
  src/LyN/obj/modifier.cpp
  src/LyN/obj/modifier_header.cpp
  src/LyN/obj/game_object.cpp
  src/LyN/obj/natives.cpp
  src/LyN/wor/world.cpp
  src/LyN/wor/sector.cpp
  src/LyN/wor/group.cpp
  src/LyN/wor/objects.cpp
  src/LyN/wor/objects_check.cpp
  src/LyN/wor/object_lists.cpp
  src/LyN/wor/loading.cpp
  src/LyN/savegame/files.cpp
  src/LyN/savegame/jobs.cpp
  src/LyN/wor/natives.cpp
  src/LyN/wor/world_callbacks.cpp
  src/LyN/wor/query_filters.cpp
  src/LyN/k3d/texture.cpp
  src/LyN/k3d/material.cpp
  src/LyN/k3d/visual/visual.cpp
  src/LyN/k3d/visual/geometric_ray.cpp
  src/LyN/k3d/curve.cpp
  src/LyN/k3d/natives.cpp
  src/LyN/k3d/display_viewport.cpp
  src/LyN/k3d/lensflare.cpp
  src/LyN/k3d/lensflare_modifier.cpp
  src/LyN/k3d/light.cpp
  src/LyN/k3d/light_modifier.cpp
  src/LyN/k3d/effect_modifier.cpp
  src/LyN/k3d/trail.cpp
  src/LyN/k3d/visual/skin.cpp
  src/LyN/k3d/visual/visual_modifier.cpp
  src/LyN/k3d/visual/visual_modifier_mat_anim.cpp
  src/LyN/k3d/material_anim/material_anim.cpp
  src/LyN/k3d/material_anim/material_anim_layer.cpp
  src/LyN/k3d/material_anim/material_anim_projector.cpp
  src/LyN/k3d/material_anim/material_anim_commands.cpp
  src/LyN/k3d/material_anim/material_anim_natives.cpp
  src/LyN/k3d/visual/natives.cpp
  src/LyN/k3d/lightmap.cpp
  src/LyN/k3d/visibility.cpp
  src/LyN/k3d/occluder/hull.cpp
  src/LyN/k3d/occluder/occluder.cpp
  src/LyN/k3d/occluder/occluder_narrow.cpp
  src/LyN/k3d/occluder/occluder_select.cpp
  src/LyN/k3d/occluder/occluder_file.cpp
  src/LyN/k3d/occluder/occlusion_view.cpp
  src/LyN/k3d/render_list.cpp
  src/LyN/k3d/object_volume.cpp
  src/LyN/k3d/scene.cpp
  src/LyN/k3d/world_visuals.cpp
  src/LyN/k3d/gpu_sprite/shape_sprite_gen_file.cpp
  src/LyN/k3d/gpu_sprite/shape_sprite_gen.cpp
  src/LyN/k3d/gpu_sprite/shape_sprite_gen_modifier.cpp
  src/LyN/k3d/gpu_sprite/sprite_pack.cpp
  src/LyN/k3d/gpu_sprite/sprite_pack_manager.cpp
  src/LyN/snd/slib/wave.cpp
  src/LyN/snd/slib/set.cpp
  src/LyN/snd/slib/smp.cpp
  src/LyN/snd/slib/random_draws.cpp
  src/LyN/snd/slib/micro_config.cpp
  src/LyN/snd/slib/mic_angle.cpp
  src/LyN/snd/slib/system_micro.cpp
  src/LyN/snd/slib/system_objects.cpp
  src/LyN/snd/slib/system_keyed_probes.cpp
  src/LyN/snd/slib/system_propagation.cpp
  src/LyN/snd/slib/gain_tables.cpp
  src/LyN/snd/slib/smx.cpp
  src/LyN/snd/slib/aux_bus.cpp
  src/LyN/snd/slib/attenuation.cpp
  src/LyN/snd/slib/mix_files.cpp
  src/LyN/snd/slib/mix_param_volume.cpp
  src/LyN/snd/slib/pan.cpp
  src/LyN/snd/slib/category.cpp
  src/LyN/snd/slib/mixer.cpp
  src/LyN/snd/slib/mixer/kernel.cpp
  src/LyN/snd/slib/mixer/voice.cpp
  src/LyN/snd/slib/mixer/stats.cpp
  src/LyN/snd/slib/reverb.cpp
  src/LyN/snd/slib/echo.cpp
  src/LyN/snd/slib/stream.cpp
  src/LyN/snd/slib/propagation.cpp
  src/LyN/snd/propagation_world.cpp
  src/LyN/snd/slib/chain_source.cpp
  src/LyN/snd/slib/play_modes.cpp
  src/LyN/snd/slib/signal_tracks.cpp
  src/LyN/snd/slib/system.cpp
  src/LyN/snd/snk/kit.cpp
  src/LyN/snd/snk/kit_localizer.cpp
  src/LyN/snd/snf/field.cpp
  src/LyN/snd/snf/bind_shape.cpp
  src/LyN/snd/snf/bind_geometry.cpp
  src/LyN/snd/snf/bind_progress.cpp
  src/LyN/snd/snf/bind_perimeter.cpp
  src/LyN/snd/snf/area_ray.cpp
  src/LyN/snd/snf/layer_update.cpp
  src/LyN/snd/snf/global_snf.cpp
  src/LyN/snd/world.cpp
  src/LyN/snd/snk/kit_modifier.cpp
  src/LyN/snd/slib/slib_ai.cpp
  src/LyN/snd/snk/snk_interface.cpp
  src/LyN/snd/snf/snf_interface.cpp
  src/LyN/snd/snl/link.cpp
  src/LyN/snd/snl/modifier.cpp
  src/LyN/snd/snl/snl_interface.cpp
  src/LyN/snd/natives.cpp
  src/LyN/vfx/par.cpp
  src/LyN/vfx/pam.cpp
  src/LyN/vfx/particle_volume.cpp
  src/LyN/vfx/particles.cpp
  src/LyN/vfx/modifier.cpp
  src/LyN/vfx/natives.cpp
  src/LyN/k3d/texture_projector.cpp
  src/LyN/k3d/texture_projector_manager.cpp
  src/LyN/k3d/render_params_manager.cpp
  src/LyN/rdp/modifier.cpp
  src/LyN/fire/matrix.cpp
  src/LyN/fire/scale_rotation.cpp
  src/LyN/fire/swf/records.cpp
  src/LyN/fire/swf/shape.cpp
  src/LyN/fire/swf/morph_shape.cpp
  src/LyN/fire/swf/edit_text.cpp
  src/LyN/fire/swf/place_object.cpp
  src/LyN/fire/movie.cpp
  src/LyN/fire/font.cpp
  src/LyN/fire/manager_file.cpp
  src/LyN/fire/manager.cpp
  src/LyN/fire/localizer.cpp
  src/LyN/fire/dps_registry.cpp
  src/LyN/fire/interface.cpp
  src/LyN/fire/display_list/display_object.cpp
  src/LyN/fire/display_list/movie_clip.cpp
  src/LyN/fire/display_list/text_field.cpp
  src/LyN/fire/tessellator.cpp
  src/LyN/fire/gradient_ramp.cpp
  src/LyN/fire/fscommand2.cpp
  src/LyN/fire/tess/fix16.cpp
  src/LyN/fire/tess/scale.cpp
  src/LyN/fire/tess/edge.cpp
  src/LyN/fire/tess/segments.cpp
  src/LyN/fire/tess/sweep.cpp
  src/LyN/fire/tess/strip.cpp
  src/LyN/fire/tess/mesh.cpp
  src/LyN/fire/tess/trig.cpp
  src/LyN/fire/tess/stroke.cpp
  src/LyN/fire/tess/coverage.cpp
  src/LyN/fire/tess/shape_paths.cpp
  src/LyN/fire/html_text.cpp
  src/LyN/fire/text_break.cpp
  src/LyN/fire/text_lines.cpp
  src/LyN/fire/text_layout.cpp
  src/LyN/fire/draw.cpp
  src/LyN/fire/player.cpp
  src/LyN/fire/movie_element.cpp
  src/LyN/fire/debug_run.cpp
  src/LyN/fire/as/arithmetic.cpp
  src/LyN/fire/as/conversions.cpp
  src/LyN/fire/as/number_string.cpp
  src/LyN/fire/as/x87.cpp
  src/LyN/fire/as/coverage.cpp
  src/LyN/fire/as/gc.cpp
  src/LyN/fire/as/object.cpp
  src/LyN/fire/as/array_object.cpp
  src/LyN/fire/as/function.cpp
  src/LyN/fire/as/scope.cpp
  src/LyN/fire/as/super_object.cpp
  src/LyN/fire/as/operators.cpp
  src/LyN/fire/as/action_names.cpp
  src/LyN/fire/as/activation.cpp
  src/LyN/fire/as/action_queue.cpp
  src/LyN/fire/as/runtime.cpp
  src/LyN/fire/as/stage_object.cpp
  src/LyN/fire/as/display_bounds.cpp
  src/LyN/fire/as/extended_events.cpp
  src/LyN/fire/as/intervals.cpp
  src/LyN/fire/as/tween/tweens.cpp
  src/LyN/fire/as/tween/ease.cpp
  src/LyN/fire/as/timeline_scripts.cpp
  src/LyN/fire/as/builtins/builtins.cpp
  src/LyN/fire/as/builtins/object_class.cpp
  src/LyN/fire/as/builtins/function_class.cpp
  src/LyN/fire/as/builtins/array.cpp
  src/LyN/fire/as/builtins/string_class.cpp
  src/LyN/fire/as/builtins/number_class.cpp
  src/LyN/fire/as/builtins/boolean_class.cpp
  src/LyN/fire/as/builtins/math.cpp
  src/LyN/fire/as/builtins/global_functions.cpp
  src/LyN/fire/as/builtins/as_broadcaster.cpp
  src/LyN/fire/as/builtins/movie_clip.cpp
  src/LyN/fire/as/builtins/text_field.cpp
  src/LyN/fire/as/builtins/text_format.cpp
  src/LyN/fire/as/builtins/error.cpp
  src/LyN/fire/as/builtins/color.cpp
  src/LyN/fire/as/builtins/sound.cpp
  src/LyN/fire/as/builtins/fire_globals.cpp
)
# Includes are module-relative ("mot/body.h"): src for abi/ and gear/, and src/LyN for LyN's modules
# (docs/engine.md, Layout). The host's root (src/Host) isn't among them.
target_include_directories(zd_engine PUBLIC src src/LyN)
target_include_directories(zd_engine PRIVATE ${ZD_FFMPEG_PREFIX}/include)
add_dependencies(zd_engine zd_ffmpeg)
target_link_libraries(zd_engine PUBLIC zd_core)
target_link_libraries(zd_engine PUBLIC zd_ffmpeg_avformat zd_ffmpeg_avcodec zd_ffmpeg_avutil)
# Physics (docs/formats/physics.md) mirrors the exe's SSE single-precision arithmetic operation by
# operation: no fused multiply-adds, so every product and sum rounds on its own as it does there.
set_source_files_properties(src/LyN/mth/trmatrix.cpp src/LyN/mth/wml.cpp src/LyN/cob/gmat.cpp src/LyN/cob/cob.cpp src/LyN/cob/reaper.cpp
                            src/LyN/dyn/dyn.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# So do the animation job (Edge's SSE code), the action tree's timing and the skeleton's matrices
# (docs/formats/animation.md).
set_source_files_properties(src/LyN/edgeanim/animation.cpp src/LyN/edgeanim/blend.cpp src/LyN/act/tree/node_action.cpp src/LyN/act/tree/node_item.cpp
                            src/LyN/act/tree/node_anim.cpp src/LyN/act/tree/node_mix.cpp src/LyN/act/tree/node_blend.cpp src/LyN/act/tree/node.cpp
                            src/LyN/act/tree/tree.cpp src/LyN/act/modifier.cpp src/LyN/act/cur_signals.cpp src/LyN/act/magic_box.cpp src/LyN/ani/modifier.cpp src/LyN/mth/matrix.cpp
                            src/LyN/mth/matrix_interp.cpp src/LyN/mth/vec_angle.cpp src/LyN/skl/modifier.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And MOTION: the engine's layer, the library and the CRT's maths they use (docs/formats/motion.md 11.1).
set_source_files_properties(src/LyN/motion/mtn/motion_body.cpp src/LyN/motion/joint.cpp src/LyN/motion/mtn/mtn_constraint.cpp src/LyN/motion/physics.cpp src/LyN/motion/physics_world.cpp
                            src/LyN/motion/physics_entity.cpp src/LyN/motion/physics_body.cpp src/LyN/motion/zone_repulsive.cpp src/LyN/motion/zone_door.cpp src/LyN/motion/zone_floating.cpp src/LyN/motion/physics_shape.cpp
                            src/LyN/motion/mtn/effector.cpp src/LyN/motion/contact_report.cpp src/LyN/motion/contact_analysis.cpp
                            src/LyN/motion/extraction.cpp src/LyN/mot/body_contacts.cpp src/LyN/mot/body_overlaps.cpp
                            src/LyN/motion/body_box_query.cpp src/LyN/motion/physics_body_ignore.cpp
                            src/LyN/mot/world.cpp src/LyN/mot/entity.cpp src/LyN/mot/body.cpp src/LyN/mot/rigid_body.cpp
                            src/LyN/mot/shapes/shape_sphere.cpp src/LyN/mot/shapes/shape_box.cpp src/LyN/mot/shapes/shape_capsule.cpp
                            src/LyN/mot/shapes/shape_convex.cpp src/LyN/mot/shapes/convex/quickhull.cpp src/LyN/mot/shapes/convex/convex_polytope.cpp src/LyN/mot/shapes/convex/face_planes.cpp src/LyN/mot/shapes/convex/mass_properties.cpp src/LyN/mot/shapes/convex/support_map.cpp
                            src/LyN/mot/shapes/shape_mesh.cpp src/LyN/mot/shapes/mesh_data.cpp src/LyN/mot/shapes/mesh_tree.cpp src/LyN/mot/shapes/mesh_tree_walk.cpp src/LyN/crt/libm.cpp
                            src/LyN/mot/collision/closest_point_triangle.cpp src/LyN/mot/collision/collide_triangle_sphere.cpp
                            src/LyN/mot/collision/collide_triangle_capsule.cpp src/LyN/mot/collision/mesh_patch_filter.cpp
                            src/LyN/mot/collision/collide_mesh_sphere.cpp src/LyN/mot/collision/collide_mesh_capsule.cpp
                            src/LyN/mot/collision/polytope_sat.cpp src/LyN/mot/collision/polytope_contacts.cpp src/LyN/mot/collision/collide_triangle_box.cpp src/LyN/mot/collision/collide_mesh_box.cpp src/LyN/mot/collision/mpr.cpp src/LyN/mot/collision/polygon_clip.cpp src/LyN/mot/collision/collide_box_box.cpp src/LyN/mot/collision/collide_sphere_box.cpp src/LyN/mot/collision/collide_triangle_hull.cpp src/LyN/mot/collision/box_polytope.cpp src/LyN/mot/collision/collide_mesh_hull.cpp src/LyN/mot/collision/collide_box_hull.cpp src/LyN/mot/collision/collide_hull_hull.cpp
                            src/LyN/mot/collision/gjk_box_segment.cpp src/LyN/mot/collision/collide_box_capsule.cpp
                            src/LyN/mot/collision/collide_sphere_sphere.cpp src/LyN/mot/collision/collide_sphere_capsule.cpp src/LyN/mot/collision/collide_capsule_capsule.cpp
                            src/LyN/mot/collision/gjk_simplex.cpp src/LyN/mot/collision/gjk_hull.cpp
                            src/LyN/mot/collision/polytope_segment.cpp src/LyN/mot/collision/collide_sphere_hull.cpp src/LyN/mot/collision/collide_capsule_hull.cpp
                            src/LyN/mot/collision/collision_dispatcher.cpp src/LyN/mot/rotation.cpp src/LyN/mot/collision/manifold.cpp
                            src/LyN/mot/collision/contact_record.cpp src/LyN/mot/collision/broadphase.cpp src/LyN/mot/collision/narrowphase.cpp
                            src/LyN/mot/collision/narrowphase_overlaps.cpp src/LyN/mot/collision/overlap_record.cpp src/LyN/mot/collision/overlap_tests.cpp
                            src/LyN/mot/collision/overlap_mesh_box.cpp src/LyN/mot/collision/overlap_mesh_sphere.cpp src/LyN/mot/collision/overlap_triangle_box.cpp
                            src/LyN/mot/solver/island.cpp src/LyN/mot/solver/island_manager.cpp src/LyN/mot/solver/solver_rows.cpp
                            src/LyN/mot/solver/solver_contacts.cpp src/LyN/mot/solver/solver.cpp src/LyN/crt/qsort.cpp
                            src/LyN/mot/joints/constraint.cpp src/LyN/mot/joints/joint_rows.cpp src/LyN/mot/joints/cone_limit.cpp
                            src/LyN/mot/joints/joint_point_to_point.cpp src/LyN/mot/joints/joint_hinge.cpp src/LyN/mot/joints/joint_spherical.cpp
                            src/LyN/mot/queries/ray_near.cpp src/LyN/mot/queries/ray_sphere.cpp src/LyN/mot/queries/ray_box.cpp
                            src/LyN/mot/queries/ray_capsule.cpp src/LyN/mot/queries/ray_hull.cpp src/LyN/mot/queries/ray_mesh.cpp
                            src/LyN/mot/queries/world_query.cpp src/LyN/mot/queries/world_sweeps.cpp
                            src/LyN/mot/queries/contact_query.cpp src/LyN/mot/queries/contact_shapes.cpp src/LyN/mot/queries/contact_round.cpp src/LyN/mot/queries/contact_polytope.cpp src/LyN/mot/queries/contact_mesh.cpp
                            src/LyN/mot/queries/contact_box.cpp src/LyN/mot/queries/box_descriptor.cpp
                            src/LyN/mot/joints/joint_ccd.cpp src/LyN/mot/ccd/ccd_pass.cpp
  src/LyN/mot/queries/world_overlaps.cpp
                            src/LyN/mot/queries/sweep_shapes.cpp src/LyN/mot/queries/sweep_mesh.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the occluders (0x4A4820, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0xB72F10, the matrix routines 0x478AA0 ...: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/k3d/occluder/hull.cpp src/LyN/k3d/occluder/occluder.cpp src/LyN/k3d/occluder/occluder_narrow.cpp src/LyN/k3d/occluder/occluder_select.cpp src/LyN/k3d/occluder/occluder_file.cpp src/LyN/k3d/occluder/occlusion_view.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the skin palette (0x5199A0, k3d/visual/skin.h), the K3D mesh ray (0x512940, k3d/visual/geometric_ray.h) and the sound fields' bind shapes (snd/snf/bind_shape.h).
set_source_files_properties(src/LyN/k3d/visual/skin.cpp src/LyN/k3d/visual/geometric_ray.cpp src/LyN/snd/snf/bind_shape.cpp src/LyN/snd/snf/bind_geometry.cpp src/LyN/snd/snf/bind_progress.cpp src/LyN/snd/snf/bind_perimeter.cpp src/LyN/snd/snf/area_ray.cpp src/LyN/snd/snk/kit_localizer.cpp src/LyN/zde/zone_point.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And SLib's random draws (0x5CA5E0, 0x5EB6F0, 0x5C9510, 0x5F6C10: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/snd/slib/random_draws.cpp src/LyN/snd/slib/gain_tables.cpp src/LyN/snd/slib/mic_angle.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the event tracks' positions and advance (0x6FF170, 0x791060: scalar SSE; the slaved tracks' step is a difference of two positions).
set_source_files_properties(src/LyN/eve/transport.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the particle systems' volume (0x538730: the emitters' boxes carried by the elements' transforms; scalar SSE, no fused multiply-adds), which its golden compares to the bit.
set_source_files_properties(src/LyN/vfx/particle_volume.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the views' projections (CAM_View3Dto2D 0x48C7A0, CAM_View2Dto3D 0x48C510) and the aim assist's snap vector (0x102B2750 over
# them: the exe's and the DLL's scalar SSE), which tools/aim_snap_golden.py compares to the bit (aim_snap).
set_source_files_properties(src/LyN/cam/view.cpp src/Rabbids/managers/aiming_help/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the GPU sprites' generation and packs (0xC16A30, 0x4EB7E0: the exe's scalar SSE, no fused multiply-adds).
set_source_files_properties(src/LyN/k3d/gpu_sprite/shape_sprite_gen.cpp src/LyN/k3d/gpu_sprite/sprite_pack.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And Pilot's navmesh locate, A* and string pull (pilot/vec4.h: the exe's SSE lanes), docs/formats/nav.md 3.
set_source_files_properties(src/LyN/pilot/nav_mesh.cpp src/LyN/pilot/nav_mesh_locate.cpp src/LyN/pilot/geometry.cpp
                            src/LyN/pilot/nav_mesh_manager.cpp src/LyN/pilot/astar_with_fanning.cpp src/LyN/pilot/pathfinder.cpp src/LyN/pilot/nav_link_builder.cpp
                            src/LyN/pilot/nav_link_id.cpp src/LyN/pilot/edge_link_builder.cpp src/LyN/pilot/edge_link_geometry.cpp src/LyN/pilot/nav_mesh_query.cpp
                            src/LyN/pilot/pathfinder_corners.cpp src/LyN/navigation/path.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# The gamecode (rabbids::, Rabbids.win32.f.dll) as its own shared library, librabbids.dylib in
# ZOMBI.app's Contents/Frameworks (src/Host/app/zombi_app.cmake), which ZOMBI loads at start-up
# (ai/library.h). Its includes reach only src/Abi, src/Gear and
# src/Rabbids (docs/conventions.md, 2); it exports
# rabbids_Library_start and the tools' rabbidsToolsGet.
add_library(rabbids SHARED
  src/Rabbids/library.cpp
  src/Rabbids/vfx/sfx_particule_auto_destroy.cpp
  src/Rabbids/vfx/gfx_light_anim.cpp
  src/Rabbids/vfx/synchronized_blink.cpp
  src/Rabbids/vfx/sfx_material_setup.cpp
  src/Rabbids/vfx/sfx_manager.cpp
  src/Rabbids/puppet/puppet_effects.cpp
  src/Rabbids/puppet/puppet_water.cpp
  src/Rabbids/vfx/character_vfx.cpp
  src/Rabbids/vfx/character_vfx_hits.cpp
  src/Rabbids/vfx/character_vfx_cut.cpp
  src/Rabbids/vfx/gore_log.cpp
  src/Rabbids/tools.cpp
  src/Rabbids/puppet/steering.cpp
  src/Rabbids/player/human_puppet_fps.cpp
  src/Rabbids/player/human_puppet_fps_effects.cpp
  src/Rabbids/player/human_puppet_fps_idle_variations.cpp
  src/Rabbids/player/human_puppet_fps_hand_ik.cpp
  src/Rabbids/player/human_puppet_third/human_puppet_third.cpp
  src/Rabbids/player/human_puppet_third/human_puppet_third_effects.cpp
  src/Rabbids/player/human_puppet_third/human_puppet_third_generic_actions.cpp
  src/Rabbids/player/human_puppet_third/human_puppet_third_ik.cpp
  src/Rabbids/puppet/puppet_actions.cpp
  src/Rabbids/player/playable_actor/playable_actor_shakes.cpp
  src/Rabbids/player/playable_actor/playable_actor.cpp
  src/Rabbids/player/playable_actor/playable_actor_flash_light.cpp
  src/Rabbids/player/playable_actor/playable_actor_blood.cpp
  src/Rabbids/camera/cam_base_camera.cpp
  src/Rabbids/camera/cam_cinematic_camera.cpp
  src/Rabbids/camera/cam_playable_actor_camera.cpp
  src/Rabbids/camera/cam_playable_actor_camera_modes.cpp
  src/Rabbids/camera/cam_playable_actor_camera_third.cpp
  src/Rabbids/camera/cam_playable_actor_camera_collision.cpp
  src/Rabbids/camera/cam_playable_actor_camera_custom.cpp
  src/Rabbids/camera/cam_mode_params.cpp
  src/Rabbids/player/player_manager.cpp
  src/Rabbids/player/player_manager_pad.cpp
  src/Rabbids/player/player_drc_level.cpp
  src/Rabbids/player/player_items_seen.cpp
  src/Rabbids/player/player_manager_item_discovery.cpp
  src/Rabbids/player/player_cameras.cpp
  src/Rabbids/player/pad_rumble.cpp
  src/Rabbids/player/player_manager_keys.cpp
  src/Rabbids/player/player_manager_touch.cpp
  src/Rabbids/player/player_manager_minimap.cpp
  src/Rabbids/managers/characters_cycling_manager.cpp
  src/Rabbids/sound/sound_bank_object.cpp
  src/Rabbids/sound/sound_kit_player.cpp
  src/Rabbids/sound/sound_action.cpp
  src/Rabbids/managers/gmat_manager.cpp
  src/Rabbids/player/human_puppet_fps_footsteps.cpp
  src/Rabbids/puppet/puppet_signals.cpp
  src/Rabbids/puppet/puppet_ragdoll.cpp
  src/Rabbids/player/playable_actor/playable_actor_landing.cpp
  src/Rabbids/player/playable_actor/playable_actor_breath.cpp
  src/Rabbids/player/playable_actor/playable_actor_explore.cpp
  src/Rabbids/player/playable_actor/playable_actor_behaviours.cpp
  src/Rabbids/player/playable_actor/playable_actor_weapon.cpp
  src/Rabbids/player/playable_actor/playable_actor_reload.cpp
  src/Rabbids/player/player_controller.cpp
  src/Rabbids/player/player_controller_look.cpp
  src/Rabbids/state_machine.cpp
  src/Rabbids/behaviours/behaviour_manager.cpp
  src/Rabbids/behaviours/behaviour_table.cpp
  src/Rabbids/behaviours/player/behaviour_arms.cpp
  src/Rabbids/behaviours/player/behaviour_arms_aim.cpp
  src/Rabbids/behaviours/player/behaviour_forced_move.cpp
  src/Rabbids/behaviours/player/behaviour_walk.cpp
  src/Rabbids/behaviours/player/behaviour_stand_still.cpp
  src/Rabbids/behaviours/player/behaviour_uturn.cpp
  src/Rabbids/behaviours/player/behaviour_run.cpp
  src/Rabbids/behaviours/player/behaviour_stamina_refill.cpp
  src/Rabbids/behaviours/player/behaviour_after_raise.cpp
  src/Rabbids/behaviours/player/behaviour_backpack.cpp
  src/Rabbids/behaviours/player/behaviour_fatal_fall.cpp
  src/Rabbids/behaviours/player/behaviour_deep_water.cpp
  src/Rabbids/behaviours/player/behaviour_scanner.cpp
  src/Rabbids/behaviours/player/behaviour_mounted_weapon.cpp
  src/Rabbids/behaviours/player/behaviour_interaction.cpp
  src/Rabbids/behaviours/player/behaviour_crouch_in.cpp
  src/Rabbids/behaviours/player/behaviour_crouched.cpp
  src/Rabbids/behaviours/player/behaviour_obstacle.cpp
  src/Rabbids/entity/entity_command.cpp
  src/Rabbids/puppet/generic_action_map.cpp
  src/Rabbids/player/human_puppet_fps_generic_actions.cpp
  src/Rabbids/player/human_puppet_fps_crouch.cpp
  src/Rabbids/player/human_puppet_fps_recoil.cpp
  src/Rabbids/player/human_puppet_fps_arms.cpp
  src/Rabbids/player/playable_actor/playable_actor_interaction.cpp
  src/Rabbids/managers/ai_director.cpp
  src/Rabbids/managers/ai_manager.cpp
  src/Rabbids/managers/weather_manager.cpp
  src/Rabbids/managers/outgame_manager.cpp
  src/Rabbids/flow/basic_global.cpp
  src/Rabbids/flow/main_menu/main_menu_launcher.cpp
  src/Rabbids/flow/cheat_modes.cpp
  src/Rabbids/flow/cheat_gate.cpp
  src/Rabbids/flow/game_flow_debug_pause.cpp
  src/Rabbids/flow/developer_menus/debug_text.cpp
  src/Rabbids/flow/developer_menus/debug_input.cpp
  src/Rabbids/flow/developer_menus/developer_menus.cpp
  src/Rabbids/flow/developer_menus/debug_menu.cpp
  src/Rabbids/flow/developer_menus/cheat_menu.cpp
  src/Rabbids/gpe/interactive_objects_manager.cpp
  src/Rabbids/gpe/interactive_objects.cpp
  src/Rabbids/gpe/mover/ai_mover.cpp
  src/Rabbids/sondra/sondra.cpp
  src/Rabbids/sondra/sondra_aim.cpp
  src/Rabbids/gpe/interactive_template.cpp
  src/Rabbids/gpe/crouch_area.cpp
  src/Rabbids/gpe/check_point.cpp
  src/Rabbids/gpe/obstacle_low.cpp
  src/Rabbids/gpe/slide_area.cpp
  src/Rabbids/behaviours/player/behaviour_slide.cpp
  src/Rabbids/gpe/interactive_callback.cpp
  src/Rabbids/gpe/ladder.cpp
  src/Rabbids/behaviours/player/behaviour_ladder.cpp
  src/Rabbids/behaviours/player/behaviour_commode.cpp
  src/Rabbids/behaviours/player/behaviour_sleep.cpp
  src/Rabbids/string_struct.cpp
  src/Rabbids/hud/hud.cpp
  src/Rabbids/hud/hud_recap.cpp
  src/Rabbids/hud/hud_reset.cpp
  src/Rabbids/hud/hud_cctv_log.cpp
  src/Rabbids/hud/hud_gamertag.cpp
  src/Rabbids/hud/hud_loot_log.cpp
  src/Rabbids/hud/hud_bag_item.cpp
  src/Rabbids/hud/hud_drc.cpp
  src/Rabbids/hud/hud_drc_scanner.cpp
  src/Rabbids/hud/hud_drc_minimap.cpp
  src/Rabbids/hud/hud_element.cpp
  src/Rabbids/hud/hud_crosshair.cpp
  src/Rabbids/hud/hud_hit_screen.cpp
  src/Rabbids/hud/string_format.cpp
  src/Rabbids/player/playable_actor/playable_actor_hud.cpp
  src/Rabbids/player/playable_actor/playable_actor_reset.cpp
  src/Rabbids/weapons/weapon_entity_crosshair.cpp
  src/Rabbids/weapons/weapon_stats.cpp
  src/Rabbids/weapons/weapon_perk_for_upgrade.cpp
  src/Rabbids/weapons/weapon_entity_perks.cpp
  src/Rabbids/managers/game_manager.cpp
  src/Rabbids/managers/game_manager_scanner.cpp
  src/Rabbids/managers/game_manager_prohibited_zones.cpp
  src/Rabbids/gpe/prohibited_player_zombie.cpp
  src/Rabbids/managers/game_manager_markers.cpp
  src/Rabbids/managers/drc_manager_jamming.cpp
  src/Rabbids/managers/drc_manager_macro_map.cpp
  src/Rabbids/managers/game_manager_shortcuts.cpp
  src/Rabbids/managers/game_manager_weapons.cpp
  src/Rabbids/flow/universe.cpp
  src/Rabbids/flow/game_flow.cpp
  src/Rabbids/flow/game_flow_front.cpp
  src/Rabbids/flow/main_menu/main_menu.cpp
  src/Rabbids/flow/main_menu/main_menu_loading.cpp
  src/Rabbids/flow/main_menu/main_menu_options.cpp
  src/Rabbids/flow/main_menu/main_menu_slots.cpp
  src/Rabbids/flow/main_menu/menu_input.cpp
  src/Rabbids/flow/main_menu/menu_list.cpp
  src/Rabbids/flow/game_flow_players.cpp
  src/Rabbids/flow/game_flow_session.cpp
  src/Rabbids/flow/game_flow_death.cpp
    src/Rabbids/flow/game_flow_credits.cpp
    src/Rabbids/flow/game_flow_ending.cpp
  src/Rabbids/flow/game_flow_rebirth_rules.cpp
  src/Rabbids/flow/game_flow_level.cpp
  src/Rabbids/flow/flow_log.cpp
  src/Rabbids/flow/loading_manager.cpp
  src/Rabbids/flow/save_manager/save_manager.cpp
  src/Rabbids/flow/save_manager/save_manager_options.cpp
  src/Rabbids/flow/save_manager/save_manager_player.cpp
  src/Rabbids/flow/save_manager/save_manager_world.cpp
  src/Rabbids/flow/save_manager/save_manager_records.cpp
  src/Rabbids/flow/save_manager/save_record_nodes.cpp
  src/Rabbids/flow/save_manager/save_manager_operations.cpp
  src/Rabbids/save/record_constructors.cpp
  src/Rabbids/save/record_read.cpp
  src/Rabbids/save/records_options.cpp
  src/Rabbids/save/records_profile.cpp
  src/Rabbids/save/records_world.cpp
  src/Rabbids/flow/player_zombie_spawner.cpp
  src/Rabbids/flow/key_by_mission.cpp
  src/Rabbids/flow/map_overwriter.cpp
  src/Rabbids/flow/loading/synchro_loading.cpp
  src/Rabbids/flow/loading/shortcut_loading.cpp
  src/Rabbids/flow/loading/dyn_loading.cpp
  src/Rabbids/managers/level_manager.cpp
  src/Rabbids/scripts/trigger.cpp
  src/Rabbids/scripts/methods.cpp
  src/Rabbids/scripts/trigger_exec.cpp
  src/Rabbids/scripts/trigger_exec_objects.cpp
  src/Rabbids/scripts/trigger_exec_dialog.cpp
  src/Rabbids/scripts/trigger_exec_events.cpp
  src/Rabbids/scripts/trigger_exec_display_text.cpp
  src/Rabbids/scripts/trigger_exec_rebirth.cpp
  src/Rabbids/scripts/trigger_test.cpp
  src/Rabbids/scripts/trigger_test_dialog.cpp
  src/Rabbids/scripts/trigger_test_sound.cpp
  src/Rabbids/scripts/trigger_test_actors.cpp
  src/Rabbids/scripts/trigger_test_spawners.cpp
  src/Rabbids/scripts/trigger_test_scanner.cpp
  src/Rabbids/scripts/trigger_test_drc.cpp
  src/Rabbids/dialog/dialog.cpp
  src/Rabbids/managers/tutorial_manager.cpp
  src/Rabbids/dialog/dialog_manager.cpp
  src/Rabbids/dialog/dialog_manager_line.cpp
  src/Rabbids/dialog/dialog_manager_subtitles.cpp
  src/Rabbids/hud/hud_subtitle.cpp
  src/Rabbids/scripts/trigger_test_objects.cpp
  src/Rabbids/scripts/sequencer_ld.cpp
  src/Rabbids/gpe/section_ld/section_ld.cpp
  src/Rabbids/gpe/section_ld/section_ld_methods.cpp
  src/Rabbids/gpe/section_ld/section_ld_path.cpp
  src/Rabbids/scripts/activator_event.cpp
  src/Rabbids/player/player_manager_cinematic.cpp
  src/Rabbids/scripts/trigger_exec_missions.cpp
  src/Rabbids/scripts/trigger_exec_inventory.cpp
  src/Rabbids/scripts/trigger_exec_player.cpp
  src/Rabbids/scripts/trigger_exec_zombies.cpp
  src/Rabbids/scripts/trigger_exec_physics.cpp
  src/Rabbids/scripts/trigger_exec_scanner.cpp
  src/Rabbids/scripts/trigger_exec_minimap.cpp
  src/Rabbids/scripts/trigger_exec_shortcuts.cpp
  src/Rabbids/scripts/trigger_exec_score.cpp
  src/Rabbids/scripts/trigger_test_missions.cpp
  src/Rabbids/scripts/trigger_test_inventory.cpp
  src/Rabbids/scripts/trigger_test_door_picking.cpp
  src/Rabbids/scripts/trigger_exec_paf.cpp
  src/Rabbids/missions/mission.cpp
  src/Rabbids/missions/mission_manager.cpp
  src/Rabbids/missions/mission_display.cpp
  src/Rabbids/managers/game_manager_items.cpp
  src/Rabbids/hud/fire_localizer.cpp
  src/Rabbids/hud/fire_manager.cpp
  src/Rabbids/managers/shape_manager.cpp
  src/Rabbids/player/human_puppet_fps_lower_body.cpp
  src/Rabbids/entity/entity.cpp
  src/Rabbids/entity/actor.cpp
  src/Rabbids/entity/actor_damage.cpp
  src/Rabbids/entity/actor_ground_material.cpp
  src/Rabbids/entity/actor_fall.cpp
  src/Rabbids/entity/actor_burn.cpp
  src/Rabbids/entity/actor_corpse.cpp
  src/Rabbids/paf.cpp
  src/Rabbids/mat_anim_group.cpp
  src/Rabbids/managers/shape_manager_channels.cpp
  src/Rabbids/behaviours/behaviour_action.cpp
  src/Rabbids/behaviours/behaviour_hit.cpp
  src/Rabbids/behaviours/behaviour_hit_surface.cpp
  src/Rabbids/behaviours/behaviour_hit_landing.cpp
  src/Rabbids/behaviours/bunny/behaviour_fall.cpp
  src/Rabbids/behaviours/bunny/behaviour_hit_reaction.cpp
  src/Rabbids/behaviours/bunny/behaviour_hit_reaction_ragdoll.cpp
  src/Rabbids/bunny/hit_action_map.cpp
  src/Rabbids/behaviours/bunny/behaviour_finish_him_freeze.cpp
  src/Rabbids/behaviours/player/behaviour_finish_him.cpp
  src/Rabbids/bunny/bunny_controller_finish_him.cpp
  src/Rabbids/bunny/bunny_actor_finish_him.cpp
  src/Rabbids/bunny/bunny_actor_loot.cpp
  src/Rabbids/bunny/bunny_actor_push.cpp
  src/Rabbids/bunny/bunny_actor_specials.cpp
  src/Rabbids/behaviours/player/behaviour_player_hit.cpp
  src/Rabbids/behaviours/player/behaviour_player_hit_explosion.cpp
  src/Rabbids/behaviours/behaviour_death.cpp
  src/Rabbids/behaviours/bunny/behaviour_prepare_attack.cpp
  src/Rabbids/behaviours/bunny/behaviour_punch.cpp
  src/Rabbids/behaviours/bunny/behaviour_wait_upright.cpp
  src/Rabbids/behaviours/bunny/behaviour_grab.cpp
  src/Rabbids/behaviours/bunny/behaviour_environment_grab.cpp
  src/Rabbids/behaviours/behaviour_paired_action.cpp
  src/Rabbids/behaviours/bunny/behaviour_paired_bunny.cpp
  src/Rabbids/behaviours/player/behaviour_paired_player.cpp
  src/Rabbids/behaviours/player/behaviour_player_action.cpp
  src/Rabbids/player/playable_actor/playable_actor_attacked.cpp
  src/Rabbids/player/playable_actor/playable_actor_health.cpp
  src/Rabbids/player/playable_actor/playable_actor_burn.cpp
  src/Rabbids/bunny/bunny_actor_damage.cpp
  src/Rabbids/bunny/bunny_actor_burn.cpp
  src/Rabbids/weapons/attack_type.cpp
  src/Rabbids/weapons/weapon_entity.cpp
  src/Rabbids/weapons/weapon_entity_trap.cpp
  src/Rabbids/weapons/weapon_entity_disposable.cpp
  src/Rabbids/weapons/weapon_entity_hand_to_hand.cpp
  src/Rabbids/weapons/weapon_entity_hand_to_hand_sweeps.cpp
  src/Rabbids/weapons/weapon_entity_press_hits.cpp
  src/Rabbids/weapons/weapon_entity_reload.cpp
  src/Rabbids/weapons/weapon_entity_puppets.cpp
  src/Rabbids/weapons/weapon_entity_special_reload.cpp
  src/Rabbids/projectiles/projectile_base.cpp
  src/Rabbids/projectiles/projectile_ray.cpp
  src/Rabbids/projectiles/projectile_arrow.cpp
  src/Rabbids/projectiles/effect_base.cpp
  src/Rabbids/projectiles/effect_bullet_impact.cpp
  src/Rabbids/weapons/weapon_puppet.cpp
  src/Rabbids/weapons/weapon_puppet_idle.cpp
  src/Rabbids/weapons/weapon_puppet_cartridges.cpp
  src/Rabbids/behaviours/player/behaviour_aim.cpp
  src/Rabbids/behaviours/player/behaviour_shoot.cpp
  src/Rabbids/behaviours/player/behaviour_shoot_release.cpp
  src/Rabbids/behaviours/player/behaviour_melee_attack.cpp
  src/Rabbids/behaviours/player/behaviour_push.cpp
  src/Rabbids/behaviours/player/behaviour_refire.cpp
  src/Rabbids/behaviours/player/behaviour_reload.cpp
  src/Rabbids/player/player_controller_weapon.cpp
  src/Rabbids/entity/actor_detector.cpp
  src/Rabbids/puppet/puppet.cpp
  src/Rabbids/puppet/human_puppet.cpp
  src/Rabbids/local_time.cpp
  src/Rabbids/managers/enum_object_manager.cpp
  src/Rabbids/managers/enum_list_enum_manager.cpp
  src/Rabbids/managers/enum_mta_manager.cpp
  src/Rabbids/managers/enum_color_manager.cpp
  src/Rabbids/managers/enum_skin_set_manager.cpp
  src/Rabbids/managers/enum_textile_set_manager.cpp
  src/Rabbids/managers/material_association_manager.cpp
  src/Rabbids/gpe/door.cpp
  src/Rabbids/gpe/crossable_gen.cpp
  src/Rabbids/gpe/crossable_gen_methods.cpp
  src/Rabbids/gpe/door_states.cpp
  src/Rabbids/gpe/door_methods.cpp
  src/Rabbids/gpe/door_locks.cpp
  src/Rabbids/gpe/door_zombies.cpp
  src/Rabbids/gpe/door_blocker.cpp
  src/Rabbids/sound/sound_manager.cpp
  src/Rabbids/sound/snd_distance_player.cpp
  src/Rabbids/sound/sound_area_for_manager.cpp
  src/Rabbids/music/MusicManager.cpp
  src/Rabbids/music/MusicPlayer.cpp
  src/Rabbids/managers/entity_manager.cpp
  src/Rabbids/managers/enemy_manager.cpp
  src/Rabbids/managers/enemy_manager_methods.cpp
  src/Rabbids/bunny/zombi_tunning.cpp
  src/Rabbids/bunny/ai_spawner_template.cpp
  src/Rabbids/bunny/bunny_actor_player_zombie.cpp
  src/Rabbids/bunny/bunny_actor_virucide.cpp
  src/Rabbids/bunny/ai_spawner_template_methods.cpp
  src/Rabbids/bunny/horde/ai_horde.cpp
  src/Rabbids/bunny/horde/ai_horde_methods.cpp
  src/Rabbids/bunny/horde/wave.cpp
  src/Rabbids/bunny/horde/enemy_in_wave.cpp
  src/Rabbids/bunny/horde/enemy_in_wave_spawn.cpp
  src/Rabbids/bunny/horde/enemy_in_wave_filter.cpp
  src/Rabbids/bunny/bunny_actor.cpp
  src/Rabbids/bunny/bunny_actor_links.cpp
  src/Rabbids/bunny/base_enemy_puppet.cpp
  src/Rabbids/bunny/base_enemy_puppet_look_at.cpp
  src/Rabbids/bunny/bunny_puppet.cpp
  src/Rabbids/bunny/bunny_puppet_anti_penetration.cpp
  src/Rabbids/bunny/bunny_puppet_generic_actions.cpp
  src/Rabbids/bunny/bunny_puppet_helmet.cpp
  src/Rabbids/bunny/bunny_puppet_super.cpp
  src/Rabbids/bunny/bunny_puppet_jammer.cpp
  src/Rabbids/bunny/bunny_puppet_stuck.cpp
  src/Rabbids/bunny/bunny_puppet_effects.cpp
  src/Rabbids/bunny/bunny_actor_spitter.cpp
  src/Rabbids/bunny/bunny_actor_explosive.cpp
  src/Rabbids/bunny/bunny_actor_gamer_tag.cpp
  src/Rabbids/bunny/bunny_actor_jammer.cpp
  src/Rabbids/bunny/bunny_actor_screamer.cpp
  src/Rabbids/bunny/bunny_actor_stuck.cpp
  src/Rabbids/bunny/bunny_controller_spit.cpp
  src/Rabbids/bunny/bunny_controller_teleport.cpp
  src/Rabbids/bunny/bunny_controller_scream.cpp
  src/Rabbids/bunny/bunny_controller_stuck.cpp
  src/Rabbids/behaviours/bunny/behaviour_spit.cpp
  src/Rabbids/behaviours/bunny/behaviour_teleport.cpp
  src/Rabbids/behaviours/bunny/behaviour_scream.cpp
  src/Rabbids/behaviours/bunny/behaviour_hit_explosion.cpp
  src/Rabbids/behaviours/bunny/behaviour_burn.cpp
  src/Rabbids/behaviours/behaviour_decay.cpp
  src/Rabbids/bunny/bunny_actor_decay.cpp
  src/Rabbids/bunny/bunny_actor_difficulty.cpp
  src/Rabbids/bunny/bunny_actor_sound.cpp
  src/Rabbids/vfx/character_vfx_decay.cpp
  src/Rabbids/projectiles/projectile_throwing.cpp
  src/Rabbids/projectiles/projectile_sent_from_hand.cpp
  src/Rabbids/projectiles/effect_zone.cpp
  src/Rabbids/projectiles/effect_explosion.cpp
  src/Rabbids/projectiles/effect_explosion_molotov.cpp
  src/Rabbids/vfx/character_vfx_specials.cpp
  src/Rabbids/vfx/character_vfx_burning.cpp
  src/Rabbids/vfx/character_vfx_jammer.cpp
  src/Rabbids/vfx/character_vfx_screamer.cpp
  src/Rabbids/player/playable_actor/playable_actor_spit_screen.cpp
  src/Rabbids/player/playable_actor/playable_actor_water_screen.cpp
  src/Rabbids/player/playable_actor/playable_actor_hit_indicators.cpp
  src/Rabbids/bunny/compass_rose.cpp
  src/Rabbids/bunny/obstacle_avoidance.cpp
  src/Rabbids/puppet/soft_col.cpp
  src/Rabbids/behaviours/bunny/bunny_behaviour_table.cpp
  src/Rabbids/bunny/bunny_controller.cpp
  src/Rabbids/bunny/bunny_controller_states.cpp
  src/Rabbids/behaviours/bunny/behaviour_play_action.cpp
  src/Rabbids/behaviours/bunny/behaviour_generic_action.cpp
  src/Rabbids/behaviours/bunny/behaviour_delayed_action.cpp
  src/Rabbids/behaviours/bunny/behaviour_path_move.cpp
  src/Rabbids/behaviours/bunny/behaviour_path_move_links.cpp
  src/Rabbids/behaviours/bunny/behaviour_chase.cpp
  src/Rabbids/behaviours/bunny/behaviour_move_and_play.cpp
  src/Rabbids/behaviours/bunny/behaviour_scripted_move.cpp
  src/Rabbids/entity/actor_detector_perception.cpp
  src/Rabbids/managers/interest_manager.cpp
  src/Rabbids/managers/aiming_help/aiming_help_manager.cpp
  src/Rabbids/managers/aiming_help/aiming_helper.cpp
  src/Rabbids/managers/aiming_help/aiming_helper_sight.cpp
  src/Rabbids/managers/aiming_help/aiming_helper_snap.cpp
  src/Rabbids/managers/interest_point.cpp
  src/Rabbids/managers/items_drop_manager.cpp
  src/Rabbids/managers/ressources_manager.cpp
  src/Rabbids/managers/achievement_manager/achievement_manager.cpp
  src/Rabbids/managers/score_manager.cpp
  src/Rabbids/player/playable_actor/playable_actor_stimuli.cpp
  src/Rabbids/inventory/inventory.cpp
  src/Rabbids/drc/drc_application.cpp
  src/Rabbids/drc/drc_application_icons.cpp
  src/Rabbids/drc/app_inventory.cpp
  src/Rabbids/drc/app_inventory_add.cpp
  src/Rabbids/drc/app_inventory_load.cpp
  src/Rabbids/drc/app_inventory_loot.cpp
  src/Rabbids/drc/app_inventory_methods.cpp
  src/Rabbids/drc/app_inventory_naked.cpp
  src/Rabbids/drc/app_inventory_screen.cpp
  src/Rabbids/drc/app_inventory_icons.cpp
  src/Rabbids/drc/app_inventory_keys.cpp
  src/Rabbids/drc/app_inventory_drag.cpp
  src/Rabbids/drc/app_inventory_use.cpp
  src/Rabbids/drc/app_inventory_throwables.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon_animation.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon_camera.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon_control.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon_effects.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon_fire.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon_hud.cpp
  src/Rabbids/drc/mounted_weapon/app_mounted_weapon_look.cpp
  src/Rabbids/drc/app_aim.cpp
  src/Rabbids/drc/app_aim_scanner.cpp
  src/Rabbids/drc/app_aim_scanner_hud.cpp
  src/Rabbids/drc/app_aim_scan.cpp
  src/Rabbids/drc/app_aim_scan_target.cpp
  src/Rabbids/drc/app_aim_view.cpp
  src/Rabbids/drc/app_inventory_remove.cpp
  src/Rabbids/drc/app_slider.cpp
  src/Rabbids/drc/door_picking/app_door_picking.cpp
  src/Rabbids/drc/door_picking/app_door_picking_input.cpp
  src/Rabbids/drc/digicode/app_digicode.cpp
  src/Rabbids/drc/digicode/app_digicode_input.cpp
  src/Rabbids/drc/app_mashing.cpp
  src/Rabbids/drc/cctv/app_cctv.cpp
  src/Rabbids/drc/app_quest_items.cpp
  src/Rabbids/drc/app_character_id.cpp
  src/Rabbids/drc/app_weapon_level.cpp
  src/Rabbids/drc/workbench/app_workbench.cpp
  src/Rabbids/drc/workbench/app_workbench_perks.cpp
  src/Rabbids/drc/workbench/app_workbench_carousel.cpp
  src/Rabbids/drc/app_quest_items_screen.cpp
  src/Rabbids/drc/mission_recap/mission_recap.cpp
  src/Rabbids/drc/mission_recap/mission_recap_list.cpp
  src/Rabbids/drc/mission_recap/mission_recap_update.cpp
  src/Rabbids/drc/notebook/app_notebook.cpp
  src/Rabbids/drc/notebook/app_notebook_screen.cpp
  src/Rabbids/drc/notebook/app_notebook_update.cpp
  src/Rabbids/drc/game_manual/app_game_manual.cpp
  src/Rabbids/drc/game_manual/app_game_manual_screen.cpp
  src/Rabbids/drc/game_manual/app_game_manual_update.cpp
  src/Rabbids/drc/macro_map/app_macro_map.cpp
  src/Rabbids/drc/macro_map/app_macro_map_life.cpp
  src/Rabbids/drc/macro_map/app_macro_map_screen.cpp
  src/Rabbids/drc/macro_map/app_macro_map_input.cpp
  src/Rabbids/drc/macro_map/app_macro_map_save.cpp
  src/Rabbids/drc/minimap/minimap.cpp
  src/Rabbids/drc/minimap/minimap_camera.cpp
  src/Rabbids/drc/minimap/minimap_dangers.cpp
  src/Rabbids/drc/minimap/minimap_doors.cpp
  src/Rabbids/drc/minimap/minimap_exits.cpp
  src/Rabbids/drc/minimap/minimap_floors.cpp
  src/Rabbids/drc/minimap/minimap_icons.cpp
  src/Rabbids/drc/minimap/minimap_markers.cpp
  src/Rabbids/drc/minimap/minimap_sonar.cpp
  src/Rabbids/drc/minimap/minimap_trust.cpp
  src/Rabbids/drc/macro_map/app_macro_map_methods.cpp
  src/Rabbids/managers/drc_manager.cpp
  src/Rabbids/managers/drc_manager_methods.cpp
  src/Rabbids/managers/drc_manager_touch.cpp
  src/Rabbids/managers/drc_manager_carousel.cpp
  src/Rabbids/managers/drc_manager_scanner.cpp
  src/Rabbids/gpe/cctv_office.cpp
  src/Rabbids/gpe/scanner/scanner_pickable.cpp
  src/Rabbids/gpe/scanner/scanner_pickable_type.cpp
  src/Rabbids/gpe/scanner/scanner_pickable_result.cpp
  src/Rabbids/gpe/scanner/scanner_pickable_mark.cpp
  src/Rabbids/gpe/scanner/scanner_pickable_marker.cpp
  src/Rabbids/gpe/scanner/minimap_objective.cpp
  src/Rabbids/gpe/minimap/nav_geometry_ghost.cpp
  src/Rabbids/gpe/minimap/minimap_sector.cpp
  src/Rabbids/gpe/minimap/minimap_danger.cpp
  src/Rabbids/gpe/c4_wall/c4_wall.cpp
  src/Rabbids/gpe/torch_light.cpp
  src/Rabbids/gpe/raven/gpe_raven.cpp
  src/Rabbids/gpe/raven/gpe_raven_damage.cpp
  src/Rabbids/gpe/raven/gpe_raven_fall.cpp
  src/Rabbids/gpe/raven/gpe_raven_pickup.cpp
  src/Rabbids/gpe/mounted_weapon/mounted_weapon_target.cpp
  src/Rabbids/gpe/mounted_weapon/mounted_weapon.cpp
  src/Rabbids/gpe/mounted_weapon/mounted_weapon_heat.cpp
  src/Rabbids/gpe/minimap/minimap_area_text.cpp
  src/Rabbids/gpe/minimap/sonar_actor.cpp
  src/Rabbids/gpe/minimap/sonar_actor_mdl.cpp
  src/Rabbids/managers/viewport_manager.cpp
  src/Rabbids/managers/viewport_manager_layout.cpp
  src/Rabbids/managers/viewport_manager_display.cpp
  src/Rabbids/gpe/pickable_object.cpp
  src/Rabbids/gpe/trap.cpp
  src/Rabbids/gpe/zone_paf/zone_paf.cpp
  src/Rabbids/gpe/ai_paffable.cpp
  src/Rabbids/gpe/radar_jammer.cpp
  src/Rabbids/gpe/destructible.cpp
  src/Rabbids/gpe/mine_trap.cpp
  src/Rabbids/gpe/interactive_bed.cpp
  src/Rabbids/gpe/workbench.cpp
  src/Rabbids/gpe/loot/ai_interactive_object_callback.cpp
  src/Rabbids/gpe/loot/ai_interactive_object_callback_parts.cpp
  src/Rabbids/gpe/loot/ai_interactive_object_callback_use.cpp
  src/Rabbids/gpe/loot/loot_trace.cpp
  src/Rabbids/managers/drc_manager_loot_trace.cpp
  src/Rabbids/gpe/ressource_spawner.cpp
  src/Rabbids/gpe/hub_cctv.cpp
  src/Rabbids/player/playable_actor/playable_actor_inventory.cpp
  src/Rabbids/player/playable_actor/playable_actor_drop.cpp
  src/Rabbids/player/playable_actor/playable_actor_puppets.cpp
  src/Rabbids/behaviours/player/behaviour_weapon_switch.cpp
  src/Rabbids/behaviours/player/behaviour_weapon_current.cpp
  src/Rabbids/behaviours/player/behaviour_weapon_clear.cpp
)
target_include_directories(rabbids PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(rabbids PRIVATE zd_reflx zd_core)
# Only the two exports are visible: the base code linked in stays the library's own.
set_target_properties(rabbids zd_reflx zd_core PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
# The torch's placement, the ground ray and the footsteps, landing, first move and breath follow the DLL's SSE
# arithmetic (Rabbids/matrix.h): no fused multiply-adds
set_source_files_properties(src/Rabbids/player/playable_actor/playable_actor_flash_light.cpp src/Rabbids/puppet/puppet_actions.cpp
                            src/Rabbids/player/playable_actor/playable_actor_blood.cpp
                            src/Rabbids/managers/gmat_manager.cpp src/Rabbids/player/human_puppet_fps_footsteps.cpp
                            src/Rabbids/player/playable_actor/playable_actor_landing.cpp src/Rabbids/behaviours/player/behaviour_walk.cpp
                            src/Rabbids/player/playable_actor/playable_actor_hit_indicators.cpp src/Rabbids/player/playable_actor/playable_actor_shakes.cpp
                            src/Rabbids/player/human_puppet_fps_idle_variations.cpp
                            src/Rabbids/player/playable_actor/playable_actor_breath.cpp src/Rabbids/player/playable_actor/playable_actor_interaction.cpp
                            src/Rabbids/player/playable_actor/playable_actor_explore.cpp src/Rabbids/entity/entity_command.cpp
                            src/Rabbids/behaviours/player/behaviour_crouch_in.cpp src/Rabbids/behaviours/player/behaviour_obstacle.cpp
                            src/Rabbids/behaviours/player/behaviour_stand_still.cpp src/Rabbids/behaviours/player/behaviour_uturn.cpp
                            src/Rabbids/player/human_puppet_fps_crouch.cpp
                            src/Rabbids/player/human_puppet_fps_recoil.cpp src/Rabbids/player/human_puppet_fps_arms.cpp
                            src/Rabbids/gpe/interactive_objects_manager.cpp src/Rabbids/gpe/interactive_template.cpp
                            src/Rabbids/gpe/crouch_area.cpp src/Rabbids/gpe/obstacle_low.cpp
                            src/Rabbids/gpe/slide_area.cpp src/Rabbids/behaviours/player/behaviour_slide.cpp
                            src/Rabbids/gpe/interactive_callback.cpp src/Rabbids/gpe/ladder.cpp src/Rabbids/behaviours/player/behaviour_ladder.cpp
                            src/Rabbids/gpe/door.cpp src/Rabbids/gpe/door_states.cpp src/Rabbids/entity/entity.cpp src/Rabbids/gpe/crossable_gen.cpp
                            src/Rabbids/gpe/door_zombies.cpp src/Rabbids/behaviours/bunny/behaviour_path_move_links.cpp
                            src/Rabbids/gpe/door_blocker.cpp src/Rabbids/behaviours/player/behaviour_commode.cpp
                            src/Rabbids/managers/enum_object_manager.cpp src/Rabbids/managers/enum_list_enum_manager.cpp
                            src/Rabbids/managers/shape_manager.cpp src/Rabbids/bunny/ai_spawner_template.cpp src/Rabbids/bunny/horde/enemy_in_wave_spawn.cpp
                            src/Rabbids/bunny/bunny_actor.cpp src/Rabbids/bunny/base_enemy_puppet.cpp src/Rabbids/bunny/base_enemy_puppet_look_at.cpp src/Rabbids/bunny/bunny_puppet.cpp
                            src/Rabbids/bunny/compass_rose.cpp src/Rabbids/bunny/obstacle_avoidance.cpp src/Rabbids/puppet/soft_col.cpp
                            src/Rabbids/managers/enemy_manager.cpp src/Rabbids/entity/actor.cpp src/Rabbids/entity/actor_detector.cpp
                            src/Rabbids/bunny/bunny_controller.cpp src/Rabbids/bunny/bunny_controller_states.cpp
                            src/Rabbids/behaviours/bunny/behaviour_path_move.cpp src/Rabbids/behaviours/bunny/behaviour_chase.cpp
                            src/Rabbids/behaviours/bunny/behaviour_move_and_play.cpp src/Rabbids/behaviours/bunny/behaviour_scripted_move.cpp
                            src/Rabbids/behaviours/bunny/behaviour_generic_action.cpp src/Rabbids/entity/actor_detector_perception.cpp
                            src/Rabbids/managers/interest_manager.cpp src/Rabbids/managers/items_drop_manager.cpp
                            src/Rabbids/managers/ressources_manager.cpp src/Rabbids/gpe/ressource_spawner.cpp
                            src/Rabbids/player/playable_actor/playable_actor_stimuli.cpp
                            src/Rabbids/behaviours/bunny/behaviour_prepare_attack.cpp src/Rabbids/behaviours/bunny/behaviour_punch.cpp
                            src/Rabbids/behaviours/bunny/behaviour_grab.cpp src/Rabbids/behaviours/behaviour_paired_action.cpp
                            src/Rabbids/behaviours/bunny/behaviour_paired_bunny.cpp src/Rabbids/behaviours/player/behaviour_paired_player.cpp
                            src/Rabbids/camera/cam_base_camera.cpp src/Rabbids/camera/cam_playable_actor_camera.cpp
                            src/Rabbids/camera/cam_playable_actor_camera_modes.cpp src/Rabbids/managers/viewport_manager.cpp
                            src/Rabbids/camera/cam_playable_actor_camera_third.cpp src/Rabbids/camera/cam_playable_actor_camera_collision.cpp
                            src/Rabbids/camera/cam_playable_actor_camera_custom.cpp
                            src/Rabbids/puppet/human_puppet.cpp
                            src/Rabbids/puppet/puppet_effects.cpp src/Rabbids/puppet/puppet_water.cpp src/Rabbids/vfx/sfx_particule_auto_destroy.cpp
                            src/Rabbids/vfx/sfx_manager.cpp src/Rabbids/sound/sound_manager.cpp
                            src/Rabbids/vfx/character_vfx.cpp src/Rabbids/vfx/character_vfx_hits.cpp src/Rabbids/vfx/character_vfx_cut.cpp
                            src/Rabbids/weapons/weapon_puppet_cartridges.cpp
                            src/Rabbids/player/human_puppet_third/human_puppet_third_ik.cpp
                            src/Rabbids/sondra/sondra_aim.cpp
                            src/Rabbids/player/player_controller_look.cpp
                            src/Rabbids/managers/aiming_help/aiming_help_manager.cpp src/Rabbids/managers/aiming_help/aiming_helper.cpp
                            src/Rabbids/managers/aiming_help/aiming_helper_sight.cpp src/Rabbids/managers/aiming_help/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# What ZOMBI's window and its headless mode share to run the player: the gamecode library loaded
# and driven through the engine, and the scripted input.
add_library(zd_play STATIC src/Host/tools/aim_snap_check.cpp src/Host/tools/kit_triggers.cpp src/Host/tools/player_session.cpp src/Host/tools/player_session_level.cpp src/Host/tools/input_script.cpp src/Host/tools/motion_listing.cpp src/Host/tools/navigation_listing.cpp)
target_link_libraries(zd_play PUBLIC zd_engine PRIVATE zd_reflx)
add_dependencies(zd_play rabbids)

# The dev-only command-line tools for checking the engine against the Python tools: built next to
# the build directory's ffmpeg/lib, never part of ZOMBI.app.
add_executable(zd_dump src/Host/tools/dump.cpp src/Host/tools/edge_weights_check.cpp src/Host/tools/world_natives_check.cpp src/Host/tools/item_spans_check.cpp src/Host/tools/save_stream_check.cpp src/Host/tools/particle_follow_check.cpp
  src/Host/tools/str_timed_check.cpp src/Host/tools/render_sort_check.cpp src/Host/tools/occluder_check.cpp src/Host/tools/particle_volume_check.cpp src/Host/tools/view_pointer_check.cpp)
target_link_libraries(zd_dump PRIVATE zd_engine zd_reflx)
add_executable(zd_scene src/Host/tools/scene.cpp)
target_link_libraries(zd_scene PRIVATE zd_engine)
add_executable(zd_sound src/Host/tools/sound.cpp src/Host/tools/sound_mixer_check.cpp src/Host/tools/sound_voices_check.cpp)
target_link_libraries(zd_sound PRIVATE zd_engine)
add_executable(zd_physics src/Host/tools/physics.cpp src/Host/tools/motion_census.cpp src/Host/tools/cob_census.cpp src/Host/tools/gmat_census.cpp src/Host/tools/motion_listing.cpp src/Host/tools/motion_drop.cpp src/Host/tools/motion_chain.cpp src/Host/tools/motion_overlap.cpp src/Host/tools/motion_pairs.cpp src/Host/tools/motion_tribox.cpp src/Host/tools/motion_mesh.cpp src/Host/tools/motion_ignore.cpp src/Host/tools/motion_ignore_census.cpp src/Host/tools/geo_ray_check.cpp src/Host/tools/motion_ccd.cpp src/Host/tools/reaper_check.cpp)
target_link_libraries(zd_physics PRIVATE zd_engine)
add_executable(zd_fire src/Host/tools/fire.cpp src/Host/tools/fire_tess.cpp src/Host/tools/fire_ramp.cpp src/Host/tools/fire_number.cpp src/Host/tools/fire_matrix.cpp)
target_link_libraries(zd_fire PRIVATE zd_engine)
add_executable(zd_nav src/Host/tools/nav.cpp src/Host/tools/nav_nmob_check.cpp src/Host/tools/nav_edge_check.cpp)
target_link_libraries(zd_nav PRIVATE zd_engine)
add_executable(zd_scr src/Host/tools/scr.cpp)
target_link_libraries(zd_scr PRIVATE zd_engine)
add_executable(zd_bink src/Host/tools/bink.cpp)
target_link_libraries(zd_bink PRIVATE zd_engine)

# Metal renderer and macOS platform layer. The renderer's files share Renderer::Impl through
# render/metal/renderer_impl.h (docs/engine.md, Renderer).
set(ZD_RENDER_SOURCES
  src/Host/render/metal/renderer.mm
  src/Host/render/metal/device.mm
  src/Host/render/metal/resources.mm
  src/Host/render/metal/resource_sweep.mm
  src/Host/render/metal/video.mm
  src/Host/render/metal/scene.mm
  src/Host/render/metal/lights.mm
  src/Host/render/metal/visual_items.mm
  src/Host/render/metal/shadows.mm
  src/Host/render/metal/sun.mm
  src/Host/render/metal/gbuffer.mm
  src/Host/render/metal/forward.mm
  src/Host/render/metal/projector_material.mm
  src/Host/render/metal/particles.mm
  src/Host/render/metal/trails.mm
  src/Host/render/metal/gpu_sprites.mm
  src/Host/render/metal/texture_projection.mm
  src/Host/render/metal/effects.mm
  src/Host/render/metal/ldr_bloom.mm
  src/Host/render/metal/post_process_mask.mm
  src/Host/render/metal/ambient_occlusion.mm
  src/Host/render/metal/postprocess.mm
  src/Host/render/metal/view_settings.mm
  src/Host/render/metal/debug.mm
  src/Host/render/debug_collision.cpp
  src/Host/render/metal/gpu_profiler.mm
  src/Host/render/metal/bench_support.mm
  src/Host/render/metal/frame_pool.mm
  src/Host/render/metal/fire.mm
  src/Host/render/metal/encoder_state.mm
  src/Host/render/metal/frame_buffers.mm
  src/Host/render/metal/str.mm
)
add_library(zd_render STATIC ${ZD_RENDER_SOURCES})
target_link_libraries(zd_render PUBLIC zd_engine "-framework Metal" "-framework CoreGraphics" "-framework ImageIO"
                      "-framework Foundation")
# The platform: SDL3's window, input, frame loop and gamepads (fetched at a pinned release,
# src/Host/platform/sdl3.cmake), and the CoreAudio output.
include(src/Host/platform/sdl3.cmake)
add_library(zd_platform STATIC src/Host/platform/sdl/app.mm src/Host/platform/sdl/keyboard.cpp
            src/Host/platform/sdl/gamepad.cpp src/Host/platform/sdl/folder_dialog.mm src/Host/platform/macos/audio.cpp)
target_link_libraries(zd_platform PUBLIC zd_engine PRIVATE SDL3::SDL3-static "-framework Metal" "-framework QuartzCore"
                      "-framework CoreGraphics" "-framework AudioToolbox" "-framework CoreAudio")
set_source_files_properties(${ZD_RENDER_SOURCES} src/Host/platform/sdl/app.mm src/Host/platform/sdl/folder_dialog.mm
                            PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# The game: ZOMBI.app, its window and its headless mode (src/Host/app/zombi_app.cmake). It loads
# the shader libraries from its Contents/Resources/shaders.
include(src/Host/app/zombi_app.cmake)
# The host's modules (app/, platform/, render/, tools/) are included from src/Host.
foreach(target zd_play zd_dump zd_scene zd_sound zd_physics zd_fire zd_nav zd_scr zd_bink zd_render zd_platform)
  target_include_directories(${target} PRIVATE src/Host)
endforeach()
# The status overlay (ZD_OVERLAY) and the text renderer it and the developer features draw with
# (ours, not the game's; docs/engine.md), built into ZOMBI only.
include(src/Host/overlay/overlay.cmake)
# The retail game's own developer features (ZD_DEBUG): their keys and text in the window.
include(src/Host/debugfeatures/debugfeatures.cmake)
# Shaders: laid out like the game's Shaders/ folders (docs/engine.md, Shaders). Like the game,
# which compiles each .fx on its own, each .metal file becomes its own library,
# shaders/<dir>/<name>.metallib in ZOMBI.app's Contents/Resources, so files can reuse entry-point names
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
  get_filename_component(dir ${ZD_APP_RESOURCES}/shaders/${name} DIRECTORY)
  set(air ${CMAKE_BINARY_DIR}/shaders/air/${name}.air)
  set(lib ${ZD_APP_RESOURCES}/shaders/${name}.metallib)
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
add_dependencies(ZOMBI zd_shaders)
