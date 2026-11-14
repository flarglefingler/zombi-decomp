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
add_library(zd_core STATIC src/core/log.cpp src/core/random.cpp src/core/fatal.cpp src/core/debug_switches.cpp)

# The gamecode's include root: only src/abi, src/core, src/gamecode/reflx and src/gamecode/rabbids,
# so the gamecode and its reflection reader can't include an engine or host module
# (docs/conventions.md, 2). Symlinks into src/, made at configure time.
set(ZD_GAMECODE_INCLUDE ${CMAKE_BINARY_DIR}/gamecode_include)
file(MAKE_DIRECTORY ${ZD_GAMECODE_INCLUDE})
foreach(dir abi core gamecode/reflx gamecode/rabbids)
  get_filename_component(name ${dir} NAME)
  file(CREATE_LINK ${CMAKE_SOURCE_DIR}/src/${dir} ${ZD_GAMECODE_INCLUDE}/${name} SYMBOLIC)
endforeach()
target_include_directories(zd_core PRIVATE ${ZD_GAMECODE_INCLUDE})

# The gamecode's reflection reader (reflx::, docs/formats/reflection.md): linked into the gamecode
# library and the tools, never into the engine.
add_library(zd_reflx STATIC src/gamecode/reflx/reflection.cpp)
target_include_directories(zd_reflx PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(zd_reflx PUBLIC zd_core)

# The codec behind the original Bink call layer, built from a pinned, unmodified release.
include(src/engine/video/bink/ffmpeg.cmake)
# The demuxer and codecs live beside the dev tools in the build directory (ZOMBI.app carries its
# own copies, src/host/app/zombi_app.cmake). Imported dylibs do not supply a build rpath to our
# tool targets on macOS.
if(APPLE)
  set(CMAKE_BUILD_RPATH "@executable_path/ffmpeg/lib")
endif()

# Engine core: data formats and systems, no platform code. Mirrors LyN's modules. The gamecode
# isn't in it: it reaches the engine through the AI function table and the interfaces in src/abi,
# which the engine implements (the natives with their modules, registered in ai/function_table).
add_library(zd_engine STATIC
  src/engine/data/big/lzo.cpp
  src/engine/data/big/archive.cpp
  src/engine/data/big/chunk_cache.cpp
  src/engine/data/big/open_files.cpp
  src/engine/data/res/resource.cpp
  src/engine/data/reflx/node_stream.cpp
  src/engine/data/reflx/identifiable_services.cpp
  src/engine/video/bink/stream.cpp
  src/engine/video/bink/binkw32.cpp
  src/engine/video/bink/player.cpp
  src/engine/base/boot_environment/boot_sequence.cpp
  src/engine/base/boot_environment/implementation.cpp
  src/engine/ai/ai/instance.cpp
  src/engine/ai/ai/reflection_files.cpp
  src/engine/ai/ai/config.cpp
  src/engine/ai/ai/modifier.cpp
  src/engine/ai/ai/class_registrator.cpp
  src/engine/ai/ai/curves.cpp
  src/engine/ai/ai/engine.cpp
  src/engine/ai/ai/function_table.cpp
  src/engine/ai/ai/interface_registry.cpp
  src/engine/ai/ai/library.cpp
  src/engine/ai/ai/universe.cpp
  src/engine/animation/anim/track_list.cpp
  src/engine/animation/edge/skeleton.cpp
  src/engine/animation/edge/animation.cpp
  src/engine/animation/edge/blend.cpp
  src/engine/animation/act/action.cpp
  src/engine/animation/act/kit.cpp
  src/engine/animation/act/tree/node.cpp
  src/engine/animation/act/tree/node_action.cpp
  src/engine/animation/act/tree/node_item.cpp
  src/engine/animation/act/tree/node_anim.cpp
  src/engine/animation/act/tree/node_mix.cpp
  src/engine/animation/act/tree/node_blend.cpp
  src/engine/animation/act/tree/tree.cpp
  src/engine/animation/act/modifier.cpp
  src/engine/animation/act/signal_sounds.cpp
  src/engine/animation/act/natives.cpp
  src/engine/animation/act/cur_signals.cpp
  src/engine/animation/act/magic_box.cpp
  src/engine/animation/ani/modifier.cpp
  src/engine/animation/eve/track_list.cpp
  src/engine/animation/eve/transport.cpp
  src/engine/animation/eve/event_modifier.cpp
  src/engine/animation/eve/natives.cpp
  src/engine/animation/eve/tracks/track.cpp
  src/engine/animation/eve/tracks/animation.cpp
  src/engine/animation/eve/tracks/action.cpp
  src/engine/animation/eve/tracks/camera_order.cpp
  src/engine/animation/eve/tracks/cina.cpp
  src/engine/animation/eve/tracks/script.cpp
  src/engine/animation/eve/tracks/snapshot.cpp
  src/engine/animation/eve/tracks/sound.cpp
  src/engine/animation/eve/tracks/parameter.cpp
  src/engine/animation/eve/tracks/transform.cpp
  src/engine/animation/eve/tracks/trigger.cpp
  src/engine/animation/eve/tracks/video.cpp
  src/engine/graphics/cam/view.cpp
  src/engine/graphics/cam/natives.cpp
  src/engine/graphics/cam/modifier.cpp
  src/engine/graphics/cam/display_interface.cpp
  src/engine/base/io/input.cpp
  src/engine/base/io/last_device.cpp
  src/engine/base/io/pad.cpp
  src/engine/base/time/time.cpp
  src/engine/base/lyn/user_manager.cpp
  src/engine/base/mth/trmatrix.cpp
  src/engine/base/mth/matrix.cpp
  src/engine/base/mth/matrix_interp.cpp
  src/engine/base/mth/vec_angle.cpp
  src/engine/base/mth/wml.cpp
  src/engine/base/mth/float.cpp
  src/engine/base/mth/float_curve.cpp
  src/engine/base/mth/float_math.cpp
  src/engine/base/mth/random_seed.cpp
  src/engine/base/mth/vec_math.cpp
  src/engine/base/mth/natives.cpp
  src/engine/base/mth/quaternion.cpp
  src/engine/physics/cob/gmat.cpp
  src/engine/physics/cob/cob.cpp
  src/engine/physics/cob/reaper.cpp
  src/engine/physics/cob/modifier.cpp
  src/engine/physics/dyn/dyn.cpp
  src/engine/physics/dyn/modifier.cpp
  src/engine/physics/dyn/natives.cpp
  src/engine/navigation/net/modifier.cpp
  src/engine/navigation/net/natives.cpp
  src/engine/physics/physics/queries.cpp
  src/engine/physics/physics/capsule_cast.cpp
  src/engine/navigation/pilot/nav_mesh.cpp
  src/engine/navigation/pilot/nav_mesh_locate.cpp
  src/engine/navigation/pilot/geometry.cpp
  src/engine/navigation/pilot/nav_mesh_manager.cpp
  src/engine/navigation/pilot/astar_node_hash_map.cpp
  src/engine/navigation/pilot/astar_open_list.cpp
  src/engine/navigation/pilot/astar_with_fanning.cpp
  src/engine/navigation/pilot/pathfinder.cpp
  src/engine/navigation/pilot/pathfinder_corners.cpp
  src/engine/navigation/pilot/global_nav_links_manager.cpp
  src/engine/navigation/pilot/nav_link_builder.cpp
  src/engine/navigation/pilot/nav_link_id.cpp
  src/engine/navigation/pilot/edge_link_builder.cpp
  src/engine/navigation/pilot/edge_link_geometry.cpp
  src/engine/navigation/pilot/nav_mesh_query.cpp
  src/engine/navigation/navigation/implementation.cpp
  src/engine/navigation/navigation/path.cpp
  src/engine/navigation/navigation/editor_implementation.cpp
  src/engine/navigation/nav/nav_file.cpp
  src/engine/navigation/nav/modifier.cpp
  src/engine/navigation/nav/nmob.cpp
  src/engine/navigation/nav/nmob/modifier.cpp
  src/engine/navigation/nav/nmob/delayed_placement.cpp
  src/engine/navigation/pilot/actor_manager.cpp
  src/engine/navigation/pilot/nav_mesh_frame.cpp
  src/engine/physics/motion/mtn/file.cpp
  src/engine/physics/motion/collision_group.cpp
  src/engine/physics/motion/mtn/modifier.cpp
  src/engine/physics/motion/geometry.cpp
  src/engine/physics/motion/hit_surface.cpp
  src/engine/physics/motion/game_materials.cpp
  src/engine/physics/motion/mtn/motion_body.cpp
  src/engine/physics/motion/joint.cpp
  src/engine/physics/motion/mtn/mtn_constraint.cpp
  src/engine/physics/motion/physics.cpp
  src/engine/physics/motion/physics_world.cpp
  src/engine/physics/motion/physics_entity.cpp
  src/engine/physics/motion/physics_body.cpp
  src/engine/physics/motion/physics_body_ignore.cpp
  src/engine/physics/motion/body_box_query.cpp
  src/engine/physics/motion/zone_repulsive.cpp
  src/engine/physics/motion/zone_door.cpp
  src/engine/physics/motion/zone_floating.cpp
  src/engine/physics/motion/sound_play.cpp
  src/engine/physics/motion/physics_shape.cpp
  src/engine/physics/motion/mtn/effector.cpp
  src/engine/physics/motion/contact_report.cpp
  src/engine/physics/motion/contact_analysis.cpp
  src/engine/physics/motion/extraction.cpp
  src/engine/physics/mot/world.cpp
  src/engine/physics/mot/entity.cpp
  src/engine/physics/mot/body.cpp
  src/engine/physics/mot/rigid_body.cpp
  src/engine/physics/mot/shapes/shape_sphere.cpp
  src/engine/physics/mot/shapes/shape_box.cpp
  src/engine/physics/mot/shapes/shape_capsule.cpp
  src/engine/physics/mot/shapes/shape_convex.cpp
  src/engine/physics/mot/shapes/convex/quickhull.cpp
  src/engine/physics/mot/shapes/convex/convex_polytope.cpp
  src/engine/physics/mot/shapes/convex/face_planes.cpp
  src/engine/physics/mot/shapes/convex/mass_properties.cpp
  src/engine/physics/mot/shapes/convex/support_map.cpp
  src/engine/physics/mot/shapes/shape_mesh.cpp
  src/engine/physics/mot/shapes/mesh_data.cpp
  src/engine/physics/mot/shapes/mesh_tree.cpp
  src/engine/physics/mot/shapes/mesh_tree_walk.cpp
  src/engine/physics/mot/collision/closest_point_triangle.cpp
  src/engine/physics/mot/collision/collide_triangle_sphere.cpp
  src/engine/physics/mot/collision/collide_triangle_capsule.cpp
  src/engine/physics/mot/collision/mesh_patch_filter.cpp
  src/engine/physics/mot/collision/collide_mesh_sphere.cpp
  src/engine/physics/mot/collision/collide_mesh_capsule.cpp
  src/engine/physics/mot/collision/collide_mesh_box.cpp
  src/engine/physics/mot/collision/mpr.cpp
  src/engine/physics/mot/collision/polygon_clip.cpp
  src/engine/physics/mot/collision/collide_box_box.cpp
  src/engine/physics/mot/collision/collide_sphere_box.cpp
  src/engine/physics/mot/collision/collide_sphere_sphere.cpp
  src/engine/physics/mot/collision/collide_sphere_capsule.cpp
  src/engine/physics/mot/collision/collide_capsule_capsule.cpp
  src/engine/physics/mot/collision/collide_triangle_hull.cpp
  src/engine/physics/mot/collision/collide_mesh_hull.cpp
  src/engine/physics/mot/collision/collide_box_hull.cpp
  src/engine/physics/mot/collision/collide_hull_hull.cpp
  src/engine/physics/mot/collision/box_polytope.cpp
  src/engine/physics/mot/collision/polytope_sat.cpp
  src/engine/physics/mot/collision/polytope_contacts.cpp
  src/engine/physics/mot/collision/collide_triangle_box.cpp
  src/engine/physics/mot/collision/gjk_simplex.cpp
  src/engine/physics/mot/collision/gjk_box_segment.cpp
  src/engine/physics/mot/collision/gjk_hull.cpp
  src/engine/physics/mot/collision/collide_box_capsule.cpp
  src/engine/physics/mot/collision/polytope_segment.cpp
  src/engine/physics/mot/collision/collide_sphere_hull.cpp
  src/engine/physics/mot/collision/collide_capsule_hull.cpp
  src/engine/physics/mot/collision/collision_dispatcher.cpp
  src/engine/physics/mot/rotation.cpp
  src/engine/physics/mot/collision/manifold.cpp
  src/engine/physics/mot/collision/contact_record.cpp
  src/engine/physics/mot/collision/broadphase.cpp
  src/engine/physics/mot/collision/narrowphase.cpp
  src/engine/physics/mot/collision/narrowphase_overlaps.cpp
  src/engine/physics/mot/collision/overlap_record.cpp
  src/engine/physics/mot/collision/overlap_tests.cpp
  src/engine/physics/mot/collision/overlap_mesh_box.cpp
  src/engine/physics/mot/collision/overlap_mesh_sphere.cpp
  src/engine/physics/mot/collision/overlap_triangle_box.cpp
  src/engine/physics/mot/solver/island.cpp
  src/engine/physics/mot/solver/island_manager.cpp
  src/engine/physics/mot/solver/solver_rows.cpp
  src/engine/physics/mot/solver/solver_contacts.cpp
  src/engine/physics/mot/solver/solver.cpp
  src/engine/physics/mot/joints/constraint.cpp
  src/engine/physics/mot/joints/joint_rows.cpp
  src/engine/physics/mot/body_contacts.cpp
  src/engine/physics/mot/body_overlaps.cpp
  src/engine/physics/mot/joints/cone_limit.cpp
  src/engine/physics/mot/joints/joint_point_to_point.cpp
  src/engine/physics/mot/joints/joint_hinge.cpp
  src/engine/physics/mot/joints/joint_spherical.cpp
  src/engine/physics/mot/queries/ray_near.cpp
  src/engine/physics/mot/queries/ray_sphere.cpp
  src/engine/physics/mot/queries/ray_box.cpp
  src/engine/physics/mot/queries/ray_capsule.cpp
  src/engine/physics/mot/queries/ray_hull.cpp
  src/engine/physics/mot/queries/ray_mesh.cpp
  src/engine/physics/mot/queries/world_query.cpp
  src/engine/physics/mot/queries/world_sweeps.cpp
  src/engine/physics/mot/queries/contact_query.cpp
  src/engine/physics/mot/queries/contact_shapes.cpp
  src/engine/physics/mot/queries/contact_round.cpp
  src/engine/physics/mot/queries/contact_polytope.cpp
  src/engine/physics/mot/queries/contact_mesh.cpp
  src/engine/physics/mot/queries/contact_box.cpp
  src/engine/physics/mot/queries/box_descriptor.cpp
  src/engine/physics/mot/joints/joint_ccd.cpp
  src/engine/physics/mot/ccd/ccd_pass.cpp
  src/engine/physics/mot/queries/world_overlaps.cpp
  src/engine/physics/mot/queries/sweep_shapes.cpp
  src/engine/physics/mot/queries/sweep_mesh.cpp
  src/engine/base/crt/libm.cpp
  src/engine/base/crt/qsort.cpp
  src/engine/animation/skl/skeleton.cpp
  src/engine/animation/skl/modifier.cpp
  src/engine/animation/skl/natives.cpp
  src/engine/world/tbl/group.cpp
  src/engine/world/tbl/shape.cpp
  src/engine/world/tbl/modifier.cpp
  src/engine/world/tbl/natives.cpp
  src/engine/world/obj/object.cpp
  src/engine/world/obj/group.cpp
  src/engine/world/obj/group/modifier.cpp
  src/engine/data/txt/modifier.cpp
  src/engine/data/txt/text_file.cpp
  src/engine/data/txt/dialog_sdk.cpp
  src/engine/physics/zde/zone.cpp
  src/engine/physics/zde/zone_point.cpp
  src/engine/physics/zde/modifier.cpp
  src/engine/physics/zde/natives.cpp
  src/engine/physics/zde/world.cpp
  src/engine/world/scr/natives.cpp
  src/engine/world/scr/format.cpp
  src/engine/world/scr/program.cpp
  src/engine/world/scr/evaluator.cpp
  src/engine/world/scr/environment.cpp
  src/engine/world/scr/registry.cpp
  src/engine/world/scr/modifier.cpp
  src/engine/world/scr/rule_states.cpp
  src/engine/world/scr/runtime.cpp
  src/engine/world/scr/world_reinit.cpp
  src/engine/ui/str/font_data.cpp
  src/engine/ui/str/natives.cpp
  src/engine/ui/str/layout.cpp
  src/engine/ui/str/system.cpp
  src/engine/world/obj/modifier.cpp
  src/engine/world/obj/modifier_header.cpp
  src/engine/world/obj/game_object.cpp
  src/engine/world/obj/natives.cpp
  src/engine/world/wor/world.cpp
  src/engine/world/wor/sector.cpp
  src/engine/world/wor/group.cpp
  src/engine/world/wor/objects.cpp
  src/engine/world/wor/objects_check.cpp
  src/engine/world/wor/object_lists.cpp
  src/engine/world/wor/loading.cpp
  src/engine/data/savegame/files.cpp
  src/engine/data/savegame/jobs.cpp
  src/engine/world/wor/natives.cpp
  src/engine/world/wor/world_callbacks.cpp
  src/engine/world/wor/query_filters.cpp
  src/engine/graphics/k3d/texture.cpp
  src/engine/graphics/k3d/material.cpp
  src/engine/graphics/k3d/visual/visual.cpp
  src/engine/graphics/k3d/visual/geometric_ray.cpp
  src/engine/graphics/k3d/curve.cpp
  src/engine/graphics/k3d/natives.cpp
  src/engine/graphics/k3d/display_viewport.cpp
  src/engine/graphics/k3d/lensflare.cpp
  src/engine/graphics/k3d/lensflare_modifier.cpp
  src/engine/graphics/k3d/light.cpp
  src/engine/graphics/k3d/light_modifier.cpp
  src/engine/graphics/k3d/effect_modifier.cpp
  src/engine/graphics/k3d/trail.cpp
  src/engine/graphics/k3d/visual/skin.cpp
  src/engine/graphics/k3d/visual/visual_modifier.cpp
  src/engine/graphics/k3d/visual/visual_modifier_mat_anim.cpp
  src/engine/graphics/k3d/material_anim/material_anim.cpp
  src/engine/graphics/k3d/material_anim/material_anim_layer.cpp
  src/engine/graphics/k3d/material_anim/material_anim_projector.cpp
  src/engine/graphics/k3d/material_anim/material_anim_commands.cpp
  src/engine/graphics/k3d/material_anim/material_anim_natives.cpp
  src/engine/graphics/k3d/visual/natives.cpp
  src/engine/graphics/k3d/lightmap.cpp
  src/engine/graphics/k3d/visibility.cpp
  src/engine/graphics/k3d/occluder/hull.cpp
  src/engine/graphics/k3d/occluder/occluder.cpp
  src/engine/graphics/k3d/occluder/occluder_narrow.cpp
  src/engine/graphics/k3d/occluder/occluder_select.cpp
  src/engine/graphics/k3d/occluder/occluder_file.cpp
  src/engine/graphics/k3d/occluder/occlusion_view.cpp
  src/engine/graphics/k3d/render_list.cpp
  src/engine/graphics/k3d/object_volume.cpp
  src/engine/graphics/k3d/scene.cpp
  src/engine/graphics/k3d/world_visuals.cpp
  src/engine/graphics/k3d/gpu_sprite/shape_sprite_gen_file.cpp
  src/engine/graphics/k3d/gpu_sprite/shape_sprite_gen.cpp
  src/engine/graphics/k3d/gpu_sprite/shape_sprite_gen_modifier.cpp
  src/engine/graphics/k3d/gpu_sprite/sprite_pack.cpp
  src/engine/graphics/k3d/gpu_sprite/sprite_pack_manager.cpp
  src/engine/sound/snd/slib/wave.cpp
  src/engine/sound/snd/slib/set.cpp
  src/engine/sound/snd/slib/smp.cpp
  src/engine/sound/snd/slib/random_draws.cpp
  src/engine/sound/snd/slib/micro_config.cpp
  src/engine/sound/snd/slib/mic_angle.cpp
  src/engine/sound/snd/slib/system_micro.cpp
  src/engine/sound/snd/slib/system_objects.cpp
  src/engine/sound/snd/slib/system_keyed_probes.cpp
  src/engine/sound/snd/slib/system_propagation.cpp
  src/engine/sound/snd/slib/gain_tables.cpp
  src/engine/sound/snd/slib/smx.cpp
  src/engine/sound/snd/slib/aux_bus.cpp
  src/engine/sound/snd/slib/attenuation.cpp
  src/engine/sound/snd/slib/mix_files.cpp
  src/engine/sound/snd/slib/mix_param_volume.cpp
  src/engine/sound/snd/slib/pan.cpp
  src/engine/sound/snd/slib/category.cpp
  src/engine/sound/snd/slib/mixer.cpp
  src/engine/sound/snd/slib/mixer/kernel.cpp
  src/engine/sound/snd/slib/mixer/voice.cpp
  src/engine/sound/snd/slib/mixer/stats.cpp
  src/engine/sound/snd/slib/reverb.cpp
  src/engine/sound/snd/slib/echo.cpp
  src/engine/sound/snd/slib/stream.cpp
  src/engine/sound/snd/slib/propagation.cpp
  src/engine/sound/snd/propagation_world.cpp
  src/engine/sound/snd/slib/chain_source.cpp
  src/engine/sound/snd/slib/play_modes.cpp
  src/engine/sound/snd/slib/signal_tracks.cpp
  src/engine/sound/snd/slib/system.cpp
  src/engine/sound/snd/snk/kit.cpp
  src/engine/sound/snd/snk/kit_localizer.cpp
  src/engine/sound/snd/snf/field.cpp
  src/engine/sound/snd/snf/bind_shape.cpp
  src/engine/sound/snd/snf/bind_geometry.cpp
  src/engine/sound/snd/snf/bind_progress.cpp
  src/engine/sound/snd/snf/bind_perimeter.cpp
  src/engine/sound/snd/snf/area_ray.cpp
  src/engine/sound/snd/snf/layer_update.cpp
  src/engine/sound/snd/snf/global_snf.cpp
  src/engine/sound/snd/world.cpp
  src/engine/sound/snd/snk/kit_modifier.cpp
  src/engine/sound/snd/slib/slib_ai.cpp
  src/engine/sound/snd/snk/snk_interface.cpp
  src/engine/sound/snd/snf/snf_interface.cpp
  src/engine/sound/snd/snl/link.cpp
  src/engine/sound/snd/snl/modifier.cpp
  src/engine/sound/snd/snl/snl_interface.cpp
  src/engine/sound/snd/natives.cpp
  src/engine/graphics/vfx/par.cpp
  src/engine/graphics/vfx/pam.cpp
  src/engine/graphics/vfx/particle_volume.cpp
  src/engine/graphics/vfx/particles.cpp
  src/engine/graphics/vfx/modifier.cpp
  src/engine/graphics/vfx/natives.cpp
  src/engine/graphics/k3d/texture_projector.cpp
  src/engine/graphics/k3d/texture_projector_manager.cpp
  src/engine/graphics/k3d/render_params_manager.cpp
  src/engine/graphics/rdp/modifier.cpp
  src/engine/ui/fire/matrix.cpp
  src/engine/ui/fire/scale_rotation.cpp
  src/engine/ui/fire/swf/records.cpp
  src/engine/ui/fire/swf/shape.cpp
  src/engine/ui/fire/swf/morph_shape.cpp
  src/engine/ui/fire/swf/edit_text.cpp
  src/engine/ui/fire/swf/place_object.cpp
  src/engine/ui/fire/movie.cpp
  src/engine/ui/fire/font.cpp
  src/engine/ui/fire/manager_file.cpp
  src/engine/ui/fire/manager.cpp
  src/engine/ui/fire/localizer.cpp
  src/engine/ui/fire/dps_registry.cpp
  src/engine/ui/fire/interface.cpp
  src/engine/ui/fire/display_list/display_object.cpp
  src/engine/ui/fire/display_list/movie_clip.cpp
  src/engine/ui/fire/display_list/text_field.cpp
  src/engine/ui/fire/tessellator.cpp
  src/engine/ui/fire/gradient_ramp.cpp
  src/engine/ui/fire/fscommand2.cpp
  src/engine/ui/fire/tess/fix16.cpp
  src/engine/ui/fire/tess/scale.cpp
  src/engine/ui/fire/tess/edge.cpp
  src/engine/ui/fire/tess/segments.cpp
  src/engine/ui/fire/tess/sweep.cpp
  src/engine/ui/fire/tess/strip.cpp
  src/engine/ui/fire/tess/mesh.cpp
  src/engine/ui/fire/tess/trig.cpp
  src/engine/ui/fire/tess/stroke.cpp
  src/engine/ui/fire/tess/coverage.cpp
  src/engine/ui/fire/tess/shape_paths.cpp
  src/engine/ui/fire/html_text.cpp
  src/engine/ui/fire/text_break.cpp
  src/engine/ui/fire/text_lines.cpp
  src/engine/ui/fire/text_layout.cpp
  src/engine/ui/fire/draw.cpp
  src/engine/ui/fire/player.cpp
  src/engine/ui/fire/movie_element.cpp
  src/engine/ui/fire/debug_run.cpp
  src/engine/ui/fire/as/arithmetic.cpp
  src/engine/ui/fire/as/conversions.cpp
  src/engine/ui/fire/as/number_string.cpp
  src/engine/ui/fire/as/x87.cpp
  src/engine/ui/fire/as/coverage.cpp
  src/engine/ui/fire/as/gc.cpp
  src/engine/ui/fire/as/object.cpp
  src/engine/ui/fire/as/array_object.cpp
  src/engine/ui/fire/as/function.cpp
  src/engine/ui/fire/as/scope.cpp
  src/engine/ui/fire/as/super_object.cpp
  src/engine/ui/fire/as/operators.cpp
  src/engine/ui/fire/as/action_names.cpp
  src/engine/ui/fire/as/activation.cpp
  src/engine/ui/fire/as/action_queue.cpp
  src/engine/ui/fire/as/runtime.cpp
  src/engine/ui/fire/as/stage_object.cpp
  src/engine/ui/fire/as/display_bounds.cpp
  src/engine/ui/fire/as/extended_events.cpp
  src/engine/ui/fire/as/intervals.cpp
  src/engine/ui/fire/as/tween/tweens.cpp
  src/engine/ui/fire/as/tween/ease.cpp
  src/engine/ui/fire/as/timeline_scripts.cpp
  src/engine/ui/fire/as/builtins/builtins.cpp
  src/engine/ui/fire/as/builtins/object_class.cpp
  src/engine/ui/fire/as/builtins/function_class.cpp
  src/engine/ui/fire/as/builtins/array.cpp
  src/engine/ui/fire/as/builtins/string_class.cpp
  src/engine/ui/fire/as/builtins/number_class.cpp
  src/engine/ui/fire/as/builtins/boolean_class.cpp
  src/engine/ui/fire/as/builtins/math.cpp
  src/engine/ui/fire/as/builtins/global_functions.cpp
  src/engine/ui/fire/as/builtins/as_broadcaster.cpp
  src/engine/ui/fire/as/builtins/movie_clip.cpp
  src/engine/ui/fire/as/builtins/text_field.cpp
  src/engine/ui/fire/as/builtins/text_format.cpp
  src/engine/ui/fire/as/builtins/error.cpp
  src/engine/ui/fire/as/builtins/color.cpp
  src/engine/ui/fire/as/builtins/sound.cpp
  src/engine/ui/fire/as/builtins/fire_globals.cpp
)
# Includes are module-relative ("mot/body.h"): src for abi/ and core/, and one root per system
# folder of src/engine (docs/engine.md, Layout). The host's root (src/host) isn't among them.
set(ZD_ENGINE_SYSTEMS ai animation base data graphics navigation physics sound ui video world)
target_include_directories(zd_engine PUBLIC src)
target_include_directories(zd_engine PRIVATE ${ZD_FFMPEG_PREFIX}/include)
add_dependencies(zd_engine zd_ffmpeg)
foreach(system ${ZD_ENGINE_SYSTEMS})
  target_include_directories(zd_engine PUBLIC src/engine/${system})
endforeach()
target_link_libraries(zd_engine PUBLIC zd_core)
target_link_libraries(zd_engine PUBLIC zd_ffmpeg_avformat zd_ffmpeg_avcodec zd_ffmpeg_avutil)
# Physics (docs/formats/physics.md) mirrors the exe's SSE single-precision arithmetic operation by
# operation: no fused multiply-adds, so every product and sum rounds on its own as it does there.
set_source_files_properties(src/engine/base/mth/trmatrix.cpp src/engine/base/mth/wml.cpp src/engine/physics/cob/gmat.cpp src/engine/physics/cob/cob.cpp src/engine/physics/cob/reaper.cpp
                            src/engine/physics/dyn/dyn.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# So do the animation job (Edge's SSE code), the action tree's timing and the skeleton's matrices
# (docs/formats/animation.md).
set_source_files_properties(src/engine/animation/edge/animation.cpp src/engine/animation/edge/blend.cpp src/engine/animation/act/tree/node_action.cpp src/engine/animation/act/tree/node_item.cpp
                            src/engine/animation/act/tree/node_anim.cpp src/engine/animation/act/tree/node_mix.cpp src/engine/animation/act/tree/node_blend.cpp src/engine/animation/act/tree/node.cpp
                            src/engine/animation/act/tree/tree.cpp src/engine/animation/act/modifier.cpp src/engine/animation/act/cur_signals.cpp src/engine/animation/act/magic_box.cpp src/engine/animation/ani/modifier.cpp src/engine/base/mth/matrix.cpp
                            src/engine/base/mth/matrix_interp.cpp src/engine/base/mth/vec_angle.cpp src/engine/animation/skl/modifier.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And MOTION: the engine's layer, the library and the CRT's maths they use (docs/formats/motion.md 11.1).
set_source_files_properties(src/engine/physics/motion/mtn/motion_body.cpp src/engine/physics/motion/joint.cpp src/engine/physics/motion/mtn/mtn_constraint.cpp src/engine/physics/motion/physics.cpp src/engine/physics/motion/physics_world.cpp
                            src/engine/physics/motion/physics_entity.cpp src/engine/physics/motion/physics_body.cpp src/engine/physics/motion/zone_repulsive.cpp src/engine/physics/motion/zone_door.cpp src/engine/physics/motion/zone_floating.cpp src/engine/physics/motion/physics_shape.cpp
                            src/engine/physics/motion/mtn/effector.cpp src/engine/physics/motion/contact_report.cpp src/engine/physics/motion/contact_analysis.cpp
                            src/engine/physics/motion/extraction.cpp src/engine/physics/mot/body_contacts.cpp src/engine/physics/mot/body_overlaps.cpp
                            src/engine/physics/motion/body_box_query.cpp src/engine/physics/motion/physics_body_ignore.cpp
                            src/engine/physics/mot/world.cpp src/engine/physics/mot/entity.cpp src/engine/physics/mot/body.cpp src/engine/physics/mot/rigid_body.cpp
                            src/engine/physics/mot/shapes/shape_sphere.cpp src/engine/physics/mot/shapes/shape_box.cpp src/engine/physics/mot/shapes/shape_capsule.cpp
                            src/engine/physics/mot/shapes/shape_convex.cpp src/engine/physics/mot/shapes/convex/quickhull.cpp src/engine/physics/mot/shapes/convex/convex_polytope.cpp src/engine/physics/mot/shapes/convex/face_planes.cpp src/engine/physics/mot/shapes/convex/mass_properties.cpp src/engine/physics/mot/shapes/convex/support_map.cpp
                            src/engine/physics/mot/shapes/shape_mesh.cpp src/engine/physics/mot/shapes/mesh_data.cpp src/engine/physics/mot/shapes/mesh_tree.cpp src/engine/physics/mot/shapes/mesh_tree_walk.cpp src/engine/base/crt/libm.cpp
                            src/engine/physics/mot/collision/closest_point_triangle.cpp src/engine/physics/mot/collision/collide_triangle_sphere.cpp
                            src/engine/physics/mot/collision/collide_triangle_capsule.cpp src/engine/physics/mot/collision/mesh_patch_filter.cpp
                            src/engine/physics/mot/collision/collide_mesh_sphere.cpp src/engine/physics/mot/collision/collide_mesh_capsule.cpp
                            src/engine/physics/mot/collision/polytope_sat.cpp src/engine/physics/mot/collision/polytope_contacts.cpp src/engine/physics/mot/collision/collide_triangle_box.cpp src/engine/physics/mot/collision/collide_mesh_box.cpp src/engine/physics/mot/collision/mpr.cpp src/engine/physics/mot/collision/polygon_clip.cpp src/engine/physics/mot/collision/collide_box_box.cpp src/engine/physics/mot/collision/collide_sphere_box.cpp src/engine/physics/mot/collision/collide_triangle_hull.cpp src/engine/physics/mot/collision/box_polytope.cpp src/engine/physics/mot/collision/collide_mesh_hull.cpp src/engine/physics/mot/collision/collide_box_hull.cpp src/engine/physics/mot/collision/collide_hull_hull.cpp
                            src/engine/physics/mot/collision/gjk_box_segment.cpp src/engine/physics/mot/collision/collide_box_capsule.cpp
                            src/engine/physics/mot/collision/collide_sphere_sphere.cpp src/engine/physics/mot/collision/collide_sphere_capsule.cpp src/engine/physics/mot/collision/collide_capsule_capsule.cpp
                            src/engine/physics/mot/collision/gjk_simplex.cpp src/engine/physics/mot/collision/gjk_hull.cpp
                            src/engine/physics/mot/collision/polytope_segment.cpp src/engine/physics/mot/collision/collide_sphere_hull.cpp src/engine/physics/mot/collision/collide_capsule_hull.cpp
                            src/engine/physics/mot/collision/collision_dispatcher.cpp src/engine/physics/mot/rotation.cpp src/engine/physics/mot/collision/manifold.cpp
                            src/engine/physics/mot/collision/contact_record.cpp src/engine/physics/mot/collision/broadphase.cpp src/engine/physics/mot/collision/narrowphase.cpp
                            src/engine/physics/mot/collision/narrowphase_overlaps.cpp src/engine/physics/mot/collision/overlap_record.cpp src/engine/physics/mot/collision/overlap_tests.cpp
                            src/engine/physics/mot/collision/overlap_mesh_box.cpp src/engine/physics/mot/collision/overlap_mesh_sphere.cpp src/engine/physics/mot/collision/overlap_triangle_box.cpp
                            src/engine/physics/mot/solver/island.cpp src/engine/physics/mot/solver/island_manager.cpp src/engine/physics/mot/solver/solver_rows.cpp
                            src/engine/physics/mot/solver/solver_contacts.cpp src/engine/physics/mot/solver/solver.cpp src/engine/base/crt/qsort.cpp
                            src/engine/physics/mot/joints/constraint.cpp src/engine/physics/mot/joints/joint_rows.cpp src/engine/physics/mot/joints/cone_limit.cpp
                            src/engine/physics/mot/joints/joint_point_to_point.cpp src/engine/physics/mot/joints/joint_hinge.cpp src/engine/physics/mot/joints/joint_spherical.cpp
                            src/engine/physics/mot/queries/ray_near.cpp src/engine/physics/mot/queries/ray_sphere.cpp src/engine/physics/mot/queries/ray_box.cpp
                            src/engine/physics/mot/queries/ray_capsule.cpp src/engine/physics/mot/queries/ray_hull.cpp src/engine/physics/mot/queries/ray_mesh.cpp
                            src/engine/physics/mot/queries/world_query.cpp src/engine/physics/mot/queries/world_sweeps.cpp
                            src/engine/physics/mot/queries/contact_query.cpp src/engine/physics/mot/queries/contact_shapes.cpp src/engine/physics/mot/queries/contact_round.cpp src/engine/physics/mot/queries/contact_polytope.cpp src/engine/physics/mot/queries/contact_mesh.cpp
                            src/engine/physics/mot/queries/contact_box.cpp src/engine/physics/mot/queries/box_descriptor.cpp
                            src/engine/physics/mot/joints/joint_ccd.cpp src/engine/physics/mot/ccd/ccd_pass.cpp
  src/engine/physics/mot/queries/world_overlaps.cpp
                            src/engine/physics/mot/queries/sweep_shapes.cpp src/engine/physics/mot/queries/sweep_mesh.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the occluders (0x4A4820, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0xB72F10, the matrix routines 0x478AA0 ...: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/engine/graphics/k3d/occluder/hull.cpp src/engine/graphics/k3d/occluder/occluder.cpp src/engine/graphics/k3d/occluder/occluder_narrow.cpp src/engine/graphics/k3d/occluder/occluder_select.cpp src/engine/graphics/k3d/occluder/occluder_file.cpp src/engine/graphics/k3d/occluder/occlusion_view.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the skin palette (0x5199A0, k3d/visual/skin.h), the K3D mesh ray (0x512940, k3d/visual/geometric_ray.h) and the sound fields' bind shapes (snd/snf/bind_shape.h).
set_source_files_properties(src/engine/graphics/k3d/visual/skin.cpp src/engine/graphics/k3d/visual/geometric_ray.cpp src/engine/sound/snd/snf/bind_shape.cpp src/engine/sound/snd/snf/bind_geometry.cpp src/engine/sound/snd/snf/bind_progress.cpp src/engine/sound/snd/snf/bind_perimeter.cpp src/engine/sound/snd/snf/area_ray.cpp src/engine/sound/snd/snk/kit_localizer.cpp src/engine/physics/zde/zone_point.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And SLib's random draws (0x5CA5E0, 0x5EB6F0, 0x5C9510, 0x5F6C10: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/engine/sound/snd/slib/random_draws.cpp src/engine/sound/snd/slib/gain_tables.cpp src/engine/sound/snd/slib/mic_angle.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the event tracks' positions and advance (0x6FF170, 0x791060: scalar SSE; the slaved tracks' step is a difference of two positions).
set_source_files_properties(src/engine/animation/eve/transport.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the particle systems' volume (0x538730: the emitters' boxes carried by the elements' transforms; scalar SSE, no fused multiply-adds), which its golden compares to the bit.
set_source_files_properties(src/engine/graphics/vfx/particle_volume.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the views' projections (CAM_View3Dto2D 0x48C7A0, CAM_View2Dto3D 0x48C510) and the aim assist's snap vector (0x102B2750 over
# them: the exe's and the DLL's scalar SSE), which tools/aim_snap_golden.py compares to the bit (aim_snap).
set_source_files_properties(src/engine/graphics/cam/view.cpp src/gamecode/rabbids/managers/aiming_help/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the GPU sprites' generation and packs (0xC16A30, 0x4EB7E0: the exe's scalar SSE, no fused multiply-adds).
set_source_files_properties(src/engine/graphics/k3d/gpu_sprite/shape_sprite_gen.cpp src/engine/graphics/k3d/gpu_sprite/sprite_pack.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And Pilot's navmesh locate, A* and string pull (pilot/vec4.h: the exe's SSE lanes), docs/formats/nav.md 3.
set_source_files_properties(src/engine/navigation/pilot/nav_mesh.cpp src/engine/navigation/pilot/nav_mesh_locate.cpp src/engine/navigation/pilot/geometry.cpp
                            src/engine/navigation/pilot/nav_mesh_manager.cpp src/engine/navigation/pilot/astar_with_fanning.cpp src/engine/navigation/pilot/pathfinder.cpp src/engine/navigation/pilot/nav_link_builder.cpp
                            src/engine/navigation/pilot/nav_link_id.cpp src/engine/navigation/pilot/edge_link_builder.cpp src/engine/navigation/pilot/edge_link_geometry.cpp src/engine/navigation/pilot/nav_mesh_query.cpp
                            src/engine/navigation/pilot/pathfinder_corners.cpp src/engine/navigation/navigation/path.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# The gamecode (rabbids::, Rabbids.win32.f.dll) as its own shared library, librabbids.dylib in
# ZOMBI.app's Contents/Frameworks (src/host/app/zombi_app.cmake), which ZOMBI loads at start-up
# (ai/library.h). Its includes reach only src/abi,
# src/core, src/gamecode/reflx and src/gamecode/rabbids (docs/conventions.md, 2); it exports
# rabbids_Library_start and the tools' zd_rabbids_ToolsGet.
add_library(rabbids SHARED
  src/gamecode/rabbids/library.cpp
  src/gamecode/rabbids/vfx/sfx_particule_auto_destroy.cpp
  src/gamecode/rabbids/vfx/gfx_light_anim.cpp
  src/gamecode/rabbids/vfx/synchronized_blink.cpp
  src/gamecode/rabbids/vfx/sfx_material_setup.cpp
  src/gamecode/rabbids/vfx/sfx_manager.cpp
  src/gamecode/rabbids/puppet/puppet_effects.cpp
  src/gamecode/rabbids/puppet/puppet_water.cpp
  src/gamecode/rabbids/vfx/character_vfx.cpp
  src/gamecode/rabbids/vfx/character_vfx_hits.cpp
  src/gamecode/rabbids/vfx/character_vfx_cut.cpp
  src/gamecode/rabbids/vfx/gore_log.cpp
  src/gamecode/rabbids/tools.cpp
  src/gamecode/rabbids/puppet/steering.cpp
  src/gamecode/rabbids/player/human_puppet_fps.cpp
  src/gamecode/rabbids/player/human_puppet_fps_effects.cpp
  src/gamecode/rabbids/player/human_puppet_fps_idle_variations.cpp
  src/gamecode/rabbids/player/human_puppet_fps_hand_ik.cpp
  src/gamecode/rabbids/player/human_puppet_third/human_puppet_third.cpp
  src/gamecode/rabbids/player/human_puppet_third/human_puppet_third_effects.cpp
  src/gamecode/rabbids/player/human_puppet_third/human_puppet_third_generic_actions.cpp
  src/gamecode/rabbids/player/human_puppet_third/human_puppet_third_ik.cpp
  src/gamecode/rabbids/puppet/puppet_actions.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_shakes.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_flash_light.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_blood.cpp
  src/gamecode/rabbids/camera/cam_base_camera.cpp
  src/gamecode/rabbids/camera/cam_cinematic_camera.cpp
  src/gamecode/rabbids/camera/cam_playable_actor_camera.cpp
  src/gamecode/rabbids/camera/cam_playable_actor_camera_modes.cpp
  src/gamecode/rabbids/camera/cam_playable_actor_camera_third.cpp
  src/gamecode/rabbids/camera/cam_playable_actor_camera_collision.cpp
  src/gamecode/rabbids/camera/cam_playable_actor_camera_custom.cpp
  src/gamecode/rabbids/camera/cam_mode_params.cpp
  src/gamecode/rabbids/player/player_manager.cpp
  src/gamecode/rabbids/player/player_manager_pad.cpp
  src/gamecode/rabbids/player/player_drc_level.cpp
  src/gamecode/rabbids/player/player_items_seen.cpp
  src/gamecode/rabbids/player/player_manager_item_discovery.cpp
  src/gamecode/rabbids/player/player_cameras.cpp
  src/gamecode/rabbids/player/pad_rumble.cpp
  src/gamecode/rabbids/player/player_manager_keys.cpp
  src/gamecode/rabbids/player/player_manager_touch.cpp
  src/gamecode/rabbids/player/player_manager_minimap.cpp
  src/gamecode/rabbids/managers/characters_cycling_manager.cpp
  src/gamecode/rabbids/sound/sound_bank_object.cpp
  src/gamecode/rabbids/sound/sound_kit_player.cpp
  src/gamecode/rabbids/sound/sound_action.cpp
  src/gamecode/rabbids/managers/gmat_manager.cpp
  src/gamecode/rabbids/player/human_puppet_fps_footsteps.cpp
  src/gamecode/rabbids/puppet/puppet_signals.cpp
  src/gamecode/rabbids/puppet/puppet_ragdoll.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_landing.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_breath.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_explore.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_behaviours.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_weapon.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_reload.cpp
  src/gamecode/rabbids/player/player_controller.cpp
  src/gamecode/rabbids/player/player_controller_look.cpp
  src/gamecode/rabbids/state_machine.cpp
  src/gamecode/rabbids/behaviours/behaviour_manager.cpp
  src/gamecode/rabbids/behaviours/behaviour_table.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_arms.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_arms_aim.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_forced_move.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_walk.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_stand_still.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_uturn.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_run.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_stamina_refill.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_after_raise.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_backpack.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_fatal_fall.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_deep_water.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_scanner.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_mounted_weapon.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_interaction.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_crouch_in.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_crouched.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_obstacle.cpp
  src/gamecode/rabbids/entity/entity_command.cpp
  src/gamecode/rabbids/puppet/generic_action_map.cpp
  src/gamecode/rabbids/player/human_puppet_fps_generic_actions.cpp
  src/gamecode/rabbids/player/human_puppet_fps_crouch.cpp
  src/gamecode/rabbids/player/human_puppet_fps_recoil.cpp
  src/gamecode/rabbids/player/human_puppet_fps_arms.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_interaction.cpp
  src/gamecode/rabbids/managers/ai_director.cpp
  src/gamecode/rabbids/managers/ai_manager.cpp
  src/gamecode/rabbids/managers/weather_manager.cpp
  src/gamecode/rabbids/managers/outgame_manager.cpp
  src/gamecode/rabbids/flow/basic_global.cpp
  src/gamecode/rabbids/flow/main_menu/main_menu_launcher.cpp
  src/gamecode/rabbids/flow/cheat_modes.cpp
  src/gamecode/rabbids/flow/cheat_gate.cpp
  src/gamecode/rabbids/flow/game_flow_debug_pause.cpp
  src/gamecode/rabbids/flow/developer_menus/debug_text.cpp
  src/gamecode/rabbids/flow/developer_menus/debug_input.cpp
  src/gamecode/rabbids/flow/developer_menus/developer_menus.cpp
  src/gamecode/rabbids/flow/developer_menus/debug_menu.cpp
  src/gamecode/rabbids/flow/developer_menus/cheat_menu.cpp
  src/gamecode/rabbids/gpe/interactive_objects_manager.cpp
  src/gamecode/rabbids/gpe/interactive_objects.cpp
  src/gamecode/rabbids/gpe/mover/ai_mover.cpp
  src/gamecode/rabbids/sondra/sondra.cpp
  src/gamecode/rabbids/sondra/sondra_aim.cpp
  src/gamecode/rabbids/gpe/interactive_template.cpp
  src/gamecode/rabbids/gpe/crouch_area.cpp
  src/gamecode/rabbids/gpe/check_point.cpp
  src/gamecode/rabbids/gpe/obstacle_low.cpp
  src/gamecode/rabbids/gpe/slide_area.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_slide.cpp
  src/gamecode/rabbids/gpe/interactive_callback.cpp
  src/gamecode/rabbids/gpe/ladder.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_ladder.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_commode.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_sleep.cpp
  src/gamecode/rabbids/string_struct.cpp
  src/gamecode/rabbids/hud/hud.cpp
  src/gamecode/rabbids/hud/hud_recap.cpp
  src/gamecode/rabbids/hud/hud_reset.cpp
  src/gamecode/rabbids/hud/hud_cctv_log.cpp
  src/gamecode/rabbids/hud/hud_gamertag.cpp
  src/gamecode/rabbids/hud/hud_loot_log.cpp
  src/gamecode/rabbids/hud/hud_bag_item.cpp
  src/gamecode/rabbids/hud/hud_drc.cpp
  src/gamecode/rabbids/hud/hud_drc_scanner.cpp
  src/gamecode/rabbids/hud/hud_drc_minimap.cpp
  src/gamecode/rabbids/hud/hud_element.cpp
  src/gamecode/rabbids/hud/hud_crosshair.cpp
  src/gamecode/rabbids/hud/hud_hit_screen.cpp
  src/gamecode/rabbids/hud/string_format.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_hud.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_reset.cpp
  src/gamecode/rabbids/weapons/weapon_entity_crosshair.cpp
  src/gamecode/rabbids/weapons/weapon_stats.cpp
  src/gamecode/rabbids/weapons/weapon_perk_for_upgrade.cpp
  src/gamecode/rabbids/weapons/weapon_entity_perks.cpp
  src/gamecode/rabbids/managers/game_manager.cpp
  src/gamecode/rabbids/managers/game_manager_scanner.cpp
  src/gamecode/rabbids/managers/game_manager_prohibited_zones.cpp
  src/gamecode/rabbids/gpe/prohibited_player_zombie.cpp
  src/gamecode/rabbids/managers/game_manager_markers.cpp
  src/gamecode/rabbids/managers/drc_manager_jamming.cpp
  src/gamecode/rabbids/managers/drc_manager_macro_map.cpp
  src/gamecode/rabbids/managers/game_manager_shortcuts.cpp
  src/gamecode/rabbids/managers/game_manager_weapons.cpp
  src/gamecode/rabbids/flow/universe.cpp
  src/gamecode/rabbids/flow/game_flow.cpp
  src/gamecode/rabbids/flow/game_flow_front.cpp
  src/gamecode/rabbids/flow/main_menu/main_menu.cpp
  src/gamecode/rabbids/flow/main_menu/main_menu_loading.cpp
  src/gamecode/rabbids/flow/main_menu/main_menu_options.cpp
  src/gamecode/rabbids/flow/main_menu/main_menu_slots.cpp
  src/gamecode/rabbids/flow/main_menu/menu_input.cpp
  src/gamecode/rabbids/flow/main_menu/menu_list.cpp
  src/gamecode/rabbids/flow/game_flow_players.cpp
  src/gamecode/rabbids/flow/game_flow_session.cpp
  src/gamecode/rabbids/flow/game_flow_death.cpp
    src/gamecode/rabbids/flow/game_flow_credits.cpp
    src/gamecode/rabbids/flow/game_flow_ending.cpp
  src/gamecode/rabbids/flow/game_flow_rebirth_rules.cpp
  src/gamecode/rabbids/flow/game_flow_level.cpp
  src/gamecode/rabbids/flow/flow_log.cpp
  src/gamecode/rabbids/flow/loading_manager.cpp
  src/gamecode/rabbids/flow/save_manager/save_manager.cpp
  src/gamecode/rabbids/flow/save_manager/save_manager_options.cpp
  src/gamecode/rabbids/flow/save_manager/save_manager_player.cpp
  src/gamecode/rabbids/flow/save_manager/save_manager_world.cpp
  src/gamecode/rabbids/flow/save_manager/save_manager_records.cpp
  src/gamecode/rabbids/flow/save_manager/save_record_nodes.cpp
  src/gamecode/rabbids/flow/save_manager/save_manager_operations.cpp
  src/gamecode/rabbids/save/record_constructors.cpp
  src/gamecode/rabbids/save/record_read.cpp
  src/gamecode/rabbids/save/records_options.cpp
  src/gamecode/rabbids/save/records_profile.cpp
  src/gamecode/rabbids/save/records_world.cpp
  src/gamecode/rabbids/flow/player_zombie_spawner.cpp
  src/gamecode/rabbids/flow/key_by_mission.cpp
  src/gamecode/rabbids/flow/map_overwriter.cpp
  src/gamecode/rabbids/flow/loading/synchro_loading.cpp
  src/gamecode/rabbids/flow/loading/shortcut_loading.cpp
  src/gamecode/rabbids/flow/loading/dyn_loading.cpp
  src/gamecode/rabbids/managers/level_manager.cpp
  src/gamecode/rabbids/scripts/trigger.cpp
  src/gamecode/rabbids/scripts/methods.cpp
  src/gamecode/rabbids/scripts/trigger_exec.cpp
  src/gamecode/rabbids/scripts/trigger_exec_objects.cpp
  src/gamecode/rabbids/scripts/trigger_exec_dialog.cpp
  src/gamecode/rabbids/scripts/trigger_exec_events.cpp
  src/gamecode/rabbids/scripts/trigger_exec_display_text.cpp
  src/gamecode/rabbids/scripts/trigger_exec_rebirth.cpp
  src/gamecode/rabbids/scripts/trigger_test.cpp
  src/gamecode/rabbids/scripts/trigger_test_dialog.cpp
  src/gamecode/rabbids/scripts/trigger_test_sound.cpp
  src/gamecode/rabbids/scripts/trigger_test_actors.cpp
  src/gamecode/rabbids/scripts/trigger_test_spawners.cpp
  src/gamecode/rabbids/scripts/trigger_test_scanner.cpp
  src/gamecode/rabbids/scripts/trigger_test_drc.cpp
  src/gamecode/rabbids/dialog/dialog.cpp
  src/gamecode/rabbids/managers/tutorial_manager.cpp
  src/gamecode/rabbids/dialog/dialog_manager.cpp
  src/gamecode/rabbids/dialog/dialog_manager_line.cpp
  src/gamecode/rabbids/dialog/dialog_manager_subtitles.cpp
  src/gamecode/rabbids/hud/hud_subtitle.cpp
  src/gamecode/rabbids/scripts/trigger_test_objects.cpp
  src/gamecode/rabbids/scripts/sequencer_ld.cpp
  src/gamecode/rabbids/gpe/section_ld/section_ld.cpp
  src/gamecode/rabbids/gpe/section_ld/section_ld_methods.cpp
  src/gamecode/rabbids/gpe/section_ld/section_ld_path.cpp
  src/gamecode/rabbids/scripts/activator_event.cpp
  src/gamecode/rabbids/player/player_manager_cinematic.cpp
  src/gamecode/rabbids/scripts/trigger_exec_missions.cpp
  src/gamecode/rabbids/scripts/trigger_exec_inventory.cpp
  src/gamecode/rabbids/scripts/trigger_exec_player.cpp
  src/gamecode/rabbids/scripts/trigger_exec_zombies.cpp
  src/gamecode/rabbids/scripts/trigger_exec_physics.cpp
  src/gamecode/rabbids/scripts/trigger_exec_scanner.cpp
  src/gamecode/rabbids/scripts/trigger_exec_minimap.cpp
  src/gamecode/rabbids/scripts/trigger_exec_shortcuts.cpp
  src/gamecode/rabbids/scripts/trigger_exec_score.cpp
  src/gamecode/rabbids/scripts/trigger_test_missions.cpp
  src/gamecode/rabbids/scripts/trigger_test_inventory.cpp
  src/gamecode/rabbids/scripts/trigger_test_door_picking.cpp
  src/gamecode/rabbids/scripts/trigger_exec_paf.cpp
  src/gamecode/rabbids/missions/mission.cpp
  src/gamecode/rabbids/missions/mission_manager.cpp
  src/gamecode/rabbids/missions/mission_display.cpp
  src/gamecode/rabbids/managers/game_manager_items.cpp
  src/gamecode/rabbids/hud/fire_localizer.cpp
  src/gamecode/rabbids/hud/fire_manager.cpp
  src/gamecode/rabbids/managers/shape_manager.cpp
  src/gamecode/rabbids/player/human_puppet_fps_lower_body.cpp
  src/gamecode/rabbids/entity/entity.cpp
  src/gamecode/rabbids/entity/actor.cpp
  src/gamecode/rabbids/entity/actor_damage.cpp
  src/gamecode/rabbids/entity/actor_ground_material.cpp
  src/gamecode/rabbids/entity/actor_fall.cpp
  src/gamecode/rabbids/entity/actor_burn.cpp
  src/gamecode/rabbids/entity/actor_corpse.cpp
  src/gamecode/rabbids/paf.cpp
  src/gamecode/rabbids/mat_anim_group.cpp
  src/gamecode/rabbids/managers/shape_manager_channels.cpp
  src/gamecode/rabbids/behaviours/behaviour_action.cpp
  src/gamecode/rabbids/behaviours/behaviour_hit.cpp
  src/gamecode/rabbids/behaviours/behaviour_hit_surface.cpp
  src/gamecode/rabbids/behaviours/behaviour_hit_landing.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_fall.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_hit_reaction.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_hit_reaction_ragdoll.cpp
  src/gamecode/rabbids/bunny/hit_action_map.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_finish_him_freeze.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_finish_him.cpp
  src/gamecode/rabbids/bunny/bunny_controller_finish_him.cpp
  src/gamecode/rabbids/bunny/bunny_actor_finish_him.cpp
  src/gamecode/rabbids/bunny/bunny_actor_loot.cpp
  src/gamecode/rabbids/bunny/bunny_actor_push.cpp
  src/gamecode/rabbids/bunny/bunny_actor_specials.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_player_hit.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_player_hit_explosion.cpp
  src/gamecode/rabbids/behaviours/behaviour_death.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_prepare_attack.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_punch.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_wait_upright.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_grab.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_environment_grab.cpp
  src/gamecode/rabbids/behaviours/behaviour_paired_action.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_paired_bunny.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_paired_player.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_player_action.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_attacked.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_health.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_burn.cpp
  src/gamecode/rabbids/bunny/bunny_actor_damage.cpp
  src/gamecode/rabbids/bunny/bunny_actor_burn.cpp
  src/gamecode/rabbids/weapons/attack_type.cpp
  src/gamecode/rabbids/weapons/weapon_entity.cpp
  src/gamecode/rabbids/weapons/weapon_entity_trap.cpp
  src/gamecode/rabbids/weapons/weapon_entity_disposable.cpp
  src/gamecode/rabbids/weapons/weapon_entity_hand_to_hand.cpp
  src/gamecode/rabbids/weapons/weapon_entity_hand_to_hand_sweeps.cpp
  src/gamecode/rabbids/weapons/weapon_entity_press_hits.cpp
  src/gamecode/rabbids/weapons/weapon_entity_reload.cpp
  src/gamecode/rabbids/weapons/weapon_entity_puppets.cpp
  src/gamecode/rabbids/weapons/weapon_entity_special_reload.cpp
  src/gamecode/rabbids/projectiles/projectile_base.cpp
  src/gamecode/rabbids/projectiles/projectile_ray.cpp
  src/gamecode/rabbids/projectiles/projectile_arrow.cpp
  src/gamecode/rabbids/projectiles/effect_base.cpp
  src/gamecode/rabbids/projectiles/effect_bullet_impact.cpp
  src/gamecode/rabbids/weapons/weapon_puppet.cpp
  src/gamecode/rabbids/weapons/weapon_puppet_idle.cpp
  src/gamecode/rabbids/weapons/weapon_puppet_cartridges.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_aim.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_shoot.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_shoot_release.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_melee_attack.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_push.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_refire.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_reload.cpp
  src/gamecode/rabbids/player/player_controller_weapon.cpp
  src/gamecode/rabbids/entity/actor_detector.cpp
  src/gamecode/rabbids/puppet/puppet.cpp
  src/gamecode/rabbids/puppet/human_puppet.cpp
  src/gamecode/rabbids/local_time.cpp
  src/gamecode/rabbids/managers/enum_object_manager.cpp
  src/gamecode/rabbids/managers/enum_list_enum_manager.cpp
  src/gamecode/rabbids/managers/enum_mta_manager.cpp
  src/gamecode/rabbids/managers/enum_color_manager.cpp
  src/gamecode/rabbids/managers/enum_skin_set_manager.cpp
  src/gamecode/rabbids/managers/enum_textile_set_manager.cpp
  src/gamecode/rabbids/managers/material_association_manager.cpp
  src/gamecode/rabbids/gpe/door.cpp
  src/gamecode/rabbids/gpe/crossable_gen.cpp
  src/gamecode/rabbids/gpe/crossable_gen_methods.cpp
  src/gamecode/rabbids/gpe/door_states.cpp
  src/gamecode/rabbids/gpe/door_methods.cpp
  src/gamecode/rabbids/gpe/door_locks.cpp
  src/gamecode/rabbids/gpe/door_zombies.cpp
  src/gamecode/rabbids/gpe/door_blocker.cpp
  src/gamecode/rabbids/sound/sound_manager.cpp
  src/gamecode/rabbids/sound/snd_distance_player.cpp
  src/gamecode/rabbids/sound/sound_area_for_manager.cpp
  src/gamecode/rabbids/music/music_manager.cpp
  src/gamecode/rabbids/music/music_player.cpp
  src/gamecode/rabbids/managers/entity_manager.cpp
  src/gamecode/rabbids/managers/enemy_manager.cpp
  src/gamecode/rabbids/managers/enemy_manager_methods.cpp
  src/gamecode/rabbids/bunny/zombi_tunning.cpp
  src/gamecode/rabbids/bunny/ai_spawner_template.cpp
  src/gamecode/rabbids/bunny/bunny_actor_player_zombie.cpp
  src/gamecode/rabbids/bunny/bunny_actor_virucide.cpp
  src/gamecode/rabbids/bunny/ai_spawner_template_methods.cpp
  src/gamecode/rabbids/bunny/horde/ai_horde.cpp
  src/gamecode/rabbids/bunny/horde/ai_horde_methods.cpp
  src/gamecode/rabbids/bunny/horde/wave.cpp
  src/gamecode/rabbids/bunny/horde/enemy_in_wave.cpp
  src/gamecode/rabbids/bunny/horde/enemy_in_wave_spawn.cpp
  src/gamecode/rabbids/bunny/horde/enemy_in_wave_filter.cpp
  src/gamecode/rabbids/bunny/bunny_actor.cpp
  src/gamecode/rabbids/bunny/bunny_actor_links.cpp
  src/gamecode/rabbids/bunny/base_enemy_puppet.cpp
  src/gamecode/rabbids/bunny/base_enemy_puppet_look_at.cpp
  src/gamecode/rabbids/bunny/bunny_puppet.cpp
  src/gamecode/rabbids/bunny/bunny_puppet_anti_penetration.cpp
  src/gamecode/rabbids/bunny/bunny_puppet_generic_actions.cpp
  src/gamecode/rabbids/bunny/bunny_puppet_helmet.cpp
  src/gamecode/rabbids/bunny/bunny_puppet_super.cpp
  src/gamecode/rabbids/bunny/bunny_puppet_jammer.cpp
  src/gamecode/rabbids/bunny/bunny_puppet_stuck.cpp
  src/gamecode/rabbids/bunny/bunny_puppet_effects.cpp
  src/gamecode/rabbids/bunny/bunny_actor_spitter.cpp
  src/gamecode/rabbids/bunny/bunny_actor_explosive.cpp
  src/gamecode/rabbids/bunny/bunny_actor_gamer_tag.cpp
  src/gamecode/rabbids/bunny/bunny_actor_jammer.cpp
  src/gamecode/rabbids/bunny/bunny_actor_screamer.cpp
  src/gamecode/rabbids/bunny/bunny_actor_stuck.cpp
  src/gamecode/rabbids/bunny/bunny_controller_spit.cpp
  src/gamecode/rabbids/bunny/bunny_controller_teleport.cpp
  src/gamecode/rabbids/bunny/bunny_controller_scream.cpp
  src/gamecode/rabbids/bunny/bunny_controller_stuck.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_spit.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_teleport.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_scream.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_hit_explosion.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_burn.cpp
  src/gamecode/rabbids/behaviours/behaviour_decay.cpp
  src/gamecode/rabbids/bunny/bunny_actor_decay.cpp
  src/gamecode/rabbids/bunny/bunny_actor_difficulty.cpp
  src/gamecode/rabbids/bunny/bunny_actor_sound.cpp
  src/gamecode/rabbids/vfx/character_vfx_decay.cpp
  src/gamecode/rabbids/projectiles/projectile_throwing.cpp
  src/gamecode/rabbids/projectiles/projectile_sent_from_hand.cpp
  src/gamecode/rabbids/projectiles/effect_zone.cpp
  src/gamecode/rabbids/projectiles/effect_explosion.cpp
  src/gamecode/rabbids/projectiles/effect_explosion_molotov.cpp
  src/gamecode/rabbids/vfx/character_vfx_specials.cpp
  src/gamecode/rabbids/vfx/character_vfx_burning.cpp
  src/gamecode/rabbids/vfx/character_vfx_jammer.cpp
  src/gamecode/rabbids/vfx/character_vfx_screamer.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_spit_screen.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_water_screen.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_hit_indicators.cpp
  src/gamecode/rabbids/bunny/compass_rose.cpp
  src/gamecode/rabbids/bunny/obstacle_avoidance.cpp
  src/gamecode/rabbids/puppet/soft_col.cpp
  src/gamecode/rabbids/behaviours/bunny/bunny_behaviour_table.cpp
  src/gamecode/rabbids/bunny/bunny_controller.cpp
  src/gamecode/rabbids/bunny/bunny_controller_states.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_play_action.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_generic_action.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_delayed_action.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_path_move.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_path_move_links.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_chase.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_move_and_play.cpp
  src/gamecode/rabbids/behaviours/bunny/behaviour_scripted_move.cpp
  src/gamecode/rabbids/entity/actor_detector_perception.cpp
  src/gamecode/rabbids/managers/interest_manager.cpp
  src/gamecode/rabbids/managers/aiming_help/aiming_help_manager.cpp
  src/gamecode/rabbids/managers/aiming_help/aiming_helper.cpp
  src/gamecode/rabbids/managers/aiming_help/aiming_helper_sight.cpp
  src/gamecode/rabbids/managers/aiming_help/aiming_helper_snap.cpp
  src/gamecode/rabbids/managers/interest_point.cpp
  src/gamecode/rabbids/managers/items_drop_manager.cpp
  src/gamecode/rabbids/managers/ressources_manager.cpp
  src/gamecode/rabbids/managers/achievement_manager/achievement_manager.cpp
  src/gamecode/rabbids/managers/score_manager.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_stimuli.cpp
  src/gamecode/rabbids/inventory/inventory.cpp
  src/gamecode/rabbids/drc/drc_application.cpp
  src/gamecode/rabbids/drc/drc_application_icons.cpp
  src/gamecode/rabbids/drc/app_inventory.cpp
  src/gamecode/rabbids/drc/app_inventory_add.cpp
  src/gamecode/rabbids/drc/app_inventory_load.cpp
  src/gamecode/rabbids/drc/app_inventory_loot.cpp
  src/gamecode/rabbids/drc/app_inventory_methods.cpp
  src/gamecode/rabbids/drc/app_inventory_naked.cpp
  src/gamecode/rabbids/drc/app_inventory_screen.cpp
  src/gamecode/rabbids/drc/app_inventory_icons.cpp
  src/gamecode/rabbids/drc/app_inventory_keys.cpp
  src/gamecode/rabbids/drc/app_inventory_drag.cpp
  src/gamecode/rabbids/drc/app_inventory_use.cpp
  src/gamecode/rabbids/drc/app_inventory_throwables.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon_animation.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon_camera.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon_control.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon_effects.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon_fire.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon_hud.cpp
  src/gamecode/rabbids/drc/mounted_weapon/app_mounted_weapon_look.cpp
  src/gamecode/rabbids/drc/app_aim.cpp
  src/gamecode/rabbids/drc/app_aim_scanner.cpp
  src/gamecode/rabbids/drc/app_aim_scanner_hud.cpp
  src/gamecode/rabbids/drc/app_aim_scan.cpp
  src/gamecode/rabbids/drc/app_aim_scan_target.cpp
  src/gamecode/rabbids/drc/app_aim_view.cpp
  src/gamecode/rabbids/drc/app_inventory_remove.cpp
  src/gamecode/rabbids/drc/app_slider.cpp
  src/gamecode/rabbids/drc/door_picking/app_door_picking.cpp
  src/gamecode/rabbids/drc/door_picking/app_door_picking_input.cpp
  src/gamecode/rabbids/drc/digicode/app_digicode.cpp
  src/gamecode/rabbids/drc/digicode/app_digicode_input.cpp
  src/gamecode/rabbids/drc/app_mashing.cpp
  src/gamecode/rabbids/drc/cctv/app_cctv.cpp
  src/gamecode/rabbids/drc/app_quest_items.cpp
  src/gamecode/rabbids/drc/app_character_id.cpp
  src/gamecode/rabbids/drc/app_weapon_level.cpp
  src/gamecode/rabbids/drc/workbench/app_workbench.cpp
  src/gamecode/rabbids/drc/workbench/app_workbench_perks.cpp
  src/gamecode/rabbids/drc/workbench/app_workbench_carousel.cpp
  src/gamecode/rabbids/drc/app_quest_items_screen.cpp
  src/gamecode/rabbids/drc/mission_recap/mission_recap.cpp
  src/gamecode/rabbids/drc/mission_recap/mission_recap_list.cpp
  src/gamecode/rabbids/drc/mission_recap/mission_recap_update.cpp
  src/gamecode/rabbids/drc/notebook/app_notebook.cpp
  src/gamecode/rabbids/drc/notebook/app_notebook_screen.cpp
  src/gamecode/rabbids/drc/notebook/app_notebook_update.cpp
  src/gamecode/rabbids/drc/game_manual/app_game_manual.cpp
  src/gamecode/rabbids/drc/game_manual/app_game_manual_screen.cpp
  src/gamecode/rabbids/drc/game_manual/app_game_manual_update.cpp
  src/gamecode/rabbids/drc/macro_map/app_macro_map.cpp
  src/gamecode/rabbids/drc/macro_map/app_macro_map_life.cpp
  src/gamecode/rabbids/drc/macro_map/app_macro_map_screen.cpp
  src/gamecode/rabbids/drc/macro_map/app_macro_map_input.cpp
  src/gamecode/rabbids/drc/macro_map/app_macro_map_save.cpp
  src/gamecode/rabbids/drc/minimap/minimap.cpp
  src/gamecode/rabbids/drc/minimap/minimap_camera.cpp
  src/gamecode/rabbids/drc/minimap/minimap_dangers.cpp
  src/gamecode/rabbids/drc/minimap/minimap_doors.cpp
  src/gamecode/rabbids/drc/minimap/minimap_exits.cpp
  src/gamecode/rabbids/drc/minimap/minimap_floors.cpp
  src/gamecode/rabbids/drc/minimap/minimap_icons.cpp
  src/gamecode/rabbids/drc/minimap/minimap_markers.cpp
  src/gamecode/rabbids/drc/minimap/minimap_sonar.cpp
  src/gamecode/rabbids/drc/minimap/minimap_trust.cpp
  src/gamecode/rabbids/drc/macro_map/app_macro_map_methods.cpp
  src/gamecode/rabbids/managers/drc_manager.cpp
  src/gamecode/rabbids/managers/drc_manager_methods.cpp
  src/gamecode/rabbids/managers/drc_manager_touch.cpp
  src/gamecode/rabbids/managers/drc_manager_carousel.cpp
  src/gamecode/rabbids/managers/drc_manager_scanner.cpp
  src/gamecode/rabbids/gpe/cctv_office.cpp
  src/gamecode/rabbids/gpe/scanner/scanner_pickable.cpp
  src/gamecode/rabbids/gpe/scanner/scanner_pickable_type.cpp
  src/gamecode/rabbids/gpe/scanner/scanner_pickable_result.cpp
  src/gamecode/rabbids/gpe/scanner/scanner_pickable_mark.cpp
  src/gamecode/rabbids/gpe/scanner/scanner_pickable_marker.cpp
  src/gamecode/rabbids/gpe/scanner/minimap_objective.cpp
  src/gamecode/rabbids/gpe/minimap/nav_geometry_ghost.cpp
  src/gamecode/rabbids/gpe/minimap/minimap_sector.cpp
  src/gamecode/rabbids/gpe/minimap/minimap_danger.cpp
  src/gamecode/rabbids/gpe/c4_wall/c4_wall.cpp
  src/gamecode/rabbids/gpe/torch_light.cpp
  src/gamecode/rabbids/gpe/raven/gpe_raven.cpp
  src/gamecode/rabbids/gpe/raven/gpe_raven_damage.cpp
  src/gamecode/rabbids/gpe/raven/gpe_raven_fall.cpp
  src/gamecode/rabbids/gpe/raven/gpe_raven_pickup.cpp
  src/gamecode/rabbids/gpe/mounted_weapon/mounted_weapon_target.cpp
  src/gamecode/rabbids/gpe/mounted_weapon/mounted_weapon.cpp
  src/gamecode/rabbids/gpe/mounted_weapon/mounted_weapon_heat.cpp
  src/gamecode/rabbids/gpe/minimap/minimap_area_text.cpp
  src/gamecode/rabbids/gpe/minimap/sonar_actor.cpp
  src/gamecode/rabbids/gpe/minimap/sonar_actor_mdl.cpp
  src/gamecode/rabbids/managers/viewport_manager.cpp
  src/gamecode/rabbids/managers/viewport_manager_layout.cpp
  src/gamecode/rabbids/managers/viewport_manager_display.cpp
  src/gamecode/rabbids/gpe/pickable_object.cpp
  src/gamecode/rabbids/gpe/trap.cpp
  src/gamecode/rabbids/gpe/zone_paf/zone_paf.cpp
  src/gamecode/rabbids/gpe/ai_paffable.cpp
  src/gamecode/rabbids/gpe/radar_jammer.cpp
  src/gamecode/rabbids/gpe/destructible.cpp
  src/gamecode/rabbids/gpe/mine_trap.cpp
  src/gamecode/rabbids/gpe/interactive_bed.cpp
  src/gamecode/rabbids/gpe/workbench.cpp
  src/gamecode/rabbids/gpe/loot/ai_interactive_object_callback.cpp
  src/gamecode/rabbids/gpe/loot/ai_interactive_object_callback_parts.cpp
  src/gamecode/rabbids/gpe/loot/ai_interactive_object_callback_use.cpp
  src/gamecode/rabbids/gpe/loot/loot_trace.cpp
  src/gamecode/rabbids/managers/drc_manager_loot_trace.cpp
  src/gamecode/rabbids/gpe/ressource_spawner.cpp
  src/gamecode/rabbids/gpe/hub_cctv.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_inventory.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_drop.cpp
  src/gamecode/rabbids/player/playable_actor/playable_actor_puppets.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_weapon_switch.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_weapon_current.cpp
  src/gamecode/rabbids/behaviours/player/behaviour_weapon_clear.cpp
)
target_include_directories(rabbids PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(rabbids PRIVATE zd_reflx zd_core)
# Only the two exports are visible: the base code linked in stays the library's own.
set_target_properties(rabbids zd_reflx zd_core PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
# The torch's placement, the ground ray and the footsteps, landing, first move and breath follow the DLL's SSE
# arithmetic (rabbids/matrix.h): no fused multiply-adds
set_source_files_properties(src/gamecode/rabbids/player/playable_actor/playable_actor_flash_light.cpp src/gamecode/rabbids/puppet/puppet_actions.cpp
                            src/gamecode/rabbids/player/playable_actor/playable_actor_blood.cpp
                            src/gamecode/rabbids/managers/gmat_manager.cpp src/gamecode/rabbids/player/human_puppet_fps_footsteps.cpp
                            src/gamecode/rabbids/player/playable_actor/playable_actor_landing.cpp src/gamecode/rabbids/behaviours/player/behaviour_walk.cpp
                            src/gamecode/rabbids/player/playable_actor/playable_actor_hit_indicators.cpp src/gamecode/rabbids/player/playable_actor/playable_actor_shakes.cpp
                            src/gamecode/rabbids/player/human_puppet_fps_idle_variations.cpp
                            src/gamecode/rabbids/player/playable_actor/playable_actor_breath.cpp src/gamecode/rabbids/player/playable_actor/playable_actor_interaction.cpp
                            src/gamecode/rabbids/player/playable_actor/playable_actor_explore.cpp src/gamecode/rabbids/entity/entity_command.cpp
                            src/gamecode/rabbids/behaviours/player/behaviour_crouch_in.cpp src/gamecode/rabbids/behaviours/player/behaviour_obstacle.cpp
                            src/gamecode/rabbids/behaviours/player/behaviour_stand_still.cpp src/gamecode/rabbids/behaviours/player/behaviour_uturn.cpp
                            src/gamecode/rabbids/player/human_puppet_fps_crouch.cpp
                            src/gamecode/rabbids/player/human_puppet_fps_recoil.cpp src/gamecode/rabbids/player/human_puppet_fps_arms.cpp
                            src/gamecode/rabbids/gpe/interactive_objects_manager.cpp src/gamecode/rabbids/gpe/interactive_template.cpp
                            src/gamecode/rabbids/gpe/crouch_area.cpp src/gamecode/rabbids/gpe/obstacle_low.cpp
                            src/gamecode/rabbids/gpe/slide_area.cpp src/gamecode/rabbids/behaviours/player/behaviour_slide.cpp
                            src/gamecode/rabbids/gpe/interactive_callback.cpp src/gamecode/rabbids/gpe/ladder.cpp src/gamecode/rabbids/behaviours/player/behaviour_ladder.cpp
                            src/gamecode/rabbids/gpe/door.cpp src/gamecode/rabbids/gpe/door_states.cpp src/gamecode/rabbids/entity/entity.cpp src/gamecode/rabbids/gpe/crossable_gen.cpp
                            src/gamecode/rabbids/gpe/door_zombies.cpp src/gamecode/rabbids/behaviours/bunny/behaviour_path_move_links.cpp
                            src/gamecode/rabbids/gpe/door_blocker.cpp src/gamecode/rabbids/behaviours/player/behaviour_commode.cpp
                            src/gamecode/rabbids/managers/enum_object_manager.cpp src/gamecode/rabbids/managers/enum_list_enum_manager.cpp
                            src/gamecode/rabbids/managers/shape_manager.cpp src/gamecode/rabbids/bunny/ai_spawner_template.cpp src/gamecode/rabbids/bunny/horde/enemy_in_wave_spawn.cpp
                            src/gamecode/rabbids/bunny/bunny_actor.cpp src/gamecode/rabbids/bunny/base_enemy_puppet.cpp src/gamecode/rabbids/bunny/base_enemy_puppet_look_at.cpp src/gamecode/rabbids/bunny/bunny_puppet.cpp
                            src/gamecode/rabbids/bunny/compass_rose.cpp src/gamecode/rabbids/bunny/obstacle_avoidance.cpp src/gamecode/rabbids/puppet/soft_col.cpp
                            src/gamecode/rabbids/managers/enemy_manager.cpp src/gamecode/rabbids/entity/actor.cpp src/gamecode/rabbids/entity/actor_detector.cpp
                            src/gamecode/rabbids/bunny/bunny_controller.cpp src/gamecode/rabbids/bunny/bunny_controller_states.cpp
                            src/gamecode/rabbids/behaviours/bunny/behaviour_path_move.cpp src/gamecode/rabbids/behaviours/bunny/behaviour_chase.cpp
                            src/gamecode/rabbids/behaviours/bunny/behaviour_move_and_play.cpp src/gamecode/rabbids/behaviours/bunny/behaviour_scripted_move.cpp
                            src/gamecode/rabbids/behaviours/bunny/behaviour_generic_action.cpp src/gamecode/rabbids/entity/actor_detector_perception.cpp
                            src/gamecode/rabbids/managers/interest_manager.cpp src/gamecode/rabbids/managers/items_drop_manager.cpp
                            src/gamecode/rabbids/managers/ressources_manager.cpp src/gamecode/rabbids/gpe/ressource_spawner.cpp
                            src/gamecode/rabbids/player/playable_actor/playable_actor_stimuli.cpp
                            src/gamecode/rabbids/behaviours/bunny/behaviour_prepare_attack.cpp src/gamecode/rabbids/behaviours/bunny/behaviour_punch.cpp
                            src/gamecode/rabbids/behaviours/bunny/behaviour_grab.cpp src/gamecode/rabbids/behaviours/behaviour_paired_action.cpp
                            src/gamecode/rabbids/behaviours/bunny/behaviour_paired_bunny.cpp src/gamecode/rabbids/behaviours/player/behaviour_paired_player.cpp
                            src/gamecode/rabbids/camera/cam_base_camera.cpp src/gamecode/rabbids/camera/cam_playable_actor_camera.cpp
                            src/gamecode/rabbids/camera/cam_playable_actor_camera_modes.cpp src/gamecode/rabbids/managers/viewport_manager.cpp
                            src/gamecode/rabbids/camera/cam_playable_actor_camera_third.cpp src/gamecode/rabbids/camera/cam_playable_actor_camera_collision.cpp
                            src/gamecode/rabbids/camera/cam_playable_actor_camera_custom.cpp
                            src/gamecode/rabbids/puppet/human_puppet.cpp
                            src/gamecode/rabbids/puppet/puppet_effects.cpp src/gamecode/rabbids/puppet/puppet_water.cpp src/gamecode/rabbids/vfx/sfx_particule_auto_destroy.cpp
                            src/gamecode/rabbids/vfx/sfx_manager.cpp src/gamecode/rabbids/sound/sound_manager.cpp
                            src/gamecode/rabbids/vfx/character_vfx.cpp src/gamecode/rabbids/vfx/character_vfx_hits.cpp src/gamecode/rabbids/vfx/character_vfx_cut.cpp
                            src/gamecode/rabbids/weapons/weapon_puppet_cartridges.cpp
                            src/gamecode/rabbids/player/human_puppet_third/human_puppet_third_ik.cpp
                            src/gamecode/rabbids/sondra/sondra_aim.cpp
                            src/gamecode/rabbids/player/player_controller_look.cpp
                            src/gamecode/rabbids/managers/aiming_help/aiming_help_manager.cpp src/gamecode/rabbids/managers/aiming_help/aiming_helper.cpp
                            src/gamecode/rabbids/managers/aiming_help/aiming_helper_sight.cpp src/gamecode/rabbids/managers/aiming_help/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# What ZOMBI's window and its headless mode share to run the player: the gamecode library loaded
# and driven through the engine, and the scripted input.
add_library(zd_play STATIC src/host/tools/aim_snap_check.cpp src/host/tools/kit_triggers.cpp src/host/tools/player_session.cpp src/host/tools/player_session_level.cpp src/host/tools/input_script.cpp src/host/tools/motion_listing.cpp src/host/tools/navigation_listing.cpp)
target_link_libraries(zd_play PUBLIC zd_engine PRIVATE zd_reflx)
target_include_directories(zd_play PRIVATE src/gamecode)  # reflx/: the profiles' save states (--profile)
add_dependencies(zd_play rabbids)

# The dev-only command-line tools for checking the engine against the Python tools: built next to
# the build directory's ffmpeg/lib, never part of ZOMBI.app.
add_executable(zd_dump src/host/tools/dump.cpp src/host/tools/edge_weights_check.cpp src/host/tools/world_natives_check.cpp src/host/tools/item_spans_check.cpp src/host/tools/save_stream_check.cpp src/host/tools/particle_follow_check.cpp
  src/host/tools/str_timed_check.cpp src/host/tools/render_sort_check.cpp src/host/tools/occluder_check.cpp src/host/tools/particle_volume_check.cpp src/host/tools/view_pointer_check.cpp)
target_link_libraries(zd_dump PRIVATE zd_engine zd_reflx)
target_include_directories(zd_dump PRIVATE src/gamecode)  # reflx/, the gamecode's reader it lists files with
add_executable(zd_scene src/host/tools/scene.cpp)
target_link_libraries(zd_scene PRIVATE zd_engine)
add_executable(zd_sound src/host/tools/sound.cpp src/host/tools/sound_mixer_check.cpp src/host/tools/sound_voices_check.cpp)
target_link_libraries(zd_sound PRIVATE zd_engine)
add_executable(zd_physics src/host/tools/physics.cpp src/host/tools/motion_census.cpp src/host/tools/cob_census.cpp src/host/tools/gmat_census.cpp src/host/tools/motion_listing.cpp src/host/tools/motion_drop.cpp src/host/tools/motion_chain.cpp src/host/tools/motion_overlap.cpp src/host/tools/motion_pairs.cpp src/host/tools/motion_tribox.cpp src/host/tools/motion_mesh.cpp src/host/tools/motion_ignore.cpp src/host/tools/motion_ignore_census.cpp src/host/tools/geo_ray_check.cpp src/host/tools/motion_ccd.cpp src/host/tools/reaper_check.cpp)
target_link_libraries(zd_physics PRIVATE zd_engine)
add_executable(zd_fire src/host/tools/fire.cpp src/host/tools/fire_tess.cpp src/host/tools/fire_ramp.cpp src/host/tools/fire_number.cpp src/host/tools/fire_matrix.cpp)
target_link_libraries(zd_fire PRIVATE zd_engine)
add_executable(zd_nav src/host/tools/nav.cpp src/host/tools/nav_nmob_check.cpp src/host/tools/nav_edge_check.cpp)
target_link_libraries(zd_nav PRIVATE zd_engine)
add_executable(zd_scr src/host/tools/scr.cpp)
target_link_libraries(zd_scr PRIVATE zd_engine)
add_executable(zd_bink src/host/tools/bink.cpp)
target_link_libraries(zd_bink PRIVATE zd_engine)

# Metal renderer and macOS platform layer. The renderer's files share Renderer::Impl through
# render/metal/renderer_impl.h (docs/engine.md, Renderer).
set(ZD_RENDER_SOURCES
  src/host/render/metal/renderer.mm
  src/host/render/metal/device.mm
  src/host/render/metal/resources.mm
  src/host/render/metal/resource_sweep.mm
  src/host/render/metal/video.mm
  src/host/render/metal/scene.mm
  src/host/render/metal/lights.mm
  src/host/render/metal/visual_items.mm
  src/host/render/metal/shadows.mm
  src/host/render/metal/sun.mm
  src/host/render/metal/gbuffer.mm
  src/host/render/metal/forward.mm
  src/host/render/metal/projector_material.mm
  src/host/render/metal/particles.mm
  src/host/render/metal/trails.mm
  src/host/render/metal/gpu_sprites.mm
  src/host/render/metal/texture_projection.mm
  src/host/render/metal/effects.mm
  src/host/render/metal/ldr_bloom.mm
  src/host/render/metal/post_process_mask.mm
  src/host/render/metal/ambient_occlusion.mm
  src/host/render/metal/postprocess.mm
  src/host/render/metal/view_settings.mm
  src/host/render/metal/debug.mm
  src/host/render/debug_collision.cpp
  src/host/render/metal/gpu_profiler.mm
  src/host/render/metal/bench_support.mm
  src/host/render/metal/frame_pool.mm
  src/host/render/metal/fire.mm
  src/host/render/metal/encoder_state.mm
  src/host/render/metal/frame_buffers.mm
  src/host/render/metal/str.mm
)
add_library(zd_render STATIC ${ZD_RENDER_SOURCES})
target_link_libraries(zd_render PUBLIC zd_engine "-framework Metal" "-framework CoreGraphics" "-framework ImageIO"
                      "-framework Foundation")
# The platform: SDL3's window, input, frame loop and gamepads (fetched at a pinned release,
# src/host/platform/sdl3.cmake), and the CoreAudio output.
include(src/host/platform/sdl3.cmake)
add_library(zd_platform STATIC src/host/platform/sdl/app.mm src/host/platform/sdl/keyboard.cpp
            src/host/platform/sdl/gamepad.cpp src/host/platform/sdl/folder_dialog.mm src/host/platform/macos/audio.cpp)
target_link_libraries(zd_platform PUBLIC zd_engine PRIVATE SDL3::SDL3-static "-framework Metal" "-framework QuartzCore"
                      "-framework CoreGraphics" "-framework AudioToolbox" "-framework CoreAudio")
set_source_files_properties(${ZD_RENDER_SOURCES} src/host/platform/sdl/app.mm src/host/platform/sdl/folder_dialog.mm
                            PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# The game: ZOMBI.app, its window and its headless mode (src/host/app/zombi_app.cmake). It loads
# the shader libraries from its Contents/Resources/shaders.
include(src/host/app/zombi_app.cmake)
# The host's modules (app/, platform/, render/, tools/) are included from src/host.
foreach(target zd_play zd_dump zd_scene zd_sound zd_physics zd_fire zd_nav zd_scr zd_bink zd_render zd_platform)
  target_include_directories(${target} PRIVATE src/host)
endforeach()
# The status overlay (ZD_OVERLAY) and the text renderer it and the developer features draw with
# (ours, not the game's; docs/engine.md), built into ZOMBI only.
include(src/host/overlay/overlay.cmake)
# The retail game's own developer features (ZD_DEBUG): their keys and text in the window.
include(src/host/debugfeatures/debugfeatures.cmake)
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
