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
# is src/Rabbids/Reflection), so the gamecode can't include an engine or host module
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
add_library(zd_reflx STATIC src/Rabbids/Reflection/reflection.cpp)
target_include_directories(zd_reflx PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(zd_reflx PUBLIC zd_core)

# The codec behind the original Bink call layer, built from a pinned, unmodified release.
include(src/LyN/Bink/ffmpeg.cmake)
# The demuxer and codecs live beside the dev tools in the build directory (ZOMBI.app carries its
# own copies, src/Host/App/zombi_app.cmake). Imported dylibs do not supply a build rpath to our
# tool targets on macOS.
if(APPLE)
  set(CMAKE_BUILD_RPATH "@executable_path/ffmpeg/lib")
endif()

# Engine core: data formats and systems, no platform code. Mirrors LyN's modules. The gamecode
# isn't in it: it reaches the engine through the AI function table and the interfaces in src/Abi,
# which the engine implements (the natives with their modules, registered in ai/function_table).
add_library(zd_engine STATIC
  src/LyN/BigFile/lzo.cpp
  src/LyN/BigFile/archive.cpp
  src/LyN/BigFile/chunk_cache.cpp
  src/LyN/BigFile/open_files.cpp
  src/LyN/Resource/resource.cpp
  src/LyN/Reflection/node_stream.cpp
  src/LyN/Reflection/identifiable_services.cpp
  src/LyN/Bink/stream.cpp
  src/LyN/Bink/binkw32.cpp
  src/LyN/Bink/player.cpp
  src/LyN/BootEnvironment/boot_sequence.cpp
  src/LyN/BootEnvironment/implementation.cpp
  src/LyN/AiNative/instance.cpp
  src/LyN/AiNative/reflection_files.cpp
  src/LyN/AiNative/config.cpp
  src/LyN/AiNative/modifier.cpp
  src/LyN/AiNative/class_registrator.cpp
  src/LyN/AiNative/curves.cpp
  src/LyN/AiNative/engine.cpp
  src/LyN/AiNative/function_table.cpp
  src/LyN/AiNative/interface_registry.cpp
  src/LyN/AiNative/library.cpp
  src/LyN/AiNative/universe.cpp
  src/LyN/EdgeAnimation/track_list.cpp
  src/LyN/EdgeAnimation/skeleton.cpp
  src/LyN/EdgeAnimation/animation.cpp
  src/LyN/EdgeAnimation/blend.cpp
  src/LyN/Actions/action.cpp
  src/LyN/Actions/kit.cpp
  src/LyN/Actions/Tree/node.cpp
  src/LyN/Actions/Tree/node_action.cpp
  src/LyN/Actions/Tree/node_item.cpp
  src/LyN/Actions/Tree/node_anim.cpp
  src/LyN/Actions/Tree/node_mix.cpp
  src/LyN/Actions/Tree/node_blend.cpp
  src/LyN/Actions/Tree/tree.cpp
  src/LyN/Actions/modifier.cpp
  src/LyN/Actions/signal_sounds.cpp
  src/LyN/Actions/natives.cpp
  src/LyN/Actions/cur_signals.cpp
  src/LyN/Actions/magic_box.cpp
  src/LyN/Animation/modifier.cpp
  src/LyN/Events/track_list.cpp
  src/LyN/Events/transport.cpp
  src/LyN/Events/event_modifier.cpp
  src/LyN/Events/natives.cpp
  src/LyN/Events/Tracks/track.cpp
  src/LyN/Events/Tracks/animation.cpp
  src/LyN/Events/Tracks/action.cpp
  src/LyN/Events/Tracks/camera_order.cpp
  src/LyN/Events/Tracks/cina.cpp
  src/LyN/Events/Tracks/script.cpp
  src/LyN/Events/Tracks/snapshot.cpp
  src/LyN/Events/Tracks/sound.cpp
  src/LyN/Events/Tracks/parameter.cpp
  src/LyN/Events/Tracks/transform.cpp
  src/LyN/Events/Tracks/trigger.cpp
  src/LyN/Events/Tracks/video.cpp
  src/LyN/Camera/view.cpp
  src/LyN/Camera/natives.cpp
  src/LyN/Camera/modifier.cpp
  src/LyN/Camera/display_interface.cpp
  src/LyN/Input/input.cpp
  src/LyN/Input/last_device.cpp
  src/LyN/Input/pad.cpp
  src/LyN/Time/time.cpp
  src/LyN/UserManager/user_manager.cpp
  src/LyN/Math/trmatrix.cpp
  src/LyN/Math/matrix.cpp
  src/LyN/Math/matrix_interp.cpp
  src/LyN/Math/vec_angle.cpp
  src/LyN/Math/wml.cpp
  src/LyN/Math/float.cpp
  src/LyN/Math/float_curve.cpp
  src/LyN/Math/float_math.cpp
  src/LyN/Math/random_seed.cpp
  src/LyN/Math/vec_math.cpp
  src/LyN/Math/natives.cpp
  src/LyN/Math/quaternion.cpp
  src/LyN/CollisionObject/gmat.cpp
  src/LyN/CollisionObject/cob.cpp
  src/LyN/CollisionObject/reaper.cpp
  src/LyN/CollisionObject/modifier.cpp
  src/LyN/Dynamics/dyn.cpp
  src/LyN/Dynamics/modifier.cpp
  src/LyN/Dynamics/natives.cpp
  src/LyN/NodeNetwork/modifier.cpp
  src/LyN/NodeNetwork/natives.cpp
  src/LyN/Physics/queries.cpp
  src/LyN/Physics/capsule_cast.cpp
  src/LyN/Pilot/nav_mesh.cpp
  src/LyN/Pilot/nav_mesh_locate.cpp
  src/LyN/Pilot/geometry.cpp
  src/LyN/Pilot/nav_mesh_manager.cpp
  src/LyN/Pilot/astar_node_hash_map.cpp
  src/LyN/Pilot/astar_open_list.cpp
  src/LyN/Pilot/astar_with_fanning.cpp
  src/LyN/Pilot/pathfinder.cpp
  src/LyN/Pilot/pathfinder_corners.cpp
  src/LyN/Pilot/global_nav_links_manager.cpp
  src/LyN/Pilot/nav_link_builder.cpp
  src/LyN/Pilot/nav_link_id.cpp
  src/LyN/Pilot/edge_link_builder.cpp
  src/LyN/Pilot/edge_link_geometry.cpp
  src/LyN/Pilot/nav_mesh_query.cpp
  src/LyN/Navigation/implementation.cpp
  src/LyN/Navigation/path.cpp
  src/LyN/Navigation/editor_implementation.cpp
  src/LyN/NavigationModifier/nav_file.cpp
  src/LyN/NavigationModifier/modifier.cpp
  src/LyN/NavigationModifier/Nmob/nmob.cpp
  src/LyN/NavigationModifier/Nmob/modifier.cpp
  src/LyN/NavigationModifier/Nmob/delayed_placement.cpp
  src/LyN/Pilot/actor_manager.cpp
  src/LyN/Pilot/nav_mesh_frame.cpp
  src/LyN/Motion/MotionSetup/file.cpp
  src/LyN/Motion/collision_group.cpp
  src/LyN/Motion/MotionSetup/modifier.cpp
  src/LyN/Motion/geometry.cpp
  src/LyN/Motion/hit_surface.cpp
  src/LyN/Motion/game_materials.cpp
  src/LyN/Motion/MotionSetup/motion_body.cpp
  src/LyN/Motion/joint.cpp
  src/LyN/Motion/MotionSetup/mtn_constraint.cpp
  src/LyN/Motion/physics.cpp
  src/LyN/Motion/physics_world.cpp
  src/LyN/Motion/physics_entity.cpp
  src/LyN/Motion/physics_body.cpp
  src/LyN/Motion/physics_body_ignore.cpp
  src/LyN/Motion/body_box_query.cpp
  src/LyN/Motion/zone_repulsive.cpp
  src/LyN/Motion/zone_door.cpp
  src/LyN/Motion/zone_floating.cpp
  src/LyN/Motion/sound_play.cpp
  src/LyN/Motion/physics_shape.cpp
  src/LyN/Motion/MotionSetup/effector.cpp
  src/LyN/Motion/contact_report.cpp
  src/LyN/Motion/contact_analysis.cpp
  src/LyN/Motion/extraction.cpp
  src/LyN/MotionLibrary/world.cpp
  src/LyN/MotionLibrary/entity.cpp
  src/LyN/MotionLibrary/body.cpp
  src/LyN/MotionLibrary/rigid_body.cpp
  src/LyN/MotionLibrary/Shapes/shape_sphere.cpp
  src/LyN/MotionLibrary/Shapes/shape_box.cpp
  src/LyN/MotionLibrary/Shapes/shape_capsule.cpp
  src/LyN/MotionLibrary/Shapes/shape_convex.cpp
  src/LyN/MotionLibrary/Shapes/Convex/quickhull.cpp
  src/LyN/MotionLibrary/Shapes/Convex/convex_polytope.cpp
  src/LyN/MotionLibrary/Shapes/Convex/face_planes.cpp
  src/LyN/MotionLibrary/Shapes/Convex/mass_properties.cpp
  src/LyN/MotionLibrary/Shapes/Convex/support_map.cpp
  src/LyN/MotionLibrary/Shapes/shape_mesh.cpp
  src/LyN/MotionLibrary/Shapes/mesh_data.cpp
  src/LyN/MotionLibrary/Shapes/mesh_tree.cpp
  src/LyN/MotionLibrary/Shapes/mesh_tree_walk.cpp
  src/LyN/MotionLibrary/Collision/closest_point_triangle.cpp
  src/LyN/MotionLibrary/Collision/collide_triangle_sphere.cpp
  src/LyN/MotionLibrary/Collision/collide_triangle_capsule.cpp
  src/LyN/MotionLibrary/Collision/mesh_patch_filter.cpp
  src/LyN/MotionLibrary/Collision/collide_mesh_sphere.cpp
  src/LyN/MotionLibrary/Collision/collide_mesh_capsule.cpp
  src/LyN/MotionLibrary/Collision/collide_mesh_box.cpp
  src/LyN/MotionLibrary/Collision/mpr.cpp
  src/LyN/MotionLibrary/Collision/polygon_clip.cpp
  src/LyN/MotionLibrary/Collision/collide_box_box.cpp
  src/LyN/MotionLibrary/Collision/collide_sphere_box.cpp
  src/LyN/MotionLibrary/Collision/collide_sphere_sphere.cpp
  src/LyN/MotionLibrary/Collision/collide_sphere_capsule.cpp
  src/LyN/MotionLibrary/Collision/collide_capsule_capsule.cpp
  src/LyN/MotionLibrary/Collision/collide_triangle_hull.cpp
  src/LyN/MotionLibrary/Collision/collide_mesh_hull.cpp
  src/LyN/MotionLibrary/Collision/collide_box_hull.cpp
  src/LyN/MotionLibrary/Collision/collide_hull_hull.cpp
  src/LyN/MotionLibrary/Collision/box_polytope.cpp
  src/LyN/MotionLibrary/Collision/polytope_sat.cpp
  src/LyN/MotionLibrary/Collision/polytope_contacts.cpp
  src/LyN/MotionLibrary/Collision/collide_triangle_box.cpp
  src/LyN/MotionLibrary/Collision/gjk_simplex.cpp
  src/LyN/MotionLibrary/Collision/gjk_box_segment.cpp
  src/LyN/MotionLibrary/Collision/gjk_hull.cpp
  src/LyN/MotionLibrary/Collision/collide_box_capsule.cpp
  src/LyN/MotionLibrary/Collision/polytope_segment.cpp
  src/LyN/MotionLibrary/Collision/collide_sphere_hull.cpp
  src/LyN/MotionLibrary/Collision/collide_capsule_hull.cpp
  src/LyN/MotionLibrary/Collision/collision_dispatcher.cpp
  src/LyN/MotionLibrary/rotation.cpp
  src/LyN/MotionLibrary/Collision/manifold.cpp
  src/LyN/MotionLibrary/Collision/contact_record.cpp
  src/LyN/MotionLibrary/Collision/broadphase.cpp
  src/LyN/MotionLibrary/Collision/narrowphase.cpp
  src/LyN/MotionLibrary/Collision/narrowphase_overlaps.cpp
  src/LyN/MotionLibrary/Collision/overlap_record.cpp
  src/LyN/MotionLibrary/Collision/overlap_tests.cpp
  src/LyN/MotionLibrary/Collision/overlap_mesh_box.cpp
  src/LyN/MotionLibrary/Collision/overlap_mesh_sphere.cpp
  src/LyN/MotionLibrary/Collision/overlap_triangle_box.cpp
  src/LyN/MotionLibrary/Solver/island.cpp
  src/LyN/MotionLibrary/Solver/island_manager.cpp
  src/LyN/MotionLibrary/Solver/solver_rows.cpp
  src/LyN/MotionLibrary/Solver/solver_contacts.cpp
  src/LyN/MotionLibrary/Solver/solver.cpp
  src/LyN/MotionLibrary/Joints/constraint.cpp
  src/LyN/MotionLibrary/Joints/joint_rows.cpp
  src/LyN/MotionLibrary/body_contacts.cpp
  src/LyN/MotionLibrary/body_overlaps.cpp
  src/LyN/MotionLibrary/Joints/cone_limit.cpp
  src/LyN/MotionLibrary/Joints/joint_point_to_point.cpp
  src/LyN/MotionLibrary/Joints/joint_hinge.cpp
  src/LyN/MotionLibrary/Joints/joint_spherical.cpp
  src/LyN/MotionLibrary/Queries/ray_near.cpp
  src/LyN/MotionLibrary/Queries/ray_sphere.cpp
  src/LyN/MotionLibrary/Queries/ray_box.cpp
  src/LyN/MotionLibrary/Queries/ray_capsule.cpp
  src/LyN/MotionLibrary/Queries/ray_hull.cpp
  src/LyN/MotionLibrary/Queries/ray_mesh.cpp
  src/LyN/MotionLibrary/Queries/world_query.cpp
  src/LyN/MotionLibrary/Queries/world_sweeps.cpp
  src/LyN/MotionLibrary/Queries/contact_query.cpp
  src/LyN/MotionLibrary/Queries/contact_shapes.cpp
  src/LyN/MotionLibrary/Queries/contact_round.cpp
  src/LyN/MotionLibrary/Queries/contact_polytope.cpp
  src/LyN/MotionLibrary/Queries/contact_mesh.cpp
  src/LyN/MotionLibrary/Queries/contact_box.cpp
  src/LyN/MotionLibrary/Queries/box_descriptor.cpp
  src/LyN/MotionLibrary/Joints/joint_ccd.cpp
  src/LyN/MotionLibrary/Ccd/ccd_pass.cpp
  src/LyN/MotionLibrary/Queries/world_overlaps.cpp
  src/LyN/MotionLibrary/Queries/sweep_shapes.cpp
  src/LyN/MotionLibrary/Queries/sweep_mesh.cpp
  src/LyN/CRuntime/libm.cpp
  src/LyN/CRuntime/qsort.cpp
  src/LyN/Skeleton/skeleton.cpp
  src/LyN/Skeleton/modifier.cpp
  src/LyN/Skeleton/natives.cpp
  src/LyN/Tables/group.cpp
  src/LyN/Tables/shape.cpp
  src/LyN/Tables/modifier.cpp
  src/LyN/Tables/natives.cpp
  src/LyN/Objects/object.cpp
  src/LyN/Objects/group.cpp
  src/LyN/Objects/group_modifier.cpp
  src/LyN/Texts/modifier.cpp
  src/LyN/Texts/text_file.cpp
  src/LyN/Texts/dialog_sdk.cpp
  src/LyN/Zones/zone.cpp
  src/LyN/Zones/zone_point.cpp
  src/LyN/Zones/modifier.cpp
  src/LyN/Zones/natives.cpp
  src/LyN/Zones/world.cpp
  src/LyN/Script/natives.cpp
  src/LyN/Script/format.cpp
  src/LyN/Script/program.cpp
  src/LyN/Script/evaluator.cpp
  src/LyN/Script/environment.cpp
  src/LyN/Script/registry.cpp
  src/LyN/Script/modifier.cpp
  src/LyN/Script/rule_states.cpp
  src/LyN/Script/runtime.cpp
  src/LyN/Script/world_reinit.cpp
  src/LyN/Strings/font_data.cpp
  src/LyN/Strings/natives.cpp
  src/LyN/Strings/layout.cpp
  src/LyN/Strings/system.cpp
  src/LyN/Objects/modifier.cpp
  src/LyN/Objects/modifier_header.cpp
  src/LyN/Objects/game_object.cpp
  src/LyN/Objects/natives.cpp
  src/LyN/World/world.cpp
  src/LyN/World/sector.cpp
  src/LyN/World/group.cpp
  src/LyN/World/objects.cpp
  src/LyN/World/objects_check.cpp
  src/LyN/World/object_lists.cpp
  src/LyN/World/loading.cpp
  src/LyN/SaveGame/files.cpp
  src/LyN/SaveGame/jobs.cpp
  src/LyN/World/natives.cpp
  src/LyN/World/world_callbacks.cpp
  src/LyN/World/query_filters.cpp
  src/LyN/K3D/texture.cpp
  src/LyN/K3D/material.cpp
  src/LyN/K3D/Visual/visual.cpp
  src/LyN/K3D/Visual/geometric_ray.cpp
  src/LyN/K3D/curve.cpp
  src/LyN/K3D/natives.cpp
  src/LyN/K3D/display_viewport.cpp
  src/LyN/K3D/lensflare.cpp
  src/LyN/K3D/lensflare_modifier.cpp
  src/LyN/K3D/light.cpp
  src/LyN/K3D/light_modifier.cpp
  src/LyN/K3D/effect_modifier.cpp
  src/LyN/K3D/trail.cpp
  src/LyN/K3D/Visual/skin.cpp
  src/LyN/K3D/Visual/visual_modifier.cpp
  src/LyN/K3D/Visual/visual_modifier_mat_anim.cpp
  src/LyN/K3D/MaterialAnimation/material_anim.cpp
  src/LyN/K3D/MaterialAnimation/material_anim_layer.cpp
  src/LyN/K3D/MaterialAnimation/material_anim_projector.cpp
  src/LyN/K3D/MaterialAnimation/material_anim_commands.cpp
  src/LyN/K3D/MaterialAnimation/material_anim_natives.cpp
  src/LyN/K3D/Visual/natives.cpp
  src/LyN/K3D/lightmap.cpp
  src/LyN/K3D/visibility.cpp
  src/LyN/K3D/Occluder/hull.cpp
  src/LyN/K3D/Occluder/occluder.cpp
  src/LyN/K3D/Occluder/occluder_narrow.cpp
  src/LyN/K3D/Occluder/occluder_select.cpp
  src/LyN/K3D/Occluder/occluder_file.cpp
  src/LyN/K3D/Occluder/occlusion_view.cpp
  src/LyN/K3D/render_list.cpp
  src/LyN/K3D/object_volume.cpp
  src/LyN/K3D/scene.cpp
  src/LyN/K3D/world_visuals.cpp
  src/LyN/K3D/GpuSprite/shape_sprite_gen_file.cpp
  src/LyN/K3D/GpuSprite/shape_sprite_gen.cpp
  src/LyN/K3D/GpuSprite/shape_sprite_gen_modifier.cpp
  src/LyN/K3D/GpuSprite/sprite_pack.cpp
  src/LyN/K3D/GpuSprite/sprite_pack_manager.cpp
  src/LyN/Sound/SLib/wave.cpp
  src/LyN/Sound/SLib/set.cpp
  src/LyN/Sound/SLib/smp.cpp
  src/LyN/Sound/SLib/random_draws.cpp
  src/LyN/Sound/SLib/micro_config.cpp
  src/LyN/Sound/SLib/mic_angle.cpp
  src/LyN/Sound/SLib/system_micro.cpp
  src/LyN/Sound/SLib/system_objects.cpp
  src/LyN/Sound/SLib/system_keyed_probes.cpp
  src/LyN/Sound/SLib/system_propagation.cpp
  src/LyN/Sound/SLib/gain_tables.cpp
  src/LyN/Sound/SLib/smx.cpp
  src/LyN/Sound/SLib/aux_bus.cpp
  src/LyN/Sound/SLib/attenuation.cpp
  src/LyN/Sound/SLib/mix_files.cpp
  src/LyN/Sound/SLib/mix_param_volume.cpp
  src/LyN/Sound/SLib/pan.cpp
  src/LyN/Sound/SLib/category.cpp
  src/LyN/Sound/SLib/mixer.cpp
  src/LyN/Sound/SLib/Mixer/kernel.cpp
  src/LyN/Sound/SLib/Mixer/voice.cpp
  src/LyN/Sound/SLib/Mixer/stats.cpp
  src/LyN/Sound/SLib/reverb.cpp
  src/LyN/Sound/SLib/echo.cpp
  src/LyN/Sound/SLib/stream.cpp
  src/LyN/Sound/SLib/propagation.cpp
  src/LyN/Sound/propagation_world.cpp
  src/LyN/Sound/SLib/chain_source.cpp
  src/LyN/Sound/SLib/play_modes.cpp
  src/LyN/Sound/SLib/signal_tracks.cpp
  src/LyN/Sound/SLib/system.cpp
  src/LyN/Sound/Snk/kit.cpp
  src/LyN/Sound/Snk/kit_localizer.cpp
  src/LyN/Sound/Snf/field.cpp
  src/LyN/Sound/Snf/bind_shape.cpp
  src/LyN/Sound/Snf/bind_geometry.cpp
  src/LyN/Sound/Snf/bind_progress.cpp
  src/LyN/Sound/Snf/bind_perimeter.cpp
  src/LyN/Sound/Snf/area_ray.cpp
  src/LyN/Sound/Snf/layer_update.cpp
  src/LyN/Sound/Snf/global_snf.cpp
  src/LyN/Sound/world.cpp
  src/LyN/Sound/Snk/kit_modifier.cpp
  src/LyN/Sound/SLib/slib_ai.cpp
  src/LyN/Sound/Snk/snk_interface.cpp
  src/LyN/Sound/Snf/snf_interface.cpp
  src/LyN/Sound/Snl/link.cpp
  src/LyN/Sound/Snl/modifier.cpp
  src/LyN/Sound/Snl/snl_interface.cpp
  src/LyN/Sound/natives.cpp
  src/LyN/Particles/par.cpp
  src/LyN/Particles/pam.cpp
  src/LyN/Particles/particle_volume.cpp
  src/LyN/Particles/particles.cpp
  src/LyN/Particles/modifier.cpp
  src/LyN/Particles/natives.cpp
  src/LyN/K3D/texture_projector.cpp
  src/LyN/K3D/texture_projector_manager.cpp
  src/LyN/K3D/render_params_manager.cpp
  src/LyN/RenderParams/modifier.cpp
  src/LyN/FIRe/matrix.cpp
  src/LyN/FIRe/scale_rotation.cpp
  src/LyN/FIRe/Swf/records.cpp
  src/LyN/FIRe/Swf/shape.cpp
  src/LyN/FIRe/Swf/morph_shape.cpp
  src/LyN/FIRe/Swf/edit_text.cpp
  src/LyN/FIRe/Swf/place_object.cpp
  src/LyN/FIRe/movie.cpp
  src/LyN/FIRe/font.cpp
  src/LyN/FIRe/manager_file.cpp
  src/LyN/FIRe/manager.cpp
  src/LyN/FIRe/localizer.cpp
  src/LyN/FIRe/dps_registry.cpp
  src/LyN/FIRe/interface.cpp
  src/LyN/FIRe/DisplayList/display_object.cpp
  src/LyN/FIRe/DisplayList/movie_clip.cpp
  src/LyN/FIRe/DisplayList/text_field.cpp
  src/LyN/FIRe/tessellator.cpp
  src/LyN/FIRe/gradient_ramp.cpp
  src/LyN/FIRe/fscommand2.cpp
  src/LyN/FIRe/Tessellation/fix16.cpp
  src/LyN/FIRe/Tessellation/scale.cpp
  src/LyN/FIRe/Tessellation/edge.cpp
  src/LyN/FIRe/Tessellation/segments.cpp
  src/LyN/FIRe/Tessellation/sweep.cpp
  src/LyN/FIRe/Tessellation/strip.cpp
  src/LyN/FIRe/Tessellation/mesh.cpp
  src/LyN/FIRe/Tessellation/trig.cpp
  src/LyN/FIRe/Tessellation/stroke.cpp
  src/LyN/FIRe/Tessellation/coverage.cpp
  src/LyN/FIRe/Tessellation/shape_paths.cpp
  src/LyN/FIRe/html_text.cpp
  src/LyN/FIRe/text_break.cpp
  src/LyN/FIRe/text_lines.cpp
  src/LyN/FIRe/text_layout.cpp
  src/LyN/FIRe/draw.cpp
  src/LyN/FIRe/player.cpp
  src/LyN/FIRe/movie_element.cpp
  src/LyN/FIRe/debug_run.cpp
  src/LyN/FIRe/ActionScript/arithmetic.cpp
  src/LyN/FIRe/ActionScript/conversions.cpp
  src/LyN/FIRe/ActionScript/number_string.cpp
  src/LyN/FIRe/ActionScript/x87.cpp
  src/LyN/FIRe/ActionScript/coverage.cpp
  src/LyN/FIRe/ActionScript/gc.cpp
  src/LyN/FIRe/ActionScript/object.cpp
  src/LyN/FIRe/ActionScript/array_object.cpp
  src/LyN/FIRe/ActionScript/function.cpp
  src/LyN/FIRe/ActionScript/scope.cpp
  src/LyN/FIRe/ActionScript/super_object.cpp
  src/LyN/FIRe/ActionScript/operators.cpp
  src/LyN/FIRe/ActionScript/action_names.cpp
  src/LyN/FIRe/ActionScript/activation.cpp
  src/LyN/FIRe/ActionScript/action_queue.cpp
  src/LyN/FIRe/ActionScript/runtime.cpp
  src/LyN/FIRe/ActionScript/stage_object.cpp
  src/LyN/FIRe/ActionScript/display_bounds.cpp
  src/LyN/FIRe/ActionScript/extended_events.cpp
  src/LyN/FIRe/ActionScript/intervals.cpp
  src/LyN/FIRe/ActionScript/Tween/tweens.cpp
  src/LyN/FIRe/ActionScript/Tween/ease.cpp
  src/LyN/FIRe/ActionScript/timeline_scripts.cpp
  src/LyN/FIRe/ActionScript/Builtins/builtins.cpp
  src/LyN/FIRe/ActionScript/Builtins/object_class.cpp
  src/LyN/FIRe/ActionScript/Builtins/function_class.cpp
  src/LyN/FIRe/ActionScript/Builtins/array.cpp
  src/LyN/FIRe/ActionScript/Builtins/string_class.cpp
  src/LyN/FIRe/ActionScript/Builtins/number_class.cpp
  src/LyN/FIRe/ActionScript/Builtins/boolean_class.cpp
  src/LyN/FIRe/ActionScript/Builtins/math.cpp
  src/LyN/FIRe/ActionScript/Builtins/global_functions.cpp
  src/LyN/FIRe/ActionScript/Builtins/as_broadcaster.cpp
  src/LyN/FIRe/ActionScript/Builtins/movie_clip.cpp
  src/LyN/FIRe/ActionScript/Builtins/text_field.cpp
  src/LyN/FIRe/ActionScript/Builtins/text_format.cpp
  src/LyN/FIRe/ActionScript/Builtins/error.cpp
  src/LyN/FIRe/ActionScript/Builtins/color.cpp
  src/LyN/FIRe/ActionScript/Builtins/sound.cpp
  src/LyN/FIRe/ActionScript/Builtins/fire_globals.cpp
)
# Includes are module-relative ("MotionLibrary/body.h"): src for abi/ and gear/, and src/LyN for LyN's modules
# (docs/engine.md, Layout). The host's root (src/Host) isn't among them.
target_include_directories(zd_engine PUBLIC src src/LyN)
target_include_directories(zd_engine PRIVATE ${ZD_FFMPEG_PREFIX}/include)
add_dependencies(zd_engine zd_ffmpeg)
target_link_libraries(zd_engine PUBLIC zd_core)
target_link_libraries(zd_engine PUBLIC zd_ffmpeg_avformat zd_ffmpeg_avcodec zd_ffmpeg_avutil)
# Physics (docs/formats/physics.md) mirrors the exe's SSE single-precision arithmetic operation by
# operation: no fused multiply-adds, so every product and sum rounds on its own as it does there.
set_source_files_properties(src/LyN/Math/trmatrix.cpp src/LyN/Math/wml.cpp src/LyN/CollisionObject/gmat.cpp src/LyN/CollisionObject/cob.cpp src/LyN/CollisionObject/reaper.cpp
                            src/LyN/Dynamics/dyn.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# So do the animation job (Edge's SSE code), the action tree's timing and the skeleton's matrices
# (docs/formats/animation.md).
set_source_files_properties(src/LyN/EdgeAnimation/animation.cpp src/LyN/EdgeAnimation/blend.cpp src/LyN/Actions/Tree/node_action.cpp src/LyN/Actions/Tree/node_item.cpp
                            src/LyN/Actions/Tree/node_anim.cpp src/LyN/Actions/Tree/node_mix.cpp src/LyN/Actions/Tree/node_blend.cpp src/LyN/Actions/Tree/node.cpp
                            src/LyN/Actions/Tree/tree.cpp src/LyN/Actions/modifier.cpp src/LyN/Actions/cur_signals.cpp src/LyN/Actions/magic_box.cpp src/LyN/Animation/modifier.cpp src/LyN/Math/matrix.cpp
                            src/LyN/Math/matrix_interp.cpp src/LyN/Math/vec_angle.cpp src/LyN/Skeleton/modifier.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And MOTION: the engine's layer, the library and the CRT's maths they use (docs/formats/motion.md 11.1).
set_source_files_properties(src/LyN/Motion/MotionSetup/motion_body.cpp src/LyN/Motion/joint.cpp src/LyN/Motion/MotionSetup/mtn_constraint.cpp src/LyN/Motion/physics.cpp src/LyN/Motion/physics_world.cpp
                            src/LyN/Motion/physics_entity.cpp src/LyN/Motion/physics_body.cpp src/LyN/Motion/zone_repulsive.cpp src/LyN/Motion/zone_door.cpp src/LyN/Motion/zone_floating.cpp src/LyN/Motion/physics_shape.cpp
                            src/LyN/Motion/MotionSetup/effector.cpp src/LyN/Motion/contact_report.cpp src/LyN/Motion/contact_analysis.cpp
                            src/LyN/Motion/extraction.cpp src/LyN/MotionLibrary/body_contacts.cpp src/LyN/MotionLibrary/body_overlaps.cpp
                            src/LyN/Motion/body_box_query.cpp src/LyN/Motion/physics_body_ignore.cpp
                            src/LyN/MotionLibrary/world.cpp src/LyN/MotionLibrary/entity.cpp src/LyN/MotionLibrary/body.cpp src/LyN/MotionLibrary/rigid_body.cpp
                            src/LyN/MotionLibrary/Shapes/shape_sphere.cpp src/LyN/MotionLibrary/Shapes/shape_box.cpp src/LyN/MotionLibrary/Shapes/shape_capsule.cpp
                            src/LyN/MotionLibrary/Shapes/shape_convex.cpp src/LyN/MotionLibrary/Shapes/Convex/quickhull.cpp src/LyN/MotionLibrary/Shapes/Convex/convex_polytope.cpp src/LyN/MotionLibrary/Shapes/Convex/face_planes.cpp src/LyN/MotionLibrary/Shapes/Convex/mass_properties.cpp src/LyN/MotionLibrary/Shapes/Convex/support_map.cpp
                            src/LyN/MotionLibrary/Shapes/shape_mesh.cpp src/LyN/MotionLibrary/Shapes/mesh_data.cpp src/LyN/MotionLibrary/Shapes/mesh_tree.cpp src/LyN/MotionLibrary/Shapes/mesh_tree_walk.cpp src/LyN/CRuntime/libm.cpp
                            src/LyN/MotionLibrary/Collision/closest_point_triangle.cpp src/LyN/MotionLibrary/Collision/collide_triangle_sphere.cpp
                            src/LyN/MotionLibrary/Collision/collide_triangle_capsule.cpp src/LyN/MotionLibrary/Collision/mesh_patch_filter.cpp
                            src/LyN/MotionLibrary/Collision/collide_mesh_sphere.cpp src/LyN/MotionLibrary/Collision/collide_mesh_capsule.cpp
                            src/LyN/MotionLibrary/Collision/polytope_sat.cpp src/LyN/MotionLibrary/Collision/polytope_contacts.cpp src/LyN/MotionLibrary/Collision/collide_triangle_box.cpp src/LyN/MotionLibrary/Collision/collide_mesh_box.cpp src/LyN/MotionLibrary/Collision/mpr.cpp src/LyN/MotionLibrary/Collision/polygon_clip.cpp src/LyN/MotionLibrary/Collision/collide_box_box.cpp src/LyN/MotionLibrary/Collision/collide_sphere_box.cpp src/LyN/MotionLibrary/Collision/collide_triangle_hull.cpp src/LyN/MotionLibrary/Collision/box_polytope.cpp src/LyN/MotionLibrary/Collision/collide_mesh_hull.cpp src/LyN/MotionLibrary/Collision/collide_box_hull.cpp src/LyN/MotionLibrary/Collision/collide_hull_hull.cpp
                            src/LyN/MotionLibrary/Collision/gjk_box_segment.cpp src/LyN/MotionLibrary/Collision/collide_box_capsule.cpp
                            src/LyN/MotionLibrary/Collision/collide_sphere_sphere.cpp src/LyN/MotionLibrary/Collision/collide_sphere_capsule.cpp src/LyN/MotionLibrary/Collision/collide_capsule_capsule.cpp
                            src/LyN/MotionLibrary/Collision/gjk_simplex.cpp src/LyN/MotionLibrary/Collision/gjk_hull.cpp
                            src/LyN/MotionLibrary/Collision/polytope_segment.cpp src/LyN/MotionLibrary/Collision/collide_sphere_hull.cpp src/LyN/MotionLibrary/Collision/collide_capsule_hull.cpp
                            src/LyN/MotionLibrary/Collision/collision_dispatcher.cpp src/LyN/MotionLibrary/rotation.cpp src/LyN/MotionLibrary/Collision/manifold.cpp
                            src/LyN/MotionLibrary/Collision/contact_record.cpp src/LyN/MotionLibrary/Collision/broadphase.cpp src/LyN/MotionLibrary/Collision/narrowphase.cpp
                            src/LyN/MotionLibrary/Collision/narrowphase_overlaps.cpp src/LyN/MotionLibrary/Collision/overlap_record.cpp src/LyN/MotionLibrary/Collision/overlap_tests.cpp
                            src/LyN/MotionLibrary/Collision/overlap_mesh_box.cpp src/LyN/MotionLibrary/Collision/overlap_mesh_sphere.cpp src/LyN/MotionLibrary/Collision/overlap_triangle_box.cpp
                            src/LyN/MotionLibrary/Solver/island.cpp src/LyN/MotionLibrary/Solver/island_manager.cpp src/LyN/MotionLibrary/Solver/solver_rows.cpp
                            src/LyN/MotionLibrary/Solver/solver_contacts.cpp src/LyN/MotionLibrary/Solver/solver.cpp src/LyN/CRuntime/qsort.cpp
                            src/LyN/MotionLibrary/Joints/constraint.cpp src/LyN/MotionLibrary/Joints/joint_rows.cpp src/LyN/MotionLibrary/Joints/cone_limit.cpp
                            src/LyN/MotionLibrary/Joints/joint_point_to_point.cpp src/LyN/MotionLibrary/Joints/joint_hinge.cpp src/LyN/MotionLibrary/Joints/joint_spherical.cpp
                            src/LyN/MotionLibrary/Queries/ray_near.cpp src/LyN/MotionLibrary/Queries/ray_sphere.cpp src/LyN/MotionLibrary/Queries/ray_box.cpp
                            src/LyN/MotionLibrary/Queries/ray_capsule.cpp src/LyN/MotionLibrary/Queries/ray_hull.cpp src/LyN/MotionLibrary/Queries/ray_mesh.cpp
                            src/LyN/MotionLibrary/Queries/world_query.cpp src/LyN/MotionLibrary/Queries/world_sweeps.cpp
                            src/LyN/MotionLibrary/Queries/contact_query.cpp src/LyN/MotionLibrary/Queries/contact_shapes.cpp src/LyN/MotionLibrary/Queries/contact_round.cpp src/LyN/MotionLibrary/Queries/contact_polytope.cpp src/LyN/MotionLibrary/Queries/contact_mesh.cpp
                            src/LyN/MotionLibrary/Queries/contact_box.cpp src/LyN/MotionLibrary/Queries/box_descriptor.cpp
                            src/LyN/MotionLibrary/Joints/joint_ccd.cpp src/LyN/MotionLibrary/Ccd/ccd_pass.cpp
  src/LyN/MotionLibrary/Queries/world_overlaps.cpp
                            src/LyN/MotionLibrary/Queries/sweep_shapes.cpp src/LyN/MotionLibrary/Queries/sweep_mesh.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the occluders (0x4A4820, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0xB72F10, the matrix routines 0x478AA0 ...: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/K3D/Occluder/hull.cpp src/LyN/K3D/Occluder/occluder.cpp src/LyN/K3D/Occluder/occluder_narrow.cpp src/LyN/K3D/Occluder/occluder_select.cpp src/LyN/K3D/Occluder/occluder_file.cpp src/LyN/K3D/Occluder/occlusion_view.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the skin palette (0x5199A0, K3D/Visual/skin.h), the K3D mesh ray (0x512940, K3D/Visual/geometric_ray.h) and the sound fields' bind shapes (Sound/Snf/bind_shape.h).
set_source_files_properties(src/LyN/K3D/Visual/skin.cpp src/LyN/K3D/Visual/geometric_ray.cpp src/LyN/Sound/Snf/bind_shape.cpp src/LyN/Sound/Snf/bind_geometry.cpp src/LyN/Sound/Snf/bind_progress.cpp src/LyN/Sound/Snf/bind_perimeter.cpp src/LyN/Sound/Snf/area_ray.cpp src/LyN/Sound/Snk/kit_localizer.cpp src/LyN/Zones/zone_point.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And SLib's random draws (0x5CA5E0, 0x5EB6F0, 0x5C9510, 0x5F6C10: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/Sound/SLib/random_draws.cpp src/LyN/Sound/SLib/gain_tables.cpp src/LyN/Sound/SLib/mic_angle.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the event tracks' positions and advance (0x6FF170, 0x791060: scalar SSE; the slaved tracks' step is a difference of two positions).
set_source_files_properties(src/LyN/Events/transport.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the particle systems' volume (0x538730: the emitters' boxes carried by the elements' transforms; scalar SSE, no fused multiply-adds), which its golden compares to the bit.
set_source_files_properties(src/LyN/Particles/particle_volume.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the views' projections (CAM_View3Dto2D 0x48C7A0, CAM_View2Dto3D 0x48C510) and the aim assist's snap vector (0x102B2750 over
# them: the exe's and the DLL's scalar SSE), which tools/aim_snap_golden.py compares to the bit (aim_snap).
set_source_files_properties(src/LyN/Camera/view.cpp src/Rabbids/Weapons/AimingHelp/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the GPU sprites' generation and packs (0xC16A30, 0x4EB7E0: the exe's scalar SSE, no fused multiply-adds).
set_source_files_properties(src/LyN/K3D/GpuSprite/shape_sprite_gen.cpp src/LyN/K3D/GpuSprite/sprite_pack.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And Pilot's navmesh locate, A* and string pull (Pilot/vec4.h: the exe's SSE lanes), docs/formats/nav.md 3.
set_source_files_properties(src/LyN/Pilot/nav_mesh.cpp src/LyN/Pilot/nav_mesh_locate.cpp src/LyN/Pilot/geometry.cpp
                            src/LyN/Pilot/nav_mesh_manager.cpp src/LyN/Pilot/astar_with_fanning.cpp src/LyN/Pilot/pathfinder.cpp src/LyN/Pilot/nav_link_builder.cpp
                            src/LyN/Pilot/nav_link_id.cpp src/LyN/Pilot/edge_link_builder.cpp src/LyN/Pilot/edge_link_geometry.cpp src/LyN/Pilot/nav_mesh_query.cpp
                            src/LyN/Pilot/pathfinder_corners.cpp src/LyN/Navigation/path.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# The gamecode (rabbids::, Rabbids.win32.f.dll) as its own shared library, librabbids.dylib in
# ZOMBI.app's Contents/Frameworks (src/Host/App/zombi_app.cmake), which ZOMBI loads at start-up
# (AiNative/library.h). Its includes reach only src/Abi, src/Gear and
# src/Rabbids (docs/conventions.md, 2); it exports
# rabbids_Library_start and the tools' rabbidsToolsGet.
add_library(rabbids SHARED
  src/Rabbids/Library/library.cpp
  src/Rabbids/Effects/sfx_particule_auto_destroy.cpp
  src/Rabbids/Effects/gfx_light_anim.cpp
  src/Rabbids/Effects/synchronized_blink.cpp
  src/Rabbids/Effects/sfx_material_setup.cpp
  src/Rabbids/Effects/sfx_manager.cpp
  src/Rabbids/Puppet/puppet_effects.cpp
  src/Rabbids/Puppet/puppet_water.cpp
  src/Rabbids/Effects/character_vfx.cpp
  src/Rabbids/Effects/character_vfx_hits.cpp
  src/Rabbids/Effects/character_vfx_cut.cpp
  src/Rabbids/Effects/gore_log.cpp
  src/Rabbids/Library/tools.cpp
  src/Rabbids/Puppet/steering.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_effects.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_idle_variations.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_hand_ik.cpp
  src/Rabbids/Player/HumanPuppetThird/human_puppet_third.cpp
  src/Rabbids/Player/HumanPuppetThird/human_puppet_third_effects.cpp
  src/Rabbids/Player/HumanPuppetThird/human_puppet_third_generic_actions.cpp
  src/Rabbids/Player/HumanPuppetThird/human_puppet_third_ik.cpp
  src/Rabbids/Puppet/puppet_actions.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_shakes.cpp
  src/Rabbids/Player/PlayableActor/playable_actor.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_flash_light.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_blood.cpp
  src/Rabbids/Camera/cam_base_camera.cpp
  src/Rabbids/Camera/cam_cinematic_camera.cpp
  src/Rabbids/Camera/cam_playable_actor_camera.cpp
  src/Rabbids/Camera/cam_playable_actor_camera_modes.cpp
  src/Rabbids/Camera/cam_playable_actor_camera_third.cpp
  src/Rabbids/Camera/cam_playable_actor_camera_collision.cpp
  src/Rabbids/Camera/cam_playable_actor_camera_custom.cpp
  src/Rabbids/Camera/cam_mode_params.cpp
  src/Rabbids/Player/PlayerManager/player_manager.cpp
  src/Rabbids/Player/PlayerManager/player_manager_pad.cpp
  src/Rabbids/Player/PlayerManager/player_drc_level.cpp
  src/Rabbids/Player/PlayerManager/player_items_seen.cpp
  src/Rabbids/Player/PlayerManager/player_manager_item_discovery.cpp
  src/Rabbids/Player/PlayerManager/player_cameras.cpp
  src/Rabbids/Player/pad_rumble.cpp
  src/Rabbids/Player/PlayerManager/player_manager_keys.cpp
  src/Rabbids/Player/PlayerManager/player_manager_touch.cpp
  src/Rabbids/Player/PlayerManager/player_manager_minimap.cpp
  src/Rabbids/Managers/characters_cycling_manager.cpp
  src/Rabbids/Audio/Sound/sound_bank_object.cpp
  src/Rabbids/Audio/Sound/sound_kit_player.cpp
  src/Rabbids/Audio/Sound/sound_action.cpp
  src/Rabbids/Managers/gmat_manager.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_footsteps.cpp
  src/Rabbids/Puppet/puppet_signals.cpp
  src/Rabbids/Puppet/puppet_ragdoll.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_landing.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_breath.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_explore.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_behaviours.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_weapon.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_reload.cpp
  src/Rabbids/Player/PlayerController/player_controller.cpp
  src/Rabbids/Player/PlayerController/player_controller_look.cpp
  src/Rabbids/Library/state_machine.cpp
  src/Rabbids/Behaviours/behaviour_manager.cpp
  src/Rabbids/Behaviours/behaviour_table.cpp
  src/Rabbids/Behaviours/Player/behaviour_arms.cpp
  src/Rabbids/Behaviours/Player/behaviour_arms_aim.cpp
  src/Rabbids/Behaviours/Player/behaviour_forced_move.cpp
  src/Rabbids/Behaviours/Player/behaviour_walk.cpp
  src/Rabbids/Behaviours/Player/behaviour_stand_still.cpp
  src/Rabbids/Behaviours/Player/behaviour_uturn.cpp
  src/Rabbids/Behaviours/Player/behaviour_run.cpp
  src/Rabbids/Behaviours/Player/behaviour_stamina_refill.cpp
  src/Rabbids/Behaviours/Player/behaviour_after_raise.cpp
  src/Rabbids/Behaviours/Player/behaviour_backpack.cpp
  src/Rabbids/Behaviours/Player/behaviour_fatal_fall.cpp
  src/Rabbids/Behaviours/Player/behaviour_deep_water.cpp
  src/Rabbids/Behaviours/Player/behaviour_scanner.cpp
  src/Rabbids/Behaviours/Player/behaviour_mounted_weapon.cpp
  src/Rabbids/Behaviours/Player/behaviour_interaction.cpp
  src/Rabbids/Behaviours/Player/behaviour_crouch_in.cpp
  src/Rabbids/Behaviours/Player/behaviour_crouched.cpp
  src/Rabbids/Behaviours/Player/behaviour_obstacle.cpp
  src/Rabbids/Entity/entity_command.cpp
  src/Rabbids/Puppet/generic_action_map.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_generic_actions.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_crouch.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_recoil.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_arms.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_interaction.cpp
  src/Rabbids/Managers/ai_director.cpp
  src/Rabbids/Managers/ai_manager.cpp
  src/Rabbids/Managers/weather_manager.cpp
  src/Rabbids/Managers/outgame_manager.cpp
  src/Rabbids/Flow/basic_global.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/main_menu_launcher.cpp
  src/Rabbids/Flow/cheat_modes.cpp
  src/Rabbids/Flow/cheat_gate.cpp
  src/Rabbids/Flow/GameFlow/game_flow_debug_pause.cpp
  src/Rabbids/UserInterface/Menus/Developer/debug_text.cpp
  src/Rabbids/UserInterface/Menus/Developer/debug_input.cpp
  src/Rabbids/UserInterface/Menus/Developer/developer_menus.cpp
  src/Rabbids/UserInterface/Menus/Developer/debug_menu.cpp
  src/Rabbids/UserInterface/Menus/Developer/cheat_menu.cpp
  src/Rabbids/Gameplay/Interactive/interactive_objects_manager.cpp
  src/Rabbids/Gameplay/Interactive/interactive_objects.cpp
  src/Rabbids/Gameplay/Mover/ai_mover.cpp
  src/Rabbids/Audio/Sondra/sondra.cpp
  src/Rabbids/Audio/Sondra/sondra_aim.cpp
  src/Rabbids/Gameplay/Interactive/interactive_template.cpp
  src/Rabbids/Gameplay/Traversal/crouch_area.cpp
  src/Rabbids/Gameplay/Props/check_point.cpp
  src/Rabbids/Gameplay/Traversal/obstacle_low.cpp
  src/Rabbids/Gameplay/Traversal/slide_area.cpp
  src/Rabbids/Behaviours/Player/behaviour_slide.cpp
  src/Rabbids/Gameplay/Interactive/interactive_callback.cpp
  src/Rabbids/Gameplay/Traversal/ladder.cpp
  src/Rabbids/Behaviours/Player/behaviour_ladder.cpp
  src/Rabbids/Behaviours/Player/behaviour_commode.cpp
  src/Rabbids/Behaviours/Player/behaviour_sleep.cpp
  src/Rabbids/Library/string_struct.cpp
  src/Rabbids/UserInterface/Hud/hud.cpp
  src/Rabbids/UserInterface/Hud/hud_recap.cpp
  src/Rabbids/UserInterface/Hud/hud_reset.cpp
  src/Rabbids/UserInterface/Hud/hud_cctv_log.cpp
  src/Rabbids/UserInterface/Hud/hud_gamertag.cpp
  src/Rabbids/UserInterface/Hud/hud_loot_log.cpp
  src/Rabbids/UserInterface/Hud/hud_bag_item.cpp
  src/Rabbids/UserInterface/Hud/hud_drc.cpp
  src/Rabbids/UserInterface/Hud/hud_drc_scanner.cpp
  src/Rabbids/UserInterface/Hud/hud_drc_minimap.cpp
  src/Rabbids/UserInterface/Hud/hud_element.cpp
  src/Rabbids/UserInterface/Hud/hud_crosshair.cpp
  src/Rabbids/UserInterface/Hud/hud_hit_screen.cpp
  src/Rabbids/UserInterface/Hud/string_format.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_hud.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_reset.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_crosshair.cpp
  src/Rabbids/Weapons/weapon_stats.cpp
  src/Rabbids/Weapons/weapon_perk_for_upgrade.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_perks.cpp
  src/Rabbids/Managers/game_manager.cpp
  src/Rabbids/Managers/game_manager_scanner.cpp
  src/Rabbids/Managers/game_manager_prohibited_zones.cpp
  src/Rabbids/Gameplay/Props/prohibited_player_zombie.cpp
  src/Rabbids/Managers/game_manager_markers.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_jamming.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_macro_map.cpp
  src/Rabbids/Managers/game_manager_shortcuts.cpp
  src/Rabbids/Managers/game_manager_weapons.cpp
  src/Rabbids/Flow/universe.cpp
  src/Rabbids/Flow/GameFlow/game_flow.cpp
  src/Rabbids/Flow/GameFlow/game_flow_front.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/main_menu.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/main_menu_loading.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/main_menu_options.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/main_menu_slots.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/menu_input.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/menu_list.cpp
  src/Rabbids/Flow/GameFlow/game_flow_players.cpp
  src/Rabbids/Flow/GameFlow/game_flow_session.cpp
  src/Rabbids/Flow/GameFlow/game_flow_death.cpp
    src/Rabbids/Flow/GameFlow/game_flow_credits.cpp
    src/Rabbids/Flow/GameFlow/game_flow_ending.cpp
  src/Rabbids/Flow/GameFlow/game_flow_rebirth_rules.cpp
  src/Rabbids/Flow/GameFlow/game_flow_level.cpp
  src/Rabbids/Flow/flow_log.cpp
  src/Rabbids/Flow/Loading/loading_manager.cpp
  src/Rabbids/Save/SaveManager/save_manager.cpp
  src/Rabbids/Save/SaveManager/save_manager_options.cpp
  src/Rabbids/Save/SaveManager/save_manager_player.cpp
  src/Rabbids/Save/SaveManager/save_manager_world.cpp
  src/Rabbids/Save/SaveManager/save_manager_records.cpp
  src/Rabbids/Save/SaveManager/save_record_nodes.cpp
  src/Rabbids/Save/SaveManager/save_manager_operations.cpp
  src/Rabbids/Save/Records/record_constructors.cpp
  src/Rabbids/Save/Records/record_read.cpp
  src/Rabbids/Save/Records/records_options.cpp
  src/Rabbids/Save/Records/records_profile.cpp
  src/Rabbids/Save/Records/records_world.cpp
  src/Rabbids/Flow/player_zombie_spawner.cpp
  src/Rabbids/Flow/key_by_mission.cpp
  src/Rabbids/Flow/map_overwriter.cpp
  src/Rabbids/Flow/Loading/synchro_loading.cpp
  src/Rabbids/Flow/Loading/shortcut_loading.cpp
  src/Rabbids/Flow/Loading/dyn_loading.cpp
  src/Rabbids/Managers/level_manager.cpp
  src/Rabbids/Triggers/trigger.cpp
  src/Rabbids/Triggers/methods.cpp
  src/Rabbids/Triggers/trigger_exec.cpp
  src/Rabbids/Triggers/trigger_exec_objects.cpp
  src/Rabbids/Triggers/trigger_exec_dialog.cpp
  src/Rabbids/Triggers/trigger_exec_events.cpp
  src/Rabbids/Triggers/trigger_exec_display_text.cpp
  src/Rabbids/Triggers/trigger_exec_rebirth.cpp
  src/Rabbids/Triggers/trigger_test.cpp
  src/Rabbids/Triggers/trigger_test_dialog.cpp
  src/Rabbids/Triggers/trigger_test_sound.cpp
  src/Rabbids/Triggers/trigger_test_actors.cpp
  src/Rabbids/Triggers/trigger_test_spawners.cpp
  src/Rabbids/Triggers/trigger_test_scanner.cpp
  src/Rabbids/Triggers/trigger_test_drc.cpp
  src/Rabbids/UserInterface/Dialogue/dialog.cpp
  src/Rabbids/Managers/tutorial_manager.cpp
  src/Rabbids/UserInterface/Dialogue/dialog_manager.cpp
  src/Rabbids/UserInterface/Dialogue/dialog_manager_line.cpp
  src/Rabbids/UserInterface/Dialogue/dialog_manager_subtitles.cpp
  src/Rabbids/UserInterface/Hud/hud_subtitle.cpp
  src/Rabbids/Triggers/trigger_test_objects.cpp
  src/Rabbids/Triggers/sequencer_ld.cpp
  src/Rabbids/Gameplay/Traversal/section_ld.cpp
  src/Rabbids/Gameplay/Traversal/section_ld_methods.cpp
  src/Rabbids/Gameplay/Traversal/section_ld_path.cpp
  src/Rabbids/Triggers/activator_event.cpp
  src/Rabbids/Player/PlayerManager/player_manager_cinematic.cpp
  src/Rabbids/Triggers/trigger_exec_missions.cpp
  src/Rabbids/Triggers/trigger_exec_inventory.cpp
  src/Rabbids/Triggers/trigger_exec_player.cpp
  src/Rabbids/Triggers/trigger_exec_zombies.cpp
  src/Rabbids/Triggers/trigger_exec_physics.cpp
  src/Rabbids/Triggers/trigger_exec_scanner.cpp
  src/Rabbids/Triggers/trigger_exec_minimap.cpp
  src/Rabbids/Triggers/trigger_exec_shortcuts.cpp
  src/Rabbids/Triggers/trigger_exec_score.cpp
  src/Rabbids/Triggers/trigger_test_missions.cpp
  src/Rabbids/Triggers/trigger_test_inventory.cpp
  src/Rabbids/Triggers/trigger_test_door_picking.cpp
  src/Rabbids/Triggers/trigger_exec_paf.cpp
  src/Rabbids/Flow/Missions/mission.cpp
  src/Rabbids/Flow/Missions/mission_manager.cpp
  src/Rabbids/Flow/Missions/mission_display.cpp
  src/Rabbids/Managers/game_manager_items.cpp
  src/Rabbids/UserInterface/Hud/fire_localizer.cpp
  src/Rabbids/UserInterface/Hud/fire_manager.cpp
  src/Rabbids/Managers/shape_manager.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_lower_body.cpp
  src/Rabbids/Entity/entity.cpp
  src/Rabbids/Entity/actor.cpp
  src/Rabbids/Entity/actor_damage.cpp
  src/Rabbids/Entity/actor_ground_material.cpp
  src/Rabbids/Entity/actor_fall.cpp
  src/Rabbids/Entity/actor_burn.cpp
  src/Rabbids/Entity/actor_corpse.cpp
  src/Rabbids/Weapons/paf.cpp
  src/Rabbids/Effects/mat_anim_group.cpp
  src/Rabbids/Managers/shape_manager_channels.cpp
  src/Rabbids/Behaviours/behaviour_action.cpp
  src/Rabbids/Behaviours/behaviour_hit.cpp
  src/Rabbids/Behaviours/behaviour_hit_surface.cpp
  src/Rabbids/Behaviours/behaviour_hit_landing.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_fall.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_hit_reaction.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_hit_reaction_ragdoll.cpp
  src/Rabbids/Puppet/hit_action_map.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_finish_him_freeze.cpp
  src/Rabbids/Behaviours/Player/behaviour_finish_him.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller_finish_him.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_finish_him.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_loot.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_push.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_specials.cpp
  src/Rabbids/Behaviours/Player/behaviour_player_hit.cpp
  src/Rabbids/Behaviours/Player/behaviour_player_hit_explosion.cpp
  src/Rabbids/Behaviours/behaviour_death.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_prepare_attack.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_punch.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_wait_upright.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_grab.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_environment_grab.cpp
  src/Rabbids/Behaviours/behaviour_paired_action.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_paired_bunny.cpp
  src/Rabbids/Behaviours/Player/behaviour_paired_player.cpp
  src/Rabbids/Behaviours/Player/behaviour_player_action.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_attacked.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_health.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_burn.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_damage.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_burn.cpp
  src/Rabbids/Weapons/attack_type.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_trap.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_disposable.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_hand_to_hand.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_hand_to_hand_sweeps.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_press_hits.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_reload.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_puppets.cpp
  src/Rabbids/Weapons/Weapon_Entity/weapon_entity_special_reload.cpp
  src/Rabbids/Weapons/Projectiles/projectile_base.cpp
  src/Rabbids/Weapons/Projectiles/projectile_ray.cpp
  src/Rabbids/Weapons/Projectiles/projectile_arrow.cpp
  src/Rabbids/Weapons/Projectiles/effect_base.cpp
  src/Rabbids/Weapons/Projectiles/effect_bullet_impact.cpp
  src/Rabbids/Weapons/weapon_puppet.cpp
  src/Rabbids/Weapons/weapon_puppet_idle.cpp
  src/Rabbids/Weapons/weapon_puppet_cartridges.cpp
  src/Rabbids/Behaviours/Player/behaviour_aim.cpp
  src/Rabbids/Behaviours/Player/behaviour_shoot.cpp
  src/Rabbids/Behaviours/Player/behaviour_shoot_release.cpp
  src/Rabbids/Behaviours/Player/behaviour_melee_attack.cpp
  src/Rabbids/Behaviours/Player/behaviour_push.cpp
  src/Rabbids/Behaviours/Player/behaviour_refire.cpp
  src/Rabbids/Behaviours/Player/behaviour_reload.cpp
  src/Rabbids/Player/PlayerController/player_controller_weapon.cpp
  src/Rabbids/Entity/actor_detector.cpp
  src/Rabbids/Puppet/puppet.cpp
  src/Rabbids/Puppet/human_puppet.cpp
  src/Rabbids/Library/local_time.cpp
  src/Rabbids/Managers/enum_object_manager.cpp
  src/Rabbids/Managers/enum_list_enum_manager.cpp
  src/Rabbids/Managers/enum_mta_manager.cpp
  src/Rabbids/Managers/enum_color_manager.cpp
  src/Rabbids/Managers/enum_skin_set_manager.cpp
  src/Rabbids/Managers/enum_textile_set_manager.cpp
  src/Rabbids/Managers/material_association_manager.cpp
  src/Rabbids/Gameplay/Doors/door.cpp
  src/Rabbids/Gameplay/Traversal/crossable_gen.cpp
  src/Rabbids/Gameplay/Traversal/crossable_gen_methods.cpp
  src/Rabbids/Gameplay/Doors/door_states.cpp
  src/Rabbids/Gameplay/Doors/door_methods.cpp
  src/Rabbids/Gameplay/Doors/door_locks.cpp
  src/Rabbids/Gameplay/Doors/door_zombies.cpp
  src/Rabbids/Gameplay/Doors/door_blocker.cpp
  src/Rabbids/Audio/Sound/sound_manager.cpp
  src/Rabbids/Audio/Sound/snd_distance_player.cpp
  src/Rabbids/Audio/Sound/sound_area_for_manager.cpp
  src/Rabbids/Audio/Music/MusicManager.cpp
  src/Rabbids/Audio/Music/MusicPlayer.cpp
  src/Rabbids/Managers/entity_manager.cpp
  src/Rabbids/Managers/enemy_manager.cpp
  src/Rabbids/Managers/enemy_manager_methods.cpp
  src/Rabbids/Zombies/Spawning/zombi_tunning.cpp
  src/Rabbids/Zombies/Spawning/ai_spawner_template.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_player_zombie.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_virucide.cpp
  src/Rabbids/Zombies/Spawning/ai_spawner_template_methods.cpp
  src/Rabbids/Zombies/Horde/ai_horde.cpp
  src/Rabbids/Zombies/Horde/ai_horde_methods.cpp
  src/Rabbids/Zombies/Horde/wave.cpp
  src/Rabbids/Zombies/Horde/enemy_in_wave.cpp
  src/Rabbids/Zombies/Horde/enemy_in_wave_spawn.cpp
  src/Rabbids/Zombies/Horde/enemy_in_wave_filter.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_links.cpp
  src/Rabbids/Zombies/base_enemy_puppet.cpp
  src/Rabbids/Zombies/base_enemy_puppet_look_at.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet_anti_penetration.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet_generic_actions.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet_helmet.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet_super.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet_jammer.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet_stuck.cpp
  src/Rabbids/Zombies/BunnyPuppet/bunny_puppet_effects.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_spitter.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_explosive.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_gamer_tag.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_jammer.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_screamer.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_stuck.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller_spit.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller_teleport.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller_scream.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller_stuck.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_spit.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_teleport.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_scream.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_hit_explosion.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_burn.cpp
  src/Rabbids/Behaviours/behaviour_decay.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_decay.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_difficulty.cpp
  src/Rabbids/Zombies/BunnyActor/bunny_actor_sound.cpp
  src/Rabbids/Effects/character_vfx_decay.cpp
  src/Rabbids/Weapons/Projectiles/projectile_throwing.cpp
  src/Rabbids/Weapons/Projectiles/projectile_sent_from_hand.cpp
  src/Rabbids/Weapons/Projectiles/effect_zone.cpp
  src/Rabbids/Weapons/Projectiles/effect_explosion.cpp
  src/Rabbids/Weapons/Projectiles/effect_explosion_molotov.cpp
  src/Rabbids/Effects/character_vfx_specials.cpp
  src/Rabbids/Effects/character_vfx_burning.cpp
  src/Rabbids/Effects/character_vfx_jammer.cpp
  src/Rabbids/Effects/character_vfx_screamer.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_spit_screen.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_water_screen.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_hit_indicators.cpp
  src/Rabbids/Zombies/compass_rose.cpp
  src/Rabbids/Zombies/obstacle_avoidance.cpp
  src/Rabbids/Puppet/soft_col.cpp
  src/Rabbids/Behaviours/Zombies/bunny_behaviour_table.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller_states.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_play_action.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_generic_action.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_delayed_action.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_path_move.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_path_move_links.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_chase.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_move_and_play.cpp
  src/Rabbids/Behaviours/Zombies/behaviour_scripted_move.cpp
  src/Rabbids/Entity/actor_detector_perception.cpp
  src/Rabbids/Managers/interest_manager.cpp
  src/Rabbids/Weapons/AimingHelp/aiming_help_manager.cpp
  src/Rabbids/Weapons/AimingHelp/aiming_helper.cpp
  src/Rabbids/Weapons/AimingHelp/aiming_helper_sight.cpp
  src/Rabbids/Weapons/AimingHelp/aiming_helper_snap.cpp
  src/Rabbids/Managers/interest_point.cpp
  src/Rabbids/Managers/items_drop_manager.cpp
  src/Rabbids/Managers/ressources_manager.cpp
  src/Rabbids/Managers/achievement_manager.cpp
  src/Rabbids/Managers/score_manager.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_stimuli.cpp
  src/Rabbids/UserInterface/Inventory/inventory.cpp
  src/Rabbids/UserInterface/GamePad/drc_application.cpp
  src/Rabbids/UserInterface/GamePad/drc_application_icons.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_add.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_load.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_loot.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_methods.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_naked.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_screen.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_icons.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_keys.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_drag.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_use.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_throwables.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon_animation.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon_camera.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon_control.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon_effects.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon_fire.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon_hud.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon_look.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/app_aim.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/app_aim_scanner.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/app_aim_scanner_hud.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/app_aim_scan.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/app_aim_scan_target.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/app_aim_view.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/app_inventory_remove.cpp
  src/Rabbids/UserInterface/GamePad/app_slider.cpp
  src/Rabbids/UserInterface/GamePad/DoorPicking/app_door_picking.cpp
  src/Rabbids/UserInterface/GamePad/DoorPicking/app_door_picking_input.cpp
  src/Rabbids/UserInterface/GamePad/Digicode/app_digicode.cpp
  src/Rabbids/UserInterface/GamePad/Digicode/app_digicode_input.cpp
  src/Rabbids/UserInterface/GamePad/app_mashing.cpp
  src/Rabbids/UserInterface/GamePad/Cctv/app_cctv.cpp
  src/Rabbids/UserInterface/GamePad/app_quest_items.cpp
  src/Rabbids/UserInterface/GamePad/app_character_id.cpp
  src/Rabbids/UserInterface/GamePad/app_weapon_level.cpp
  src/Rabbids/UserInterface/GamePad/Workbench/app_workbench.cpp
  src/Rabbids/UserInterface/GamePad/Workbench/app_workbench_perks.cpp
  src/Rabbids/UserInterface/GamePad/Workbench/app_workbench_carousel.cpp
  src/Rabbids/UserInterface/GamePad/app_quest_items_screen.cpp
  src/Rabbids/UserInterface/GamePad/MissionRecap/mission_recap.cpp
  src/Rabbids/UserInterface/GamePad/MissionRecap/mission_recap_list.cpp
  src/Rabbids/UserInterface/GamePad/MissionRecap/mission_recap_update.cpp
  src/Rabbids/UserInterface/GamePad/Notebook/app_notebook.cpp
  src/Rabbids/UserInterface/GamePad/Notebook/app_notebook_screen.cpp
  src/Rabbids/UserInterface/GamePad/Notebook/app_notebook_update.cpp
  src/Rabbids/UserInterface/GamePad/GameManual/app_game_manual.cpp
  src/Rabbids/UserInterface/GamePad/GameManual/app_game_manual_screen.cpp
  src/Rabbids/UserInterface/GamePad/GameManual/app_game_manual_update.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_life.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_screen.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_input.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_save.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_camera.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_dangers.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_doors.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_exits.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_floors.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_icons.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_markers.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_sonar.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/minimap_trust.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/app_macro_map_methods.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_methods.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_touch.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_carousel.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_scanner.cpp
  src/Rabbids/Gameplay/Props/cctv_office.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_type.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_result.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_mark.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_marker.cpp
  src/Rabbids/Gameplay/Scanner/minimap_objective.cpp
  src/Rabbids/Gameplay/MiniMap/nav_geometry_ghost.cpp
  src/Rabbids/Gameplay/MiniMap/minimap_sector.cpp
  src/Rabbids/Gameplay/MiniMap/minimap_danger.cpp
  src/Rabbids/Gameplay/Hazards/c4_wall.cpp
  src/Rabbids/Gameplay/Props/torch_light.cpp
  src/Rabbids/Gameplay/Raven/gpe_raven.cpp
  src/Rabbids/Gameplay/Raven/gpe_raven_damage.cpp
  src/Rabbids/Gameplay/Raven/gpe_raven_fall.cpp
  src/Rabbids/Gameplay/Raven/gpe_raven_pickup.cpp
  src/Rabbids/Gameplay/MountedWeapon/mounted_weapon_target.cpp
  src/Rabbids/Gameplay/MountedWeapon/mounted_weapon.cpp
  src/Rabbids/Gameplay/MountedWeapon/mounted_weapon_heat.cpp
  src/Rabbids/Gameplay/MiniMap/minimap_area_text.cpp
  src/Rabbids/Gameplay/MiniMap/sonar_actor.cpp
  src/Rabbids/Gameplay/MiniMap/sonar_actor_mdl.cpp
  src/Rabbids/Managers/viewport_manager.cpp
  src/Rabbids/Managers/viewport_manager_layout.cpp
  src/Rabbids/Managers/viewport_manager_display.cpp
  src/Rabbids/Gameplay/Props/pickable_object.cpp
  src/Rabbids/Gameplay/Hazards/trap.cpp
  src/Rabbids/Gameplay/Hazards/zone_paf.cpp
  src/Rabbids/Gameplay/Hazards/ai_paffable.cpp
  src/Rabbids/Gameplay/Props/radar_jammer.cpp
  src/Rabbids/Gameplay/Hazards/destructible.cpp
  src/Rabbids/Gameplay/Hazards/mine_trap.cpp
  src/Rabbids/Gameplay/Interactive/interactive_bed.cpp
  src/Rabbids/Gameplay/Props/workbench.cpp
  src/Rabbids/Gameplay/Loot/ai_interactive_object_callback.cpp
  src/Rabbids/Gameplay/Loot/ai_interactive_object_callback_parts.cpp
  src/Rabbids/Gameplay/Loot/ai_interactive_object_callback_use.cpp
  src/Rabbids/Gameplay/Loot/loot_trace.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_loot_trace.cpp
  src/Rabbids/Gameplay/Props/ressource_spawner.cpp
  src/Rabbids/Gameplay/Props/hub_cctv.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_inventory.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_drop.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_puppets.cpp
  src/Rabbids/Behaviours/Player/behaviour_weapon_switch.cpp
  src/Rabbids/Behaviours/Player/behaviour_weapon_current.cpp
  src/Rabbids/Behaviours/Player/behaviour_weapon_clear.cpp
)
target_include_directories(rabbids PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(rabbids PRIVATE zd_reflx zd_core)
# Only the two exports are visible: the base code linked in stays the library's own.
set_target_properties(rabbids zd_reflx zd_core PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
# The torch's placement, the ground ray and the footsteps, landing, first move and breath follow the DLL's SSE
# arithmetic (Rabbids/Math/matrix.h): no fused multiply-adds
set_source_files_properties(src/Rabbids/Player/PlayableActor/playable_actor_flash_light.cpp src/Rabbids/Puppet/puppet_actions.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_blood.cpp
                            src/Rabbids/Managers/gmat_manager.cpp src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_footsteps.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_landing.cpp src/Rabbids/Behaviours/Player/behaviour_walk.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_hit_indicators.cpp src/Rabbids/Player/PlayableActor/playable_actor_shakes.cpp
                            src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_idle_variations.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_breath.cpp src/Rabbids/Player/PlayableActor/playable_actor_interaction.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_explore.cpp src/Rabbids/Entity/entity_command.cpp
                            src/Rabbids/Behaviours/Player/behaviour_crouch_in.cpp src/Rabbids/Behaviours/Player/behaviour_obstacle.cpp
                            src/Rabbids/Behaviours/Player/behaviour_stand_still.cpp src/Rabbids/Behaviours/Player/behaviour_uturn.cpp
                            src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_crouch.cpp
                            src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_recoil.cpp src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_arms.cpp
                            src/Rabbids/Gameplay/Interactive/interactive_objects_manager.cpp src/Rabbids/Gameplay/Interactive/interactive_template.cpp
                            src/Rabbids/Gameplay/Traversal/crouch_area.cpp src/Rabbids/Gameplay/Traversal/obstacle_low.cpp
                            src/Rabbids/Gameplay/Traversal/slide_area.cpp src/Rabbids/Behaviours/Player/behaviour_slide.cpp
                            src/Rabbids/Gameplay/Interactive/interactive_callback.cpp src/Rabbids/Gameplay/Traversal/ladder.cpp src/Rabbids/Behaviours/Player/behaviour_ladder.cpp
                            src/Rabbids/Gameplay/Doors/door.cpp src/Rabbids/Gameplay/Doors/door_states.cpp src/Rabbids/Entity/entity.cpp src/Rabbids/Gameplay/Traversal/crossable_gen.cpp
                            src/Rabbids/Gameplay/Doors/door_zombies.cpp src/Rabbids/Behaviours/Zombies/behaviour_path_move_links.cpp
                            src/Rabbids/Gameplay/Doors/door_blocker.cpp src/Rabbids/Behaviours/Player/behaviour_commode.cpp
                            src/Rabbids/Managers/enum_object_manager.cpp src/Rabbids/Managers/enum_list_enum_manager.cpp
                            src/Rabbids/Managers/shape_manager.cpp src/Rabbids/Zombies/Spawning/ai_spawner_template.cpp src/Rabbids/Zombies/Horde/enemy_in_wave_spawn.cpp
                            src/Rabbids/Zombies/BunnyActor/bunny_actor.cpp src/Rabbids/Zombies/base_enemy_puppet.cpp src/Rabbids/Zombies/base_enemy_puppet_look_at.cpp src/Rabbids/Zombies/BunnyPuppet/bunny_puppet.cpp
                            src/Rabbids/Zombies/compass_rose.cpp src/Rabbids/Zombies/obstacle_avoidance.cpp src/Rabbids/Puppet/soft_col.cpp
                            src/Rabbids/Managers/enemy_manager.cpp src/Rabbids/Entity/actor.cpp src/Rabbids/Entity/actor_detector.cpp
                            src/Rabbids/Zombies/BunnyController/bunny_controller.cpp src/Rabbids/Zombies/BunnyController/bunny_controller_states.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_path_move.cpp src/Rabbids/Behaviours/Zombies/behaviour_chase.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_move_and_play.cpp src/Rabbids/Behaviours/Zombies/behaviour_scripted_move.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_generic_action.cpp src/Rabbids/Entity/actor_detector_perception.cpp
                            src/Rabbids/Managers/interest_manager.cpp src/Rabbids/Managers/items_drop_manager.cpp
                            src/Rabbids/Managers/ressources_manager.cpp src/Rabbids/Gameplay/Props/ressource_spawner.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_stimuli.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_prepare_attack.cpp src/Rabbids/Behaviours/Zombies/behaviour_punch.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_grab.cpp src/Rabbids/Behaviours/behaviour_paired_action.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_paired_bunny.cpp src/Rabbids/Behaviours/Player/behaviour_paired_player.cpp
                            src/Rabbids/Camera/cam_base_camera.cpp src/Rabbids/Camera/cam_playable_actor_camera.cpp
                            src/Rabbids/Camera/cam_playable_actor_camera_modes.cpp src/Rabbids/Managers/viewport_manager.cpp
                            src/Rabbids/Camera/cam_playable_actor_camera_third.cpp src/Rabbids/Camera/cam_playable_actor_camera_collision.cpp
                            src/Rabbids/Camera/cam_playable_actor_camera_custom.cpp
                            src/Rabbids/Puppet/human_puppet.cpp
                            src/Rabbids/Puppet/puppet_effects.cpp src/Rabbids/Puppet/puppet_water.cpp src/Rabbids/Effects/sfx_particule_auto_destroy.cpp
                            src/Rabbids/Effects/sfx_manager.cpp src/Rabbids/Audio/Sound/sound_manager.cpp
                            src/Rabbids/Effects/character_vfx.cpp src/Rabbids/Effects/character_vfx_hits.cpp src/Rabbids/Effects/character_vfx_cut.cpp
                            src/Rabbids/Weapons/weapon_puppet_cartridges.cpp
                            src/Rabbids/Player/HumanPuppetThird/human_puppet_third_ik.cpp
                            src/Rabbids/Audio/Sondra/sondra_aim.cpp
                            src/Rabbids/Player/PlayerController/player_controller_look.cpp
                            src/Rabbids/Weapons/AimingHelp/aiming_help_manager.cpp src/Rabbids/Weapons/AimingHelp/aiming_helper.cpp
                            src/Rabbids/Weapons/AimingHelp/aiming_helper_sight.cpp src/Rabbids/Weapons/AimingHelp/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# What ZOMBI's window and its headless mode share to run the player: the gamecode library loaded
# and driven through the engine, and the scripted input.
add_library(zd_play STATIC src/Host/Tools/Play/aim_snap_check.cpp src/Host/Tools/Play/kit_triggers.cpp src/Host/Tools/Play/player_session.cpp src/Host/Tools/Play/player_session_level.cpp src/Host/Tools/Play/input_script.cpp src/Host/Tools/Play/motion_listing.cpp src/Host/Tools/Play/navigation_listing.cpp)
target_link_libraries(zd_play PUBLIC zd_engine PRIVATE zd_reflx)
add_dependencies(zd_play rabbids)

# The dev-only command-line tools for checking the engine against the Python tools: built next to
# the build directory's ffmpeg/lib, never part of ZOMBI.app.
add_executable(zd_dump src/Host/Tools/Dump/dump.cpp src/Host/Tools/Dump/edge_weights_check.cpp src/Host/Tools/Dump/world_natives_check.cpp src/Host/Tools/Dump/item_spans_check.cpp src/Host/Tools/Dump/save_stream_check.cpp src/Host/Tools/Dump/particle_follow_check.cpp
  src/Host/Tools/Dump/str_timed_check.cpp src/Host/Tools/Dump/render_sort_check.cpp src/Host/Tools/Dump/occluder_check.cpp src/Host/Tools/Dump/particle_volume_check.cpp src/Host/Tools/Dump/view_pointer_check.cpp)
target_link_libraries(zd_dump PRIVATE zd_engine zd_reflx)
add_executable(zd_scene src/Host/Tools/Scene/scene.cpp)
target_link_libraries(zd_scene PRIVATE zd_engine)
add_executable(zd_sound src/Host/Tools/Sound/sound.cpp src/Host/Tools/Sound/sound_mixer_check.cpp src/Host/Tools/Sound/sound_voices_check.cpp)
target_link_libraries(zd_sound PRIVATE zd_engine)
add_executable(zd_physics src/Host/Tools/Physics/physics.cpp src/Host/Tools/Physics/motion_census.cpp src/Host/Tools/Physics/cob_census.cpp src/Host/Tools/Physics/gmat_census.cpp src/Host/Tools/Play/motion_listing.cpp src/Host/Tools/Physics/motion_drop.cpp src/Host/Tools/Physics/motion_chain.cpp src/Host/Tools/Physics/motion_overlap.cpp src/Host/Tools/Physics/motion_pairs.cpp src/Host/Tools/Physics/motion_tribox.cpp src/Host/Tools/Physics/motion_mesh.cpp src/Host/Tools/Physics/motion_ignore.cpp src/Host/Tools/Physics/motion_ignore_census.cpp src/Host/Tools/Physics/geo_ray_check.cpp src/Host/Tools/Physics/motion_ccd.cpp src/Host/Tools/Physics/reaper_check.cpp)
target_link_libraries(zd_physics PRIVATE zd_engine)
add_executable(zd_fire src/Host/Tools/Fire/fire.cpp src/Host/Tools/Fire/fire_tess.cpp src/Host/Tools/Fire/fire_ramp.cpp src/Host/Tools/Fire/fire_number.cpp src/Host/Tools/Fire/fire_matrix.cpp)
target_link_libraries(zd_fire PRIVATE zd_engine)
add_executable(zd_nav src/Host/Tools/Nav/nav.cpp src/Host/Tools/Nav/nav_nmob_check.cpp src/Host/Tools/Nav/nav_edge_check.cpp)
target_link_libraries(zd_nav PRIVATE zd_engine)
add_executable(zd_scr src/Host/Tools/Scr/scr.cpp)
target_link_libraries(zd_scr PRIVATE zd_engine)
add_executable(zd_bink src/Host/Tools/Bink/bink.cpp)
target_link_libraries(zd_bink PRIVATE zd_engine)

# Metal renderer and macOS platform layer. The renderer's files share Renderer::Impl through
# Render/Metal/renderer_impl.h (docs/engine.md, Renderer).
set(ZD_RENDER_SOURCES
  src/Host/Render/Metal/renderer.mm
  src/Host/Render/Metal/device.mm
  src/Host/Render/Metal/resources.mm
  src/Host/Render/Metal/resource_sweep.mm
  src/Host/Render/Metal/video.mm
  src/Host/Render/Metal/scene.mm
  src/Host/Render/Metal/lights.mm
  src/Host/Render/Metal/visual_items.mm
  src/Host/Render/Metal/shadows.mm
  src/Host/Render/Metal/sun.mm
  src/Host/Render/Metal/gbuffer.mm
  src/Host/Render/Metal/forward.mm
  src/Host/Render/Metal/projector_material.mm
  src/Host/Render/Metal/particles.mm
  src/Host/Render/Metal/trails.mm
  src/Host/Render/Metal/gpu_sprites.mm
  src/Host/Render/Metal/texture_projection.mm
  src/Host/Render/Metal/effects.mm
  src/Host/Render/Metal/ldr_bloom.mm
  src/Host/Render/Metal/post_process_mask.mm
  src/Host/Render/Metal/ambient_occlusion.mm
  src/Host/Render/Metal/postprocess.mm
  src/Host/Render/Metal/view_settings.mm
  src/Host/Render/Metal/debug.mm
  src/Host/Render/debug_collision.cpp
  src/Host/Render/Metal/gpu_profiler.mm
  src/Host/Render/Metal/bench_support.mm
  src/Host/Render/Metal/frame_pool.mm
  src/Host/Render/Metal/fire.mm
  src/Host/Render/Metal/encoder_state.mm
  src/Host/Render/Metal/frame_buffers.mm
  src/Host/Render/Metal/str.mm
)
add_library(zd_render STATIC ${ZD_RENDER_SOURCES})
target_link_libraries(zd_render PUBLIC zd_engine "-framework Metal" "-framework CoreGraphics" "-framework ImageIO"
                      "-framework Foundation")
# The platform: SDL3's window, input, frame loop and gamepads (fetched at a pinned release,
# src/Host/Platform/sdl3.cmake), and the CoreAudio output.
include(src/Host/Platform/sdl3.cmake)
add_library(zd_platform STATIC src/Host/Platform/Sdl/app.mm src/Host/Platform/Sdl/keyboard.cpp
            src/Host/Platform/Sdl/gamepad.cpp src/Host/Platform/Sdl/folder_dialog.mm src/Host/Platform/MacOS/audio.cpp)
target_link_libraries(zd_platform PUBLIC zd_engine PRIVATE SDL3::SDL3-static "-framework Metal" "-framework QuartzCore"
                      "-framework CoreGraphics" "-framework AudioToolbox" "-framework CoreAudio")
set_source_files_properties(${ZD_RENDER_SOURCES} src/Host/Platform/Sdl/app.mm src/Host/Platform/Sdl/folder_dialog.mm
                            PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# The game: ZOMBI.app, its window and its headless mode (src/Host/App/zombi_app.cmake). It loads
# the shader libraries from its Contents/Resources/shaders.
include(src/Host/App/zombi_app.cmake)
# The host's modules (app/, platform/, render/, tools/) are included from src/Host.
foreach(target zd_play zd_dump zd_scene zd_sound zd_physics zd_fire zd_nav zd_scr zd_bink zd_render zd_platform)
  target_include_directories(${target} PRIVATE src/Host)
endforeach()
# The status overlay (ZD_OVERLAY) and the text renderer it and the developer features draw with
# (ours, not the game's; docs/engine.md), built into ZOMBI only.
include(src/Host/Overlay/overlay.cmake)
# The retail game's own developer features (ZD_DEBUG): their keys and text in the window.
include(src/Host/DebugFeatures/debugfeatures.cmake)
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
