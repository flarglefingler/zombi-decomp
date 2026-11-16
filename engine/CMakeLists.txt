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
add_library(zd_core STATIC src/Gear/Logging/Log.cpp src/Gear/Math/Random.cpp src/Gear/Logging/Fatal.cpp src/Gear/Logging/DebugSwitches.cpp src/Gear/Logging/DebugSwitchTable.cpp src/Gear/Logging/Trace.cpp src/Gear/Core/PerfReport.cpp)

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
add_library(zd_reflx STATIC src/Rabbids/Reflection/Reflection.cpp)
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
  src/LyN/BigFile/Lzo.cpp
  src/LyN/BigFile/Archive.cpp
  src/LyN/BigFile/ChunkCache.cpp
  src/LyN/BigFile/OpenFiles.cpp
  src/LyN/Resource/ResourceContainer.cpp
  src/LyN/Reflection/NodeStream.cpp
  src/LyN/Reflection/IdentifiableServices.cpp
  src/LyN/Bink/BinkStream.cpp
  src/LyN/Bink/Binkw32.cpp
  src/LyN/Bink/BinkPlayer.cpp
  src/LyN/BootEnvironment/boot_sequence.cpp
  src/LyN/BootEnvironment/implementation.cpp
  src/LyN/AiNative/Instance.cpp
  src/LyN/AiNative/reflection_files.cpp
  src/LyN/AiNative/config.cpp
  src/LyN/AiNative/AiNativeModifier.cpp
  src/LyN/AiNative/ClassRegistrator.cpp
  src/LyN/AiNative/curves.cpp
  src/LyN/AiNative/Engine.cpp
  src/LyN/AiNative/function_table.cpp
  src/LyN/AiNative/interface_registry.cpp
  src/LyN/AiNative/library.cpp
  src/LyN/AiNative/universe.cpp
  src/LyN/EdgeAnimation/AnimationTrackList.cpp
  src/LyN/EdgeAnimation/EdgeSkeleton.cpp
  src/LyN/EdgeAnimation/EdgeAnimation.cpp
  src/LyN/EdgeAnimation/Blend.cpp
  src/LyN/Actions/Action.cpp
  src/LyN/Actions/ActionKit.cpp
  src/LyN/Actions/Tree/Node.cpp
  src/LyN/Actions/Tree/NodeAction.cpp
  src/LyN/Actions/Tree/NodeItem.cpp
  src/LyN/Actions/Tree/NodeAnim.cpp
  src/LyN/Actions/Tree/NodeMix.cpp
  src/LyN/Actions/Tree/NodeBlend.cpp
  src/LyN/Actions/Tree/Tree.cpp
  src/LyN/Actions/ActionModifier.cpp
  src/LyN/Actions/SignalSounds.cpp
  src/LyN/Actions/ActionNatives.cpp
  src/LyN/Actions/CurSignals.cpp
  src/LyN/Actions/MagicBox.cpp
  src/LyN/Animation/AnimationModifier.cpp
  src/LyN/Events/TrackList.cpp
  src/LyN/Events/Transport.cpp
  src/LyN/Events/EventModifier.cpp
  src/LyN/Events/EventNatives.cpp
  src/LyN/Events/Tracks/Track.cpp
  src/LyN/Events/Tracks/TracksAnimation.cpp
  src/LyN/Events/Tracks/action.cpp
  src/LyN/Events/Tracks/CameraOrder.cpp
  src/LyN/Events/Tracks/CinematicTrack.cpp
  src/LyN/Events/Tracks/script.cpp
  src/LyN/Events/Tracks/Snapshot.cpp
  src/LyN/Events/Tracks/sound.cpp
  src/LyN/Events/Tracks/parameter.cpp
  src/LyN/Events/Tracks/Transform.cpp
  src/LyN/Events/Tracks/trigger.cpp
  src/LyN/Events/Tracks/video.cpp
  src/LyN/Camera/View.cpp
  src/LyN/Camera/natives.cpp
  src/LyN/Camera/modifier.cpp
  src/LyN/Camera/display_interface.cpp
  src/LyN/Input/Input.cpp
  src/LyN/Input/LastDevice.cpp
  src/LyN/Input/Pad.cpp
  src/LyN/Time/Time.cpp
  src/LyN/UserManager/UserManager.cpp
  src/LyN/Math/Trmatrix.cpp
  src/LyN/Math/matrix.cpp
  src/LyN/Math/matrix_interp.cpp
  src/LyN/Math/vec_angle.cpp
  src/LyN/Math/Wml.cpp
  src/LyN/Math/float.cpp
  src/LyN/Math/float_curve.cpp
  src/LyN/Math/float_math.cpp
  src/LyN/Math/RandomSeed.cpp
  src/LyN/Math/vec_math.cpp
  src/LyN/Math/MathNatives.cpp
  src/LyN/Math/quaternion.cpp
  src/LyN/CollisionObject/Gmat.cpp
  src/LyN/CollisionObject/COB.cpp
  src/LyN/CollisionObject/Reaper.cpp
  src/LyN/CollisionObject/CollisionModifier.cpp
  src/LyN/Dynamics/Dyn.cpp
  src/LyN/Dynamics/DynamicsModifier.cpp
  src/LyN/Dynamics/DynamicsNatives.cpp
  src/LyN/NodeNetwork/modifier.cpp
  src/LyN/NodeNetwork/natives.cpp
  src/LyN/Physics/Queries.cpp
  src/LyN/Physics/CapsuleCast.cpp
  src/LyN/Pilot/nav_mesh.cpp
  src/LyN/Pilot/NavMeshLocate.cpp
  src/LyN/Pilot/Geometry.cpp
  src/LyN/Pilot/NavMeshManager.cpp
  src/LyN/Pilot/AstarNodeHashMap.cpp
  src/LyN/Pilot/AstarOpenList.cpp
  src/LyN/Pilot/AstarWithFanning.cpp
  src/LyN/Pilot/Pathfinder.cpp
  src/LyN/Pilot/PathfinderCorners.cpp
  src/LyN/Pilot/global_nav_links_manager.cpp
  src/LyN/Pilot/nav_link_builder.cpp
  src/LyN/Pilot/nav_link_id.cpp
  src/LyN/Pilot/EdgeLinkBuilder.cpp
  src/LyN/Pilot/EdgeLinkGeometry.cpp
  src/LyN/Pilot/nav_mesh_query.cpp
  src/LyN/Navigation/Implementation.cpp
  src/LyN/Navigation/Path.cpp
  src/LyN/Navigation/EditorImplementation.cpp
  src/LyN/NavigationModifier/NavFile.cpp
  src/LyN/NavigationModifier/NavModifier.cpp
  src/LyN/NavigationModifier/Nmob/nmob.cpp
  src/LyN/NavigationModifier/Nmob/modifier.cpp
  src/LyN/NavigationModifier/Nmob/delayed_placement.cpp
  src/LyN/Pilot/ActorManager.cpp
  src/LyN/Pilot/nav_mesh_frame.cpp
  src/LyN/Motion/MotionSetup/File.cpp
  src/LyN/Motion/collision_group.cpp
  src/LyN/Motion/MotionSetup/MotionSetupModifier.cpp
  src/LyN/Motion/geometry.cpp
  src/LyN/Motion/hit_surface.cpp
  src/LyN/Motion/game_materials.cpp
  src/LyN/Motion/MotionSetup/MotionBody.cpp
  src/LyN/Motion/Joint.cpp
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
  src/LyN/Motion/Extraction.cpp
  src/LyN/MotionLibrary/MotWorld.cpp
  src/LyN/MotionLibrary/Entity.cpp
  src/LyN/MotionLibrary/body.cpp
  src/LyN/MotionLibrary/RigidBody.cpp
  src/LyN/MotionLibrary/Shapes/shape_sphere.cpp
  src/LyN/MotionLibrary/Shapes/shape_box.cpp
  src/LyN/MotionLibrary/Shapes/shape_capsule.cpp
  src/LyN/MotionLibrary/Shapes/ShapeConvex.cpp
  src/LyN/MotionLibrary/Shapes/Convex/Quickhull.cpp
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
  src/LyN/MotionLibrary/Collision/Mpr.cpp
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
  src/LyN/MotionLibrary/Rotation.cpp
  src/LyN/MotionLibrary/Collision/manifold.cpp
  src/LyN/MotionLibrary/Collision/contact_record.cpp
  src/LyN/MotionLibrary/Collision/Broadphase.cpp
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
  src/LyN/MotionLibrary/Joints/JointHinge.cpp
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
  src/LyN/MotionLibrary/Ccd/CcdPass.cpp
  src/LyN/MotionLibrary/Queries/world_overlaps.cpp
  src/LyN/MotionLibrary/Queries/sweep_shapes.cpp
  src/LyN/MotionLibrary/Queries/sweep_mesh.cpp
  src/LyN/CRuntime/Libm.cpp
  src/LyN/CRuntime/Qsort.cpp
  src/LyN/Skeleton/Skeleton.cpp
  src/LyN/Skeleton/SkeletonModifier.cpp
  src/LyN/Skeleton/SkeletonNatives.cpp
  src/LyN/Tables/group.cpp
  src/LyN/Tables/shape.cpp
  src/LyN/Tables/TableModifier.cpp
  src/LyN/Tables/TableNatives.cpp
  src/LyN/Objects/Object.cpp
  src/LyN/Objects/group.cpp
  src/LyN/Objects/group_modifier.cpp
  src/LyN/Texts/TextModifier.cpp
  src/LyN/Texts/DialogTexts.cpp
  src/LyN/Texts/DialogSDK.cpp
  src/LyN/Zones/zone.cpp
  src/LyN/Zones/zone_point.cpp
  src/LyN/Zones/ZoneModifier.cpp
  src/LyN/Zones/ZoneNatives.cpp
  src/LyN/Zones/ZoneWorld.cpp
  src/LyN/Script/ScriptNatives.cpp
  src/LyN/Script/Format.cpp
  src/LyN/Script/Program.cpp
  src/LyN/Script/Evaluator.cpp
  src/LyN/Script/Environment.cpp
  src/LyN/Script/Registry.cpp
  src/LyN/Script/modifier.cpp
  src/LyN/Script/RuleStates.cpp
  src/LyN/Script/ScriptRuntime.cpp
  src/LyN/Script/world_reinit.cpp
  src/LyN/Strings/FontData.cpp
  src/LyN/Strings/StringNatives.cpp
  src/LyN/Strings/Layout.cpp
  src/LyN/Strings/StringSystem.cpp
  src/LyN/Objects/modifier.cpp
  src/LyN/Objects/modifier_header.cpp
  src/LyN/Objects/GameObject.cpp
  src/LyN/Objects/ObjectNatives.cpp
  src/LyN/World/World.cpp
  src/LyN/World/Sector.cpp
  src/LyN/World/WorldGroup.cpp
  src/LyN/World/Objects.cpp
  src/LyN/World/ObjectsCheck.cpp
  src/LyN/World/ObjectLists.cpp
  src/LyN/World/Loading.cpp
  src/LyN/SaveGame/files.cpp
  src/LyN/SaveGame/jobs.cpp
  src/LyN/World/WorldNatives.cpp
  src/LyN/World/WorldCallbacks.cpp
  src/LyN/World/QueryFilters.cpp
  src/LyN/K3D/texture.cpp
  src/LyN/K3D/Material.cpp
  src/LyN/K3D/Visual/visual.cpp
  src/LyN/K3D/Visual/GeometricRay.cpp
  src/LyN/K3D/Curve.cpp
  src/LyN/K3D/natives.cpp
  src/LyN/K3D/display_viewport.cpp
  src/LyN/K3D/lensflare.cpp
  src/LyN/K3D/lensflare_modifier.cpp
  src/LyN/K3D/light.cpp
  src/LyN/K3D/light_modifier.cpp
  src/LyN/K3D/EffectModifier.cpp
  src/LyN/K3D/Trail.cpp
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
  src/LyN/K3D/Visibility.cpp
  src/LyN/K3D/VisibilityInspect.cpp
  src/LyN/K3D/Occluder/hull.cpp
  src/LyN/K3D/Occluder/occluder.cpp
  src/LyN/K3D/Occluder/OccluderNarrow.cpp
  src/LyN/K3D/Occluder/occluder_select.cpp
  src/LyN/K3D/Occluder/occluder_file.cpp
  src/LyN/K3D/Occluder/occlusion_view.cpp
  src/LyN/K3D/render_list.cpp
  src/LyN/K3D/ObjectVolume.cpp
  src/LyN/K3D/Scene.cpp
  src/LyN/K3D/world_visuals.cpp
  src/LyN/K3D/GpuSprite/shape_sprite_gen_file.cpp
  src/LyN/K3D/GpuSprite/shape_sprite_gen.cpp
  src/LyN/K3D/GpuSprite/shape_sprite_gen_modifier.cpp
  src/LyN/K3D/GpuSprite/sprite_pack.cpp
  src/LyN/K3D/GpuSprite/sprite_pack_manager.cpp
  src/LyN/Sound/SLib/Wave.cpp
  src/LyN/Sound/SLib/Set.cpp
  src/LyN/Sound/SLib/Smp.cpp
  src/LyN/Sound/SLib/RandomDraws.cpp
  src/LyN/Sound/SLib/MicroConfig.cpp
  src/LyN/Sound/SLib/MicAngle.cpp
  src/LyN/Sound/SLib/SystemMicro.cpp
  src/LyN/Sound/SLib/SystemObjects.cpp
  src/LyN/Sound/SLib/SystemKeyedProbes.cpp
  src/LyN/Sound/SLib/SystemPropagation.cpp
  src/LyN/Sound/SLib/GainTables.cpp
  src/LyN/Sound/SLib/Smx.cpp
  src/LyN/Sound/SLib/AuxBus.cpp
  src/LyN/Sound/SLib/attenuation.cpp
  src/LyN/Sound/SLib/mix_files.cpp
  src/LyN/Sound/SLib/mix_param_volume.cpp
  src/LyN/Sound/SLib/pan.cpp
  src/LyN/Sound/SLib/Category.cpp
  src/LyN/Sound/SLib/SLibMixer.cpp
  src/LyN/Sound/SLib/Mixer/kernel.cpp
  src/LyN/Sound/SLib/Mixer/Voice.cpp
  src/LyN/Sound/SLib/Mixer/stats.cpp
  src/LyN/Sound/SLib/Reverb.cpp
  src/LyN/Sound/SLib/Echo.cpp
  src/LyN/Sound/SLib/SLibStream.cpp
  src/LyN/Sound/SLib/Propagation.cpp
  src/LyN/Sound/PropagationWorld.cpp
  src/LyN/Sound/SLib/ChainSource.cpp
  src/LyN/Sound/SLib/PlayModes.cpp
  src/LyN/Sound/SLib/SignalTracks.cpp
  src/LyN/Sound/SLib/SLibSystem.cpp
  src/LyN/Sound/Snk/kit.cpp
  src/LyN/Sound/Snk/kit_localizer.cpp
  src/LyN/Sound/Snf/Field.cpp
  src/LyN/Sound/Snf/BindShape.cpp
  src/LyN/Sound/Snf/BindGeometry.cpp
  src/LyN/Sound/Snf/BindProgress.cpp
  src/LyN/Sound/Snf/BindPerimeter.cpp
  src/LyN/Sound/Snf/AreaRay.cpp
  src/LyN/Sound/Snf/LayerUpdate.cpp
  src/LyN/Sound/Snf/GlobalSnf.cpp
  src/LyN/Sound/SoundWorld.cpp
  src/LyN/Sound/SoundWorldInspect.cpp
  src/LyN/Sound/Snk/kit_modifier.cpp
  src/LyN/Sound/SLib/SlibAI.cpp
  src/LyN/Sound/Snk/SnkInterface.cpp
  src/LyN/Sound/Snf/SnfInterface.cpp
  src/LyN/Sound/Snl/Link.cpp
  src/LyN/Sound/Snl/SnlModifier.cpp
  src/LyN/Sound/Snl/SnlInterface.cpp
  src/LyN/Sound/SoundNatives.cpp
  src/LyN/Particles/ParticleSystemDefinition.cpp
  src/LyN/Particles/ParticleEmitterDefinition.cpp
  src/LyN/Particles/ParticleVolume.cpp
  src/LyN/Particles/ParticleSystem.cpp
  src/LyN/Particles/ParticleModifier.cpp
  src/LyN/Particles/ParticleNatives.cpp
  src/LyN/K3D/texture_projector.cpp
  src/LyN/K3D/texture_projector_manager.cpp
  src/LyN/K3D/RenderParamsManager.cpp
  src/LyN/RenderParams/RenderParamsModifier.cpp
  src/LyN/FIRe/Matrix.cpp
  src/LyN/FIRe/ScaleRotation.cpp
  src/LyN/FIRe/Swf/Records.cpp
  src/LyN/FIRe/Swf/Shape.cpp
  src/LyN/FIRe/Swf/MorphShape.cpp
  src/LyN/FIRe/Swf/EditText.cpp
  src/LyN/FIRe/Swf/PlaceObject.cpp
  src/LyN/FIRe/Movie.cpp
  src/LyN/FIRe/Font.cpp
  src/LyN/FIRe/manager_file.cpp
  src/LyN/FIRe/manager.cpp
  src/LyN/FIRe/localizer.cpp
  src/LyN/FIRe/DPSRegistry.cpp
  src/LyN/FIRe/Interface.cpp
  src/LyN/FIRe/DisplayList/DisplayObject.cpp
  src/LyN/FIRe/DisplayList/MovieClip.cpp
  src/LyN/FIRe/DisplayList/TextField.cpp
  src/LyN/FIRe/Tessellator.cpp
  src/LyN/FIRe/GradientRamp.cpp
  src/LyN/FIRe/Fscommand2.cpp
  src/LyN/FIRe/Tessellation/fix16.cpp
  src/LyN/FIRe/Tessellation/scale.cpp
  src/LyN/FIRe/Tessellation/Edge.cpp
  src/LyN/FIRe/Tessellation/Segments.cpp
  src/LyN/FIRe/Tessellation/Sweep.cpp
  src/LyN/FIRe/Tessellation/Strip.cpp
  src/LyN/FIRe/Tessellation/mesh.cpp
  src/LyN/FIRe/Tessellation/trig.cpp
  src/LyN/FIRe/Tessellation/Stroke.cpp
  src/LyN/FIRe/Tessellation/coverage.cpp
  src/LyN/FIRe/Tessellation/ShapePaths.cpp
  src/LyN/FIRe/HtmlText.cpp
  src/LyN/FIRe/TextBreak.cpp
  src/LyN/FIRe/TextLines.cpp
  src/LyN/FIRe/TextLayout.cpp
  src/LyN/FIRe/Draw.cpp
  src/LyN/FIRe/FIRePlayer.cpp
  src/LyN/FIRe/MovieElement.cpp
  src/LyN/FIRe/DebugRun.cpp
  src/LyN/FIRe/ActionScript/Arithmetic.cpp
  src/LyN/FIRe/ActionScript/Conversions.cpp
  src/LyN/FIRe/ActionScript/NumberString.cpp
  src/LyN/FIRe/ActionScript/X87.cpp
  src/LyN/FIRe/ActionScript/Coverage.cpp
  src/LyN/FIRe/ActionScript/Gc.cpp
  src/LyN/FIRe/ActionScript/ActionScriptObject.cpp
  src/LyN/FIRe/ActionScript/ArrayObject.cpp
  src/LyN/FIRe/ActionScript/Function.cpp
  src/LyN/FIRe/ActionScript/Scope.cpp
  src/LyN/FIRe/ActionScript/SuperObject.cpp
  src/LyN/FIRe/ActionScript/Operators.cpp
  src/LyN/FIRe/ActionScript/ActionNames.cpp
  src/LyN/FIRe/ActionScript/Activation.cpp
  src/LyN/FIRe/ActionScript/ActionQueue.cpp
  src/LyN/FIRe/ActionScript/ActionScriptRuntime.cpp
  src/LyN/FIRe/ActionScript/StageObject.cpp
  src/LyN/FIRe/ActionScript/DisplayBounds.cpp
  src/LyN/FIRe/ActionScript/ExtendedEvents.cpp
  src/LyN/FIRe/ActionScript/Intervals.cpp
  src/LyN/FIRe/ActionScript/Tween/Tweens.cpp
  src/LyN/FIRe/ActionScript/Tween/Ease.cpp
  src/LyN/FIRe/ActionScript/TimelineScripts.cpp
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
set_source_files_properties(src/LyN/Math/Trmatrix.cpp src/LyN/Math/Wml.cpp src/LyN/CollisionObject/Gmat.cpp src/LyN/CollisionObject/COB.cpp src/LyN/CollisionObject/Reaper.cpp
                            src/LyN/Dynamics/Dyn.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# So do the animation job (Edge's SSE code), the action tree's timing and the skeleton's matrices
# (docs/formats/animation.md).
set_source_files_properties(src/LyN/EdgeAnimation/EdgeAnimation.cpp src/LyN/EdgeAnimation/Blend.cpp src/LyN/Actions/Tree/NodeAction.cpp src/LyN/Actions/Tree/NodeItem.cpp
                            src/LyN/Actions/Tree/NodeAnim.cpp src/LyN/Actions/Tree/NodeMix.cpp src/LyN/Actions/Tree/NodeBlend.cpp src/LyN/Actions/Tree/Node.cpp
                            src/LyN/Actions/Tree/Tree.cpp src/LyN/Actions/ActionModifier.cpp src/LyN/Actions/CurSignals.cpp src/LyN/Actions/MagicBox.cpp src/LyN/Animation/AnimationModifier.cpp src/LyN/Math/matrix.cpp
                            src/LyN/Math/matrix_interp.cpp src/LyN/Math/vec_angle.cpp src/LyN/Skeleton/SkeletonModifier.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And MOTION: the engine's layer, the library and the CRT's maths they use (docs/formats/motion.md 11.1).
set_source_files_properties(src/LyN/Motion/MotionSetup/MotionBody.cpp src/LyN/Motion/Joint.cpp src/LyN/Motion/MotionSetup/mtn_constraint.cpp src/LyN/Motion/physics.cpp src/LyN/Motion/physics_world.cpp
                            src/LyN/Motion/physics_entity.cpp src/LyN/Motion/physics_body.cpp src/LyN/Motion/zone_repulsive.cpp src/LyN/Motion/zone_door.cpp src/LyN/Motion/zone_floating.cpp src/LyN/Motion/physics_shape.cpp
                            src/LyN/Motion/MotionSetup/effector.cpp src/LyN/Motion/contact_report.cpp src/LyN/Motion/contact_analysis.cpp
                            src/LyN/Motion/Extraction.cpp src/LyN/MotionLibrary/body_contacts.cpp src/LyN/MotionLibrary/body_overlaps.cpp
                            src/LyN/Motion/body_box_query.cpp src/LyN/Motion/physics_body_ignore.cpp
                            src/LyN/MotionLibrary/MotWorld.cpp src/LyN/MotionLibrary/Entity.cpp src/LyN/MotionLibrary/body.cpp src/LyN/MotionLibrary/RigidBody.cpp
                            src/LyN/MotionLibrary/Shapes/shape_sphere.cpp src/LyN/MotionLibrary/Shapes/shape_box.cpp src/LyN/MotionLibrary/Shapes/shape_capsule.cpp
                            src/LyN/MotionLibrary/Shapes/ShapeConvex.cpp src/LyN/MotionLibrary/Shapes/Convex/Quickhull.cpp src/LyN/MotionLibrary/Shapes/Convex/convex_polytope.cpp src/LyN/MotionLibrary/Shapes/Convex/face_planes.cpp src/LyN/MotionLibrary/Shapes/Convex/mass_properties.cpp src/LyN/MotionLibrary/Shapes/Convex/support_map.cpp
                            src/LyN/MotionLibrary/Shapes/shape_mesh.cpp src/LyN/MotionLibrary/Shapes/mesh_data.cpp src/LyN/MotionLibrary/Shapes/mesh_tree.cpp src/LyN/MotionLibrary/Shapes/mesh_tree_walk.cpp src/LyN/CRuntime/Libm.cpp
                            src/LyN/MotionLibrary/Collision/closest_point_triangle.cpp src/LyN/MotionLibrary/Collision/collide_triangle_sphere.cpp
                            src/LyN/MotionLibrary/Collision/collide_triangle_capsule.cpp src/LyN/MotionLibrary/Collision/mesh_patch_filter.cpp
                            src/LyN/MotionLibrary/Collision/collide_mesh_sphere.cpp src/LyN/MotionLibrary/Collision/collide_mesh_capsule.cpp
                            src/LyN/MotionLibrary/Collision/polytope_sat.cpp src/LyN/MotionLibrary/Collision/polytope_contacts.cpp src/LyN/MotionLibrary/Collision/collide_triangle_box.cpp src/LyN/MotionLibrary/Collision/collide_mesh_box.cpp src/LyN/MotionLibrary/Collision/Mpr.cpp src/LyN/MotionLibrary/Collision/polygon_clip.cpp src/LyN/MotionLibrary/Collision/collide_box_box.cpp src/LyN/MotionLibrary/Collision/collide_sphere_box.cpp src/LyN/MotionLibrary/Collision/collide_triangle_hull.cpp src/LyN/MotionLibrary/Collision/box_polytope.cpp src/LyN/MotionLibrary/Collision/collide_mesh_hull.cpp src/LyN/MotionLibrary/Collision/collide_box_hull.cpp src/LyN/MotionLibrary/Collision/collide_hull_hull.cpp
                            src/LyN/MotionLibrary/Collision/gjk_box_segment.cpp src/LyN/MotionLibrary/Collision/collide_box_capsule.cpp
                            src/LyN/MotionLibrary/Collision/collide_sphere_sphere.cpp src/LyN/MotionLibrary/Collision/collide_sphere_capsule.cpp src/LyN/MotionLibrary/Collision/collide_capsule_capsule.cpp
                            src/LyN/MotionLibrary/Collision/gjk_simplex.cpp src/LyN/MotionLibrary/Collision/gjk_hull.cpp
                            src/LyN/MotionLibrary/Collision/polytope_segment.cpp src/LyN/MotionLibrary/Collision/collide_sphere_hull.cpp src/LyN/MotionLibrary/Collision/collide_capsule_hull.cpp
                            src/LyN/MotionLibrary/Collision/collision_dispatcher.cpp src/LyN/MotionLibrary/Rotation.cpp src/LyN/MotionLibrary/Collision/manifold.cpp
                            src/LyN/MotionLibrary/Collision/contact_record.cpp src/LyN/MotionLibrary/Collision/Broadphase.cpp src/LyN/MotionLibrary/Collision/narrowphase.cpp
                            src/LyN/MotionLibrary/Collision/narrowphase_overlaps.cpp src/LyN/MotionLibrary/Collision/overlap_record.cpp src/LyN/MotionLibrary/Collision/overlap_tests.cpp
                            src/LyN/MotionLibrary/Collision/overlap_mesh_box.cpp src/LyN/MotionLibrary/Collision/overlap_mesh_sphere.cpp src/LyN/MotionLibrary/Collision/overlap_triangle_box.cpp
                            src/LyN/MotionLibrary/Solver/island.cpp src/LyN/MotionLibrary/Solver/island_manager.cpp src/LyN/MotionLibrary/Solver/solver_rows.cpp
                            src/LyN/MotionLibrary/Solver/solver_contacts.cpp src/LyN/MotionLibrary/Solver/solver.cpp src/LyN/CRuntime/Qsort.cpp
                            src/LyN/MotionLibrary/Joints/constraint.cpp src/LyN/MotionLibrary/Joints/joint_rows.cpp src/LyN/MotionLibrary/Joints/cone_limit.cpp
                            src/LyN/MotionLibrary/Joints/joint_point_to_point.cpp src/LyN/MotionLibrary/Joints/JointHinge.cpp src/LyN/MotionLibrary/Joints/joint_spherical.cpp
                            src/LyN/MotionLibrary/Queries/ray_near.cpp src/LyN/MotionLibrary/Queries/ray_sphere.cpp src/LyN/MotionLibrary/Queries/ray_box.cpp
                            src/LyN/MotionLibrary/Queries/ray_capsule.cpp src/LyN/MotionLibrary/Queries/ray_hull.cpp src/LyN/MotionLibrary/Queries/ray_mesh.cpp
                            src/LyN/MotionLibrary/Queries/world_query.cpp src/LyN/MotionLibrary/Queries/world_sweeps.cpp
                            src/LyN/MotionLibrary/Queries/contact_query.cpp src/LyN/MotionLibrary/Queries/contact_shapes.cpp src/LyN/MotionLibrary/Queries/contact_round.cpp src/LyN/MotionLibrary/Queries/contact_polytope.cpp src/LyN/MotionLibrary/Queries/contact_mesh.cpp
                            src/LyN/MotionLibrary/Queries/contact_box.cpp src/LyN/MotionLibrary/Queries/box_descriptor.cpp
                            src/LyN/MotionLibrary/Joints/joint_ccd.cpp src/LyN/MotionLibrary/Ccd/CcdPass.cpp
  src/LyN/MotionLibrary/Queries/world_overlaps.cpp
                            src/LyN/MotionLibrary/Queries/sweep_shapes.cpp src/LyN/MotionLibrary/Queries/sweep_mesh.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the occluders (0x4A4820, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0xB72F10, the matrix routines 0x478AA0 ...: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/K3D/Occluder/hull.cpp src/LyN/K3D/Occluder/occluder.cpp src/LyN/K3D/Occluder/OccluderNarrow.cpp src/LyN/K3D/Occluder/occluder_select.cpp src/LyN/K3D/Occluder/occluder_file.cpp src/LyN/K3D/Occluder/occlusion_view.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the skin palette (0x5199A0, K3D/Visual/skin.h), the K3D mesh ray (0x512940, K3D/Visual/GeometricRay.h) and the sound fields' bind shapes (Sound/Snf/BindShape.h).
set_source_files_properties(src/LyN/K3D/Visual/skin.cpp src/LyN/K3D/Visual/GeometricRay.cpp src/LyN/Sound/Snf/BindShape.cpp src/LyN/Sound/Snf/BindGeometry.cpp src/LyN/Sound/Snf/BindProgress.cpp src/LyN/Sound/Snf/BindPerimeter.cpp src/LyN/Sound/Snf/AreaRay.cpp src/LyN/Sound/Snk/kit_localizer.cpp src/LyN/Zones/zone_point.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And SLib's random draws (0x5CA5E0, 0x5EB6F0, 0x5C9510, 0x5F6C10: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/Sound/SLib/RandomDraws.cpp src/LyN/Sound/SLib/GainTables.cpp src/LyN/Sound/SLib/MicAngle.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the event tracks' positions and advance (0x6FF170, 0x791060: scalar SSE; the slaved tracks' step is a difference of two positions).
set_source_files_properties(src/LyN/Events/Transport.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the particle systems' volume (0x538730: the emitters' boxes carried by the elements' transforms; scalar SSE, no fused multiply-adds), which its golden compares to the bit.
set_source_files_properties(src/LyN/Particles/ParticleVolume.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the views' projections (CAM_View3Dto2D 0x48C7A0, CAM_View2Dto3D 0x48C510) and the aim assist's snap vector (0x102B2750 over
# them: the exe's and the DLL's scalar SSE), which tools/aim_snap_golden.py compares to the bit (aim_snap).
set_source_files_properties(src/LyN/Camera/View.cpp src/Rabbids/Weapons/AimingHelp/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the GPU sprites' generation and packs (0xC16A30, 0x4EB7E0: the exe's scalar SSE, no fused multiply-adds).
set_source_files_properties(src/LyN/K3D/GpuSprite/shape_sprite_gen.cpp src/LyN/K3D/GpuSprite/sprite_pack.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And Pilot's navmesh locate, A* and string pull (Pilot/Vec4.h: the exe's SSE lanes), docs/formats/nav.md 3.
set_source_files_properties(src/LyN/Pilot/nav_mesh.cpp src/LyN/Pilot/NavMeshLocate.cpp src/LyN/Pilot/Geometry.cpp
                            src/LyN/Pilot/NavMeshManager.cpp src/LyN/Pilot/AstarWithFanning.cpp src/LyN/Pilot/Pathfinder.cpp src/LyN/Pilot/nav_link_builder.cpp
                            src/LyN/Pilot/nav_link_id.cpp src/LyN/Pilot/EdgeLinkBuilder.cpp src/LyN/Pilot/EdgeLinkGeometry.cpp src/LyN/Pilot/nav_mesh_query.cpp
                            src/LyN/Pilot/PathfinderCorners.cpp src/LyN/Navigation/Path.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# The gamecode (rabbids::, Rabbids.win32.f.dll) as its own shared library, librabbids.dylib in
# ZOMBI.app's Contents/Frameworks (src/Host/App/zombi_app.cmake), which ZOMBI loads at start-up
# (AiNative/library.h). Its includes reach only src/Abi, src/Gear and
# src/Rabbids (docs/conventions.md, 2); it exports
# rabbids_Library_start and the tools' rabbidsToolsGet.
add_library(rabbids SHARED
  src/Rabbids/Library/Library.cpp
  src/Rabbids/Effects/SFX_ParticuleAutoDestroy.cpp
  src/Rabbids/Effects/GFX_LightAnim.cpp
  src/Rabbids/Effects/SynchronizedBlink.cpp
  src/Rabbids/Effects/sfx_material_setup.cpp
  src/Rabbids/Effects/sfx_manager.cpp
  src/Rabbids/Puppet/puppet_effects.cpp
  src/Rabbids/Puppet/puppet_water.cpp
  src/Rabbids/Effects/character_vfx.cpp
  src/Rabbids/Effects/character_vfx_hits.cpp
  src/Rabbids/Effects/character_vfx_cut.cpp
  src/Rabbids/Effects/gore_log.cpp
  src/Rabbids/Inspection/Tools.cpp
  src/Rabbids/Inspection/DoorInspection.cpp
  src/Rabbids/Inspection/EffectInspection.cpp
  src/Rabbids/Inspection/FlowInspection.cpp
  src/Rabbids/Inspection/InterfaceInspection.cpp
  src/Rabbids/Inspection/LootInspection.cpp
  src/Rabbids/Inspection/ObjectInspection.cpp
  src/Rabbids/Inspection/PlayerInspection.cpp
  src/Rabbids/Inspection/ZombieInspection.cpp
  src/Rabbids/TestSupport/FlowTestSupport.cpp
  src/Rabbids/TestSupport/InterfaceTestSupport.cpp
  src/Rabbids/TestSupport/PlayerTestSupport.cpp
  src/Rabbids/TestSupport/ZombieTestSupport.cpp
  src/Rabbids/Puppet/Steering.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_effects.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_idle_variations.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_hand_ik.cpp
  src/Rabbids/Player/HumanPuppetThird/human_puppet_third.cpp
  src/Rabbids/Player/HumanPuppetThird/human_puppet_third_effects.cpp
  src/Rabbids/Player/HumanPuppetThird/human_puppet_third_generic_actions.cpp
  src/Rabbids/Player/HumanPuppetThird/HumanPuppetThirdIK.cpp
  src/Rabbids/Puppet/PuppetActions.cpp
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
  src/Rabbids/Player/PadRumble.cpp
  src/Rabbids/Player/PlayerManager/player_manager_keys.cpp
  src/Rabbids/Player/PlayerManager/player_manager_touch.cpp
  src/Rabbids/Player/PlayerManager/player_manager_minimap.cpp
  src/Rabbids/Managers/CharactersCyclingManager.cpp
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
  src/Rabbids/Player/PlayerController/PlayerController.cpp
  src/Rabbids/Player/PlayerController/PlayerControllerLook.cpp
  src/Rabbids/Library/StateMachine.cpp
  src/Rabbids/Behaviours/BehaviourManager.cpp
  src/Rabbids/Behaviours/BehaviourTable.cpp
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
  src/Rabbids/Entity/EntityCommand.cpp
  src/Rabbids/Puppet/generic_action_map.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_generic_actions.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_crouch.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_recoil.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_arms.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_interaction.cpp
  src/Rabbids/Managers/ai_director.cpp
  src/Rabbids/Managers/ai_manager.cpp
  src/Rabbids/Managers/WeatherManager.cpp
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
  src/Rabbids/Gameplay/Mover/AI_Mover.cpp
  src/Rabbids/Audio/Sondra/sondra.cpp
  src/Rabbids/Audio/Sondra/sondra_aim.cpp
  src/Rabbids/Gameplay/Interactive/InteractiveTemplate.cpp
  src/Rabbids/Gameplay/Traversal/crouch_area.cpp
  src/Rabbids/Gameplay/Props/check_point.cpp
  src/Rabbids/Gameplay/Traversal/obstacle_low.cpp
  src/Rabbids/Gameplay/Traversal/slide_area.cpp
  src/Rabbids/Behaviours/Player/behaviour_slide.cpp
  src/Rabbids/Gameplay/Interactive/InteractiveCallback.cpp
  src/Rabbids/Gameplay/Traversal/ladder.cpp
  src/Rabbids/Behaviours/Player/behaviour_ladder.cpp
  src/Rabbids/Behaviours/Player/behaviour_commode.cpp
  src/Rabbids/Behaviours/Player/behaviour_sleep.cpp
  src/Rabbids/Library/StringStruct.cpp
  src/Rabbids/UserInterface/Hud/hud.cpp
  src/Rabbids/UserInterface/Hud/hud_recap.cpp
  src/Rabbids/UserInterface/Hud/hud_reset.cpp
  src/Rabbids/UserInterface/Hud/hud_cctv_log.cpp
  src/Rabbids/UserInterface/Hud/hud_gamertag.cpp
  src/Rabbids/UserInterface/Hud/hud_loot_log.cpp
  src/Rabbids/UserInterface/Hud/HudBagItem.cpp
  src/Rabbids/UserInterface/Hud/hud_drc.cpp
  src/Rabbids/UserInterface/Hud/hud_drc_scanner.cpp
  src/Rabbids/UserInterface/Hud/hud_drc_minimap.cpp
  src/Rabbids/UserInterface/Hud/hud_element.cpp
  src/Rabbids/UserInterface/Hud/HudCrosshair.cpp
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
  src/Rabbids/Flow/Universe.cpp
  src/Rabbids/Flow/GameFlow/game_flow.cpp
  src/Rabbids/Flow/GameFlow/game_flow_front.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/main_menu.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/main_menu_loading.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/MainMenuOptions.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/MainMenuSlots.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/menu_input.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/menu_list.cpp
  src/Rabbids/Flow/GameFlow/game_flow_players.cpp
  src/Rabbids/Flow/GameFlow/GameFlowSession.cpp
  src/Rabbids/Flow/GameFlow/game_flow_death.cpp
    src/Rabbids/Flow/GameFlow/game_flow_credits.cpp
    src/Rabbids/Flow/GameFlow/game_flow_ending.cpp
  src/Rabbids/Flow/GameFlow/game_flow_rebirth_rules.cpp
  src/Rabbids/Flow/GameFlow/game_flow_level.cpp
  src/Rabbids/Flow/flow_log.cpp
  src/Rabbids/Flow/Loading/LoadingManager.cpp
  src/Rabbids/Save/SaveManager/save_manager.cpp
  src/Rabbids/Save/SaveManager/save_manager_options.cpp
  src/Rabbids/Save/SaveManager/SaveManagerPlayer.cpp
  src/Rabbids/Save/SaveManager/save_manager_world.cpp
  src/Rabbids/Save/SaveManager/SaveManagerRecords.cpp
  src/Rabbids/Save/SaveManager/SaveRecordNodes.cpp
  src/Rabbids/Save/SaveManager/save_manager_operations.cpp
  src/Rabbids/Save/Records/record_constructors.cpp
  src/Rabbids/Save/Records/record_read.cpp
  src/Rabbids/Save/Records/records_options.cpp
  src/Rabbids/Save/Records/RecordsProfile.cpp
  src/Rabbids/Save/Records/records_world.cpp
  src/Rabbids/Flow/PlayerZombieSpawner.cpp
  src/Rabbids/Flow/key_by_mission.cpp
  src/Rabbids/Flow/MapOverwriter.cpp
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
  src/Rabbids/UserInterface/Dialogue/Dialog.cpp
  src/Rabbids/Managers/TutorialManager.cpp
  src/Rabbids/UserInterface/Dialogue/dialog_manager.cpp
  src/Rabbids/UserInterface/Dialogue/dialog_manager_line.cpp
  src/Rabbids/UserInterface/Dialogue/dialog_manager_subtitles.cpp
  src/Rabbids/UserInterface/Hud/hud_subtitle.cpp
  src/Rabbids/Triggers/trigger_test_objects.cpp
  src/Rabbids/Triggers/Sequencer_LD.cpp
  src/Rabbids/Gameplay/Traversal/section_ld.cpp
  src/Rabbids/Gameplay/Traversal/section_ld_methods.cpp
  src/Rabbids/Gameplay/Traversal/section_ld_path.cpp
  src/Rabbids/Triggers/ActivatorEvent.cpp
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
  src/Rabbids/Flow/Missions/MissionManager.cpp
  src/Rabbids/Flow/Missions/mission_display.cpp
  src/Rabbids/Managers/game_manager_items.cpp
  src/Rabbids/UserInterface/Hud/fire_localizer.cpp
  src/Rabbids/UserInterface/Hud/fire_manager.cpp
  src/Rabbids/Managers/shape_manager.cpp
  src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_lower_body.cpp
  src/Rabbids/Entity/Entity.cpp
  src/Rabbids/Entity/actor.cpp
  src/Rabbids/Entity/actor_damage.cpp
  src/Rabbids/Entity/actor_ground_material.cpp
  src/Rabbids/Entity/actor_fall.cpp
  src/Rabbids/Entity/actor_burn.cpp
  src/Rabbids/Entity/actor_corpse.cpp
  src/Rabbids/Weapons/DamageInfo.cpp
  src/Rabbids/Effects/MatAnimGroup.cpp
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
  src/Rabbids/Weapons/Projectiles/Projectile_Base.cpp
  src/Rabbids/Weapons/Projectiles/projectile_ray.cpp
  src/Rabbids/Weapons/Projectiles/projectile_arrow.cpp
  src/Rabbids/Weapons/Projectiles/effect_base.cpp
  src/Rabbids/Weapons/Projectiles/Effect_BulletImpact.cpp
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
  src/Rabbids/Player/PlayerController/PlayerControllerWeapon.cpp
  src/Rabbids/Entity/actor_detector.cpp
  src/Rabbids/Puppet/Puppet.cpp
  src/Rabbids/Puppet/HumanPuppet.cpp
  src/Rabbids/Library/LocalTime.cpp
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
  src/Rabbids/Gameplay/Doors/DoorBlocker.cpp
  src/Rabbids/Audio/Sound/SoundManager.cpp
  src/Rabbids/Audio/Sound/snd_distance_player.cpp
  src/Rabbids/Audio/Sound/sound_area_for_manager.cpp
  src/Rabbids/Audio/Music/MusicManager.cpp
  src/Rabbids/Audio/Music/MusicPlayer.cpp
  src/Rabbids/Managers/EntityManager.cpp
  src/Rabbids/Managers/enemy_manager.cpp
  src/Rabbids/Managers/enemy_manager_methods.cpp
  src/Rabbids/Zombies/Spawning/ZombiTunning.cpp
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
  src/Rabbids/Weapons/Projectiles/Projectile_SentFromHand.cpp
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
  src/Rabbids/Puppet/SoftCol.cpp
  src/Rabbids/Behaviours/Zombies/ZombieBehaviourTable.cpp
  src/Rabbids/Zombies/BunnyController/bunny_controller.cpp
  src/Rabbids/Zombies/BunnyController/BunnyControllerStates.cpp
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
  src/Rabbids/Weapons/AimingHelp/AimingHelpManager.cpp
  src/Rabbids/Weapons/AimingHelp/aiming_helper.cpp
  src/Rabbids/Weapons/AimingHelp/aiming_helper_sight.cpp
  src/Rabbids/Weapons/AimingHelp/aiming_helper_snap.cpp
  src/Rabbids/Managers/interest_point.cpp
  src/Rabbids/Managers/ItemsDropManager.cpp
  src/Rabbids/Managers/RessourcesManager.cpp
  src/Rabbids/Managers/AchievementManager.cpp
  src/Rabbids/Managers/score_manager.cpp
  src/Rabbids/Player/PlayableActor/playable_actor_stimuli.cpp
  src/Rabbids/UserInterface/Inventory/Inventory.cpp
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
  src/Rabbids/UserInterface/GamePad/Cctv/APP_CCTV.cpp
  src/Rabbids/UserInterface/GamePad/app_quest_items.cpp
  src/Rabbids/UserInterface/GamePad/APPCharacterID.cpp
  src/Rabbids/UserInterface/GamePad/APPWeaponLevel.cpp
  src/Rabbids/UserInterface/GamePad/Workbench/app_workbench.cpp
  src/Rabbids/UserInterface/GamePad/Workbench/AppWorkbenchPerks.cpp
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
  src/Rabbids/UserInterface/GamePad/DrcManager/DrcManagerCarousel.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/drc_manager_scanner.cpp
  src/Rabbids/Gameplay/Props/cctv_office.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_type.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_result.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_mark.cpp
  src/Rabbids/Gameplay/Scanner/scanner_pickable_marker.cpp
  src/Rabbids/Gameplay/Scanner/MiniMap_Objective.cpp
  src/Rabbids/Gameplay/MiniMap/nav_geometry_ghost.cpp
  src/Rabbids/Gameplay/MiniMap/minimap_sector.cpp
  src/Rabbids/Gameplay/MiniMap/minimap_danger.cpp
  src/Rabbids/Gameplay/Hazards/C4_Wall.cpp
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
  src/Rabbids/Gameplay/Props/PickableObject.cpp
  src/Rabbids/Gameplay/Hazards/trap.cpp
  src/Rabbids/Gameplay/Hazards/zone_paf.cpp
  src/Rabbids/Gameplay/Hazards/ai_paffable.cpp
  src/Rabbids/Gameplay/Props/radar_jammer.cpp
  src/Rabbids/Gameplay/Hazards/Destructible.cpp
  src/Rabbids/Gameplay/Hazards/mine_trap.cpp
  src/Rabbids/Gameplay/Interactive/InteractiveBed.cpp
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
# arithmetic (Rabbids/Math/Matrix.h): no fused multiply-adds
set_source_files_properties(src/Rabbids/Player/PlayableActor/playable_actor_flash_light.cpp src/Rabbids/Puppet/PuppetActions.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_blood.cpp
                            src/Rabbids/Managers/gmat_manager.cpp src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_footsteps.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_landing.cpp src/Rabbids/Behaviours/Player/behaviour_walk.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_hit_indicators.cpp src/Rabbids/Player/PlayableActor/playable_actor_shakes.cpp
                            src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_idle_variations.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_breath.cpp src/Rabbids/Player/PlayableActor/playable_actor_interaction.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_explore.cpp src/Rabbids/Entity/EntityCommand.cpp
                            src/Rabbids/Behaviours/Player/behaviour_crouch_in.cpp src/Rabbids/Behaviours/Player/behaviour_obstacle.cpp
                            src/Rabbids/Behaviours/Player/behaviour_stand_still.cpp src/Rabbids/Behaviours/Player/behaviour_uturn.cpp
                            src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_crouch.cpp
                            src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_recoil.cpp src/Rabbids/Player/HumanPuppetFPS/human_puppet_fps_arms.cpp
                            src/Rabbids/Gameplay/Interactive/interactive_objects_manager.cpp src/Rabbids/Gameplay/Interactive/InteractiveTemplate.cpp
                            src/Rabbids/Gameplay/Traversal/crouch_area.cpp src/Rabbids/Gameplay/Traversal/obstacle_low.cpp
                            src/Rabbids/Gameplay/Traversal/slide_area.cpp src/Rabbids/Behaviours/Player/behaviour_slide.cpp
                            src/Rabbids/Gameplay/Interactive/InteractiveCallback.cpp src/Rabbids/Gameplay/Traversal/ladder.cpp src/Rabbids/Behaviours/Player/behaviour_ladder.cpp
                            src/Rabbids/Gameplay/Doors/door.cpp src/Rabbids/Gameplay/Doors/door_states.cpp src/Rabbids/Entity/Entity.cpp src/Rabbids/Gameplay/Traversal/crossable_gen.cpp
                            src/Rabbids/Gameplay/Doors/door_zombies.cpp src/Rabbids/Behaviours/Zombies/behaviour_path_move_links.cpp
                            src/Rabbids/Gameplay/Doors/DoorBlocker.cpp src/Rabbids/Behaviours/Player/behaviour_commode.cpp
                            src/Rabbids/Managers/enum_object_manager.cpp src/Rabbids/Managers/enum_list_enum_manager.cpp
                            src/Rabbids/Managers/shape_manager.cpp src/Rabbids/Zombies/Spawning/ai_spawner_template.cpp src/Rabbids/Zombies/Horde/enemy_in_wave_spawn.cpp
                            src/Rabbids/Zombies/BunnyActor/bunny_actor.cpp src/Rabbids/Zombies/base_enemy_puppet.cpp src/Rabbids/Zombies/base_enemy_puppet_look_at.cpp src/Rabbids/Zombies/BunnyPuppet/bunny_puppet.cpp
                            src/Rabbids/Zombies/compass_rose.cpp src/Rabbids/Zombies/obstacle_avoidance.cpp src/Rabbids/Puppet/SoftCol.cpp
                            src/Rabbids/Managers/enemy_manager.cpp src/Rabbids/Entity/actor.cpp src/Rabbids/Entity/actor_detector.cpp
                            src/Rabbids/Zombies/BunnyController/bunny_controller.cpp src/Rabbids/Zombies/BunnyController/BunnyControllerStates.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_path_move.cpp src/Rabbids/Behaviours/Zombies/behaviour_chase.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_move_and_play.cpp src/Rabbids/Behaviours/Zombies/behaviour_scripted_move.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_generic_action.cpp src/Rabbids/Entity/actor_detector_perception.cpp
                            src/Rabbids/Managers/interest_manager.cpp src/Rabbids/Managers/ItemsDropManager.cpp
                            src/Rabbids/Managers/RessourcesManager.cpp src/Rabbids/Gameplay/Props/ressource_spawner.cpp
                            src/Rabbids/Player/PlayableActor/playable_actor_stimuli.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_prepare_attack.cpp src/Rabbids/Behaviours/Zombies/behaviour_punch.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_grab.cpp src/Rabbids/Behaviours/behaviour_paired_action.cpp
                            src/Rabbids/Behaviours/Zombies/behaviour_paired_bunny.cpp src/Rabbids/Behaviours/Player/behaviour_paired_player.cpp
                            src/Rabbids/Camera/cam_base_camera.cpp src/Rabbids/Camera/cam_playable_actor_camera.cpp
                            src/Rabbids/Camera/cam_playable_actor_camera_modes.cpp src/Rabbids/Managers/viewport_manager.cpp
                            src/Rabbids/Camera/cam_playable_actor_camera_third.cpp src/Rabbids/Camera/cam_playable_actor_camera_collision.cpp
                            src/Rabbids/Camera/cam_playable_actor_camera_custom.cpp
                            src/Rabbids/Puppet/HumanPuppet.cpp
                            src/Rabbids/Puppet/puppet_effects.cpp src/Rabbids/Puppet/puppet_water.cpp src/Rabbids/Effects/SFX_ParticuleAutoDestroy.cpp
                            src/Rabbids/Effects/sfx_manager.cpp src/Rabbids/Audio/Sound/SoundManager.cpp
                            src/Rabbids/Effects/character_vfx.cpp src/Rabbids/Effects/character_vfx_hits.cpp src/Rabbids/Effects/character_vfx_cut.cpp
                            src/Rabbids/Weapons/weapon_puppet_cartridges.cpp
                            src/Rabbids/Player/HumanPuppetThird/HumanPuppetThirdIK.cpp
                            src/Rabbids/Audio/Sondra/sondra_aim.cpp
                            src/Rabbids/Player/PlayerController/PlayerControllerLook.cpp
                            src/Rabbids/Weapons/AimingHelp/AimingHelpManager.cpp src/Rabbids/Weapons/AimingHelp/aiming_helper.cpp
                            src/Rabbids/Weapons/AimingHelp/aiming_helper_sight.cpp src/Rabbids/Weapons/AimingHelp/aiming_helper_snap.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# What ZOMBI's window and its headless mode share to run the player: the gamecode library loaded
# and driven through the engine, and the scripted input.
add_library(zd_play STATIC src/Host/Tools/Play/aim_snap_check.cpp src/Host/Tools/Play/kit_triggers.cpp src/Host/Tools/Play/PlayerSession.cpp src/Host/Tools/Play/PlayerSessionLevel.cpp src/Host/Tools/Play/InputScript.cpp src/Host/Tools/Play/motion_listing.cpp src/Host/Tools/Play/navigation_listing.cpp)
target_link_libraries(zd_play PUBLIC zd_engine PRIVATE zd_reflx)
add_dependencies(zd_play rabbids)

# The dev-only command-line tools for checking the engine against the Python tools: built next to
# the build directory's ffmpeg/lib, never part of ZOMBI.app.
add_executable(zd_dump src/Host/Tools/Dump/Dump.cpp src/Host/Tools/Dump/edge_weights_check.cpp src/Host/Tools/Dump/world_natives_check.cpp src/Host/Tools/Dump/item_spans_check.cpp src/Host/Tools/Dump/save_stream_check.cpp src/Host/Tools/Dump/particle_follow_check.cpp
  src/Host/Tools/Dump/str_timed_check.cpp src/Host/Tools/Dump/log_format_check.cpp src/Host/Tools/Dump/render_sort_check.cpp src/Host/Tools/Dump/occluder_check.cpp src/Host/Tools/Dump/particle_volume_check.cpp src/Host/Tools/Dump/view_pointer_check.cpp)
target_link_libraries(zd_dump PRIVATE zd_engine zd_reflx)
add_executable(zd_scene src/Host/Tools/Scene/Scene.cpp)
target_link_libraries(zd_scene PRIVATE zd_engine)
add_executable(zd_sound src/Host/Tools/Sound/sound.cpp src/Host/Tools/Sound/sound_mixer_check.cpp src/Host/Tools/Sound/sound_voices_check.cpp)
target_link_libraries(zd_sound PRIVATE zd_engine)
add_executable(zd_physics src/Host/Tools/Physics/Physics.cpp src/Host/Tools/Physics/motion_census.cpp src/Host/Tools/Physics/cob_census.cpp src/Host/Tools/Physics/gmat_census.cpp src/Host/Tools/Play/motion_listing.cpp src/Host/Tools/Physics/motion_drop.cpp src/Host/Tools/Physics/motion_chain.cpp src/Host/Tools/Physics/motion_overlap.cpp src/Host/Tools/Physics/motion_pairs.cpp src/Host/Tools/Physics/motion_tribox.cpp src/Host/Tools/Physics/motion_mesh.cpp src/Host/Tools/Physics/motion_ignore.cpp src/Host/Tools/Physics/motion_ignore_census.cpp src/Host/Tools/Physics/geo_ray_check.cpp src/Host/Tools/Physics/MotionCcd.cpp src/Host/Tools/Physics/reaper_check.cpp)
target_link_libraries(zd_physics PRIVATE zd_engine)
add_executable(zd_fire src/Host/Tools/Fire/Fire.cpp src/Host/Tools/Fire/fire_tess.cpp src/Host/Tools/Fire/fire_ramp.cpp src/Host/Tools/Fire/fire_number.cpp src/Host/Tools/Fire/fire_matrix.cpp)
target_link_libraries(zd_fire PRIVATE zd_engine)
add_executable(zd_nav src/Host/Tools/Nav/Nav.cpp src/Host/Tools/Nav/nav_nmob_check.cpp src/Host/Tools/Nav/nav_edge_check.cpp)
target_link_libraries(zd_nav PRIVATE zd_engine)
add_executable(zd_scr src/Host/Tools/Scr/Scr.cpp)
target_link_libraries(zd_scr PRIVATE zd_engine)
add_executable(zd_bink src/Host/Tools/Bink/Bink.cpp)
target_link_libraries(zd_bink PRIVATE zd_engine)

# Metal renderer and macOS platform layer. The renderer's files share Renderer::Impl through
# Render/Metal/renderer_impl.h (docs/engine.md, Renderer).
set(ZD_RENDER_SOURCES
  src/Host/Render/Metal/Renderer.mm
  src/Host/Render/Metal/device.mm
  src/Host/Render/Metal/resources.mm
  src/Host/Render/Metal/resource_sweep.mm
  src/Host/Render/Metal/video.mm
  src/Host/Render/Metal/Scene.mm
  src/Host/Render/Metal/Lights.mm
  src/Host/Render/Metal/VisualItems.mm
  src/Host/Render/Metal/shadows.mm
  src/Host/Render/Metal/sun.mm
  src/Host/Render/Metal/gbuffer.mm
  src/Host/Render/Metal/Forward.mm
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
  src/Host/Render/Metal/ViewSettings.mm
  src/Host/Render/Metal/Debug.mm
  src/Host/Render/DebugCollision.cpp
  src/Host/Render/Metal/GpuProfiler.mm
  src/Host/Render/Metal/BenchSupport.mm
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
add_library(zd_platform STATIC src/Host/Platform/Sdl/App.mm src/Host/Platform/Sdl/Keyboard.cpp
            src/Host/Platform/Sdl/Gamepad.cpp src/Host/Platform/Sdl/FolderDialog.mm src/Host/Platform/MacOS/Audio.cpp)
target_link_libraries(zd_platform PUBLIC zd_engine PRIVATE SDL3::SDL3-static "-framework Metal" "-framework QuartzCore"
                      "-framework CoreGraphics" "-framework AudioToolbox" "-framework CoreAudio")
set_source_files_properties(${ZD_RENDER_SOURCES} src/Host/Platform/Sdl/App.mm src/Host/Platform/Sdl/FolderDialog.mm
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
