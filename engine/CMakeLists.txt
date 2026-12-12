cmake_minimum_required(VERSION 3.25)
# The version ZOMBI.app carries in its Info.plist: the reimplementation's own
project(zombi_engine VERSION 0.1.0 LANGUAGES C CXX)
# Objective-C++ is the macOS platform layer's and the Metal backend's language (Host/Platform/MacOS.cmake); the other
# operating systems (Windows.cmake, Linux.cmake beside it) have no such compiler to ask for
if(APPLE)
  enable_language(OBJCXX)
endif()
# Windows: the program's manifest is a resource (Host/Platform/Windows/ZOMBI.rc), compiled by windres
if(WIN32)
  enable_language(RC)
endif()

# The gamecode is a shared library that links the static Gear and reflection libraries: their code is position independent (macOS's
# compilers make it so by default, Linux's do not; set before the first target is made)
if(UNIX AND NOT APPLE)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

# Windows (MinGW-w64 or clang): the C library's printf is the standard one (%zu, %lld, the standard rounding), the API is
# Windows 10's, and <windows.h> brings no min and max macros
if(WIN32)
  add_compile_definitions(__USE_MINGW_ANSI_STDIO=1 _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC checks a format(printf) function against Microsoft's printf (no %zu) whatever the C library does at run time;
    # the macOS and clang builds check the formats
    add_compile_options(-Wno-format)
  endif()
endif()

# Where a Windows or Linux build puts what it makes (docs/after-finishing/windows-linux-port.md): one folder, app/, holding
# the executables, the gamecode library and FFmpeg's libraries side by side (the loader finds them next to the program: a
# Windows DLL beside the exe, a Linux $ORIGIN run path) and resources/ (the shader libraries, the fonts' folder, the cloned
# game Data). macOS keeps ZOMBI.app (Platform/MacOS.cmake).
if(NOT APPLE)
  set(ZD_PACKAGE_DIR ${CMAKE_BINARY_DIR}/app)
  set(ZD_PACKAGE_RESOURCES ${ZD_PACKAGE_DIR}/resources)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${ZD_PACKAGE_DIR})
  set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${ZD_PACKAGE_DIR})
endif()

# Release options (docs/performance_report.md section 7 and 16): both off, the development build is what it was. They change the
# code the compiler makes, never the arithmetic's meaning: no -ffast-math, and the per-file -ffp-contract=off of the bit-exact
# files below stays. A release build is checked with tools/perf_identical.py against a default build before it is shipped.
#   ZD_LTO  ThinLTO over the engine, the gamecode and the tools (fewer instructions, a smaller executable; every link takes
#           30 to 37 s, so an edit-and-run loop is slower)
#   ZD_O3   -O3 in place of -O2 in the RelWithDebInfo and Release builds
option(ZD_LTO "ThinLTO for release builds (-flto=thin at compile and link; slow links)" OFF)
option(ZD_O3 "-O3 in place of -O2 for the RelWithDebInfo and Release builds" OFF)
if(APPLE)
  option(ZD_VULKAN "Use Vulkan through MoltenVK instead of Metal" OFF)
else()
  option(ZD_VULKAN "Use Vulkan instead of the headless null renderer" ON)
endif()
# The picture's aspect (docs/after-finishing/widescreen.md): the mode a run starts in when neither ZD_ASPECT nor aspect.cfg says.
#   fill       the 3D view and the post chain fill the window at any aspect (the default of this branch)
#   letterbox  the classic 16:9 picture in black bars
set(ZD_ASPECT_DEFAULT "fill" CACHE STRING "Start-up aspect mode: fill or letterbox")
set_property(CACHE ZD_ASPECT_DEFAULT PROPERTY STRINGS fill letterbox)
if(ZD_ASPECT_DEFAULT STREQUAL "letterbox")
  add_compile_definitions(ZD_ASPECT_DEFAULT_LETTERBOX=1)
elseif(NOT ZD_ASPECT_DEFAULT STREQUAL "fill")
  message(FATAL_ERROR "ZD_ASPECT_DEFAULT must be fill or letterbox, not '${ZD_ASPECT_DEFAULT}'")
endif()
if(ZD_LTO)
  add_compile_options(-flto=thin)
  add_link_options(-flto=thin)
endif()
if(ZD_O3)
  foreach(language C CXX OBJC OBJCXX)
    foreach(config RELWITHDEBINFO RELEASE)
      if(DEFINED CMAKE_${language}_FLAGS_${config})
        string(REPLACE "-O2" "-O3" CMAKE_${language}_FLAGS_${config} "${CMAKE_${language}_FLAGS_${config}}")
      endif()
    endforeach()
  endforeach()
endif()

# The base code both sides compile in (the DLL imports only system DLLs, so LyN's base code is
# linked into it as well): types, byte readers, math, logging, the random table.
add_library(zd_core STATIC src/Gear/Logging/Log.cpp src/Gear/Math/Random.cpp src/Gear/Math/SineTable.cpp src/Gear/Logging/DebugSwitches.cpp src/Gear/Logging/DebugSwitchTable.cpp src/Gear/Logging/Trace.cpp src/Gear/Logging/Assert.cpp src/Gear/Logging/Sink.cpp src/Gear/Logging/FatalBox.cpp src/Gear/Logging/CrashLog.cpp src/Gear/Logging/Module.cpp src/Gear/Logging/LogSink.cpp src/Gear/Logging/LogFile.cpp src/Gear/Core/PerfReport.cpp src/Gear/Thread/Thread.cpp)
if(NOT APPLE)
  # The user's folders on Windows and Linux, and the three Windows calls with no inline POSIX twin (Gear/Core/Portable.h)
  target_sources(zd_core PRIVATE src/Gear/Core/Portable.cpp)
endif()

# The gamecode's include root: only src/Abi, src/Gear and src/Rabbids (its reflection reader
# is src/Rabbids/Reflection), so the gamecode can't include an engine or host module
# (docs/conventions.md, 2). Symlinks into src/, made at configure time.
set(ZD_GAMECODE_INCLUDE ${CMAKE_BINARY_DIR}/gamecode_include)
file(MAKE_DIRECTORY ${ZD_GAMECODE_INCLUDE})
foreach(dir Abi Gear Rabbids)
  get_filename_component(name ${dir} NAME)
  if(CMAKE_HOST_WIN32)
    # A directory junction: making a symbolic link on Windows needs a privilege (or Developer Mode), a junction does not
    if(NOT EXISTS ${ZD_GAMECODE_INCLUDE}/${name})
      file(TO_NATIVE_PATH ${ZD_GAMECODE_INCLUDE}/${name} zdJunction)
      file(TO_NATIVE_PATH ${CMAKE_SOURCE_DIR}/src/${dir} zdJunctionTarget)
      execute_process(COMMAND cmd /c mklink /J "${zdJunction}" "${zdJunctionTarget}" OUTPUT_QUIET RESULT_VARIABLE zdJunctionResult)
      if(NOT zdJunctionResult EQUAL 0)
        message(FATAL_ERROR "Could not make the junction ${zdJunction} -> ${zdJunctionTarget}")
      endif()
    endif()
  else()
    file(CREATE_LINK ${CMAKE_SOURCE_DIR}/src/${dir} ${ZD_GAMECODE_INCLUDE}/${name} SYMBOLIC)
  endif()
endforeach()
target_include_directories(zd_core PRIVATE ${ZD_GAMECODE_INCLUDE})

# The gamecode's reflection reader (reflx::, docs/formats/reflection.md): linked into the gamecode
# library and the tools, never into the engine.
add_library(zd_reflx STATIC src/Rabbids/Reflection/Reflection.cpp)
target_include_directories(zd_reflx PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(zd_reflx PUBLIC zd_core)

# The codec behind the original Bink call layer, built from a pinned, unmodified release.
include(src/LyN/Bink/Ffmpeg.cmake)
# The demuxer and codecs live beside the dev tools in the build directory (ZOMBI.app carries its
# own copies, src/Host/App/App.cmake). Imported dylibs do not supply a build rpath to our
# tool targets on macOS.
if(APPLE)
  set(CMAKE_BUILD_RPATH "@executable_path/ffmpeg/lib")
elseif(UNIX)
  # Linux: the program's own folder first (the package keeps FFmpeg's libraries beside it) as DT_RPATH, which the loader also
  # applies to the libraries those libraries need (libavformat finds libavcodec and libavutil there)
  set(CMAKE_BUILD_RPATH "$ORIGIN")
  add_link_options(-Wl,--disable-new-dtags)
endif()

# Engine core: data formats and systems, no platform code. Mirrors LyN's modules. The gamecode
# isn't in it: it reaches the engine through the AI function table and the interfaces in src/Abi,
# which the engine implements (the natives with their modules, registered in ai/function_table).
add_library(zd_engine STATIC
  src/LyN/BigFile/Lzo.cpp
  src/LyN/BigFile/Archive.cpp
  src/LyN/BigFile/ChunkCache.cpp
  src/LyN/Resource/ResourceContainer.cpp
  src/LyN/Reflection/IdentifiableServices.cpp
  src/LyN/Bink/Binkw32.cpp
  src/LyN/Bink/BinkPlayer.cpp
  src/LyN/BootEnvironment/BootEnvironment.cpp
  src/LyN/AiNative/AiNativeModifier.cpp
  src/LyN/AiNative/UniverseConfig.cpp
  src/LyN/AiNative/Engine.cpp
  src/LyN/AiNative/LibraryLoading.cpp
  src/LyN/EdgeAnimation/AnimationTrackList.cpp
  src/LyN/EdgeAnimation/EdgeAnimation.cpp
  src/LyN/Actions/Action.cpp
  src/LyN/Actions/Tree/Node.cpp
  src/LyN/Actions/Tree/NodeAction.cpp
  src/LyN/Actions/Tree/Tree.cpp
  src/LyN/Actions/Tree/NodeAnim.cpp
  src/LyN/Actions/Tree/NodeBlend.cpp
  src/LyN/Actions/ActionModifier.cpp
  src/LyN/Actions/ActionSignals.cpp
  src/LyN/Actions/ActionNatives.cpp
  src/LyN/Animation/AnimationModifier.cpp
  src/LyN/Events/TrackList.cpp
  src/LyN/Events/Transport.cpp
  src/LyN/Events/EventModifier.cpp
  src/LyN/Events/Tracks/Track.cpp
  src/LyN/Events/Tracks/TracksAnimation.cpp
  src/LyN/Events/Tracks/CinematicTracks.cpp
  src/LyN/Events/Tracks/Snapshot.cpp
  src/LyN/Camera/View.cpp
  src/LyN/Camera/CameraModifier.cpp
  src/LyN/Input/Input.cpp
  src/LyN/Time/Time.cpp
  src/LyN/UserManager/UserManager.cpp
  src/LyN/Math/Vectors.cpp
  src/LyN/Math/Matrices.cpp
  src/LyN/Math/Wml.cpp
  src/LyN/Math/Float.cpp
  src/LyN/Math/MathNatives.cpp
  src/LyN/CollisionObject/CollisionModifier.cpp
  src/LyN/CollisionObject/COB.cpp
  src/LyN/CollisionObject/Reaper.cpp
  src/LyN/Dynamics/Dyn.cpp
  src/LyN/SweepAndPrune/Reference.cpp
  src/LyN/SweepAndPrune/Axis.cpp
  src/LyN/SweepAndPrune/Manager.cpp
  src/LyN/SweepAndPrune/ManagerInspect.cpp
  src/LyN/SweepAndPrune/BodyBoxes.cpp
  src/LyN/Dynamics/DynSnp.cpp
  src/LyN/Dynamics/DynamicsModifier.cpp
  src/LyN/NodeNetwork/NodeNetwork.cpp
  src/LyN/Physics/Queries.cpp
  src/LyN/Pilot/NavMesh.cpp
  src/LyN/Pilot/NavMeshFrame.cpp
  src/LyN/Pilot/Geometry.cpp
  src/LyN/Pilot/NavMeshManager.cpp
  src/LyN/Pilot/AstarWithFanning.cpp
  src/LyN/Pilot/Pathfinder.cpp
  src/LyN/Pilot/NavLinks.cpp
  src/LyN/Pilot/EdgeLinkBuilder.cpp
  src/LyN/Navigation/Implementation.cpp
  src/LyN/Navigation/Path.cpp
  src/LyN/NavigationModifier/NavModifier.cpp
  src/LyN/Motion/MotionSetup/File.cpp
  src/LyN/Motion/HitSurface.cpp
  src/LyN/Motion/MotionSetup/MotionSetupModifier.cpp
  src/LyN/Motion/MotionSetup/MotionBody.cpp
  src/LyN/Motion/PhysicsEntity.cpp
  src/LyN/Motion/MotionSetup/MtnEffector.cpp
  src/LyN/Motion/PhysicsWorld.cpp
  src/LyN/Motion/PhysicsBody.cpp
  src/LyN/Motion/PhysicsZones.cpp
  src/LyN/Motion/ContactReports.cpp
  src/LyN/MotionLibrary/MotWorld.cpp
  src/LyN/MotionLibrary/RigidBody.cpp
  src/LyN/MotionLibrary/Body.cpp
  src/LyN/MotionLibrary/Shapes/Shapes.cpp
  src/LyN/MotionLibrary/Shapes/Convex/Quickhull.cpp
  src/LyN/MotionLibrary/Shapes/Convex/ConvexPolytope.cpp
  src/LyN/MotionLibrary/Shapes/ShapeMesh.cpp
  src/LyN/MotionLibrary/Shapes/MeshTree.cpp
  src/LyN/MotionLibrary/Collision/CollideTriangle.cpp
  src/LyN/MotionLibrary/Collision/CollideMesh.cpp
  src/LyN/MotionLibrary/Collision/Gjk.cpp
  src/LyN/MotionLibrary/Collision/Polytope.cpp
  src/LyN/MotionLibrary/Collision/CollideBox.cpp
  src/LyN/MotionLibrary/Collision/CollideSphere.cpp
  src/LyN/MotionLibrary/Collision/CollideConvex.cpp
  src/LyN/MotionLibrary/Collision/PolytopeContacts.cpp
  src/LyN/MotionLibrary/Collision/Narrowphase.cpp
  src/LyN/MotionLibrary/Collision/Contacts.cpp
  src/LyN/MotionLibrary/Collision/Broadphase.cpp
  src/LyN/MotionLibrary/Collision/KdTree.cpp
  src/LyN/MotionLibrary/Collision/KdTreeCells.cpp
  src/LyN/MotionLibrary/Collision/KdTreeSplit.cpp
  src/LyN/MotionLibrary/Collision/KdTreeBuild.cpp
  src/LyN/MotionLibrary/Collision/KdTreeWalk.cpp
  src/LyN/MotionLibrary/Collision/KdTreeSegment.cpp
  src/LyN/MotionLibrary/Collision/Overlaps.cpp
  src/LyN/MotionLibrary/Solver/Islands.cpp
  src/LyN/MotionLibrary/Solver/Solver.cpp
  src/LyN/MotionLibrary/Joints/Constraint.cpp
  src/LyN/MotionLibrary/Joints/JointRows.cpp
  src/LyN/MotionLibrary/Joints/JointSpherical.cpp
  src/LyN/MotionLibrary/Queries/Rays.cpp
  src/LyN/MotionLibrary/Queries/WorldQuery.cpp
  src/LyN/MotionLibrary/Queries/Sweeps.cpp
  src/LyN/MotionLibrary/Queries/ContactQueries.cpp
  src/LyN/MotionLibrary/Queries/ContactMeshQueries.cpp
  src/LyN/CRuntime/Msvcr110.cpp
  src/LyN/Skeleton/Skeleton.cpp
  src/LyN/Skeleton/SkeletonModifier.cpp
  src/LyN/Tables/TableModifier.cpp
  src/LyN/Objects/Object.cpp
  src/LyN/Texts/DialogSDK.cpp
  src/LyN/Zones/Zone.cpp
  src/LyN/Zones/ZonePoint.cpp
  src/LyN/Zones/ZoneModifier.cpp
  src/LyN/Script/Registry.cpp
  src/LyN/Script/Format.cpp
  src/LyN/Script/ScriptRuntime.cpp
  src/LyN/Script/Evaluator.cpp
  src/LyN/Script/ScriptModifier.cpp
  src/LyN/Strings/StringSystem.cpp
  src/LyN/Strings/Layout.cpp
  src/LyN/Objects/ObjectModifier.cpp
  src/LyN/Objects/GameObject.cpp
  src/LyN/Objects/ObjectNatives.cpp
  src/LyN/World/World.cpp
  src/LyN/World/WorldGroup.cpp
  src/LyN/World/Prefetch.cpp
  src/LyN/World/Objects.cpp
  src/LyN/World/ObjectsLevel.cpp
  src/LyN/World/ObjectsRegistry.cpp
  src/LyN/World/ObjectsModifiers.cpp
  src/LyN/World/ObjectsPass.cpp
  src/LyN/World/ObjectLists.cpp
  src/LyN/SaveGame/SaveImplementation.cpp
  src/LyN/World/WorldNatives.cpp
  src/LyN/K3D/Textures.cpp
  src/LyN/K3D/Material.cpp
  src/LyN/K3D/Visual/Visual.cpp
  src/LyN/K3D/Visual/GeometricRay.cpp
  src/LyN/K3D/Curve.cpp
  src/LyN/K3D/WorldVisuals.cpp
  src/LyN/K3D/LensFlare.cpp
  src/LyN/K3D/Lights.cpp
  src/LyN/K3D/LightModifier.cpp
  src/LyN/K3D/EffectModifier.cpp
  src/LyN/K3D/Visual/Skin.cpp
  src/LyN/K3D/Visual/VisualModifier.cpp
  src/LyN/K3D/MaterialAnimation/MaterialAnimation.cpp
  src/LyN/K3D/MaterialAnimation/MaterialAnimationProjector.cpp
  src/LyN/K3D/SectorItems.cpp
  src/LyN/K3D/ShadowMapPool.cpp
  src/LyN/K3D/Visibility.cpp
  src/LyN/K3D/VolumeTest.cpp
  src/LyN/K3D/PolygonClip.cpp
  src/LyN/K3D/SunCascades.cpp
  src/LyN/K3D/VisibilityInspect.cpp
  src/LyN/K3D/Occluder/OccluderFile.cpp
  src/LyN/K3D/Occluder/Occluder.cpp
  src/LyN/K3D/Occluder/OccluderNarrow.cpp
  src/LyN/K3D/Occluder/OccluderSelect.cpp
  src/LyN/K3D/ObjectVolume.cpp
  src/LyN/K3D/Scene.cpp
  src/LyN/K3D/GpuSprite/ShapeSpriteGen.cpp
  src/LyN/K3D/GpuSprite/SpritePack.cpp
  src/LyN/Sound/SLib/Resources/Wave.cpp
  src/LyN/Sound/SLib/Resources/Set.cpp
  src/LyN/Sound/SLib/System/Micro.cpp
  src/LyN/Sound/SLib/System/SLibSystemProbes.cpp
  src/LyN/Sound/SLib/System/Propagation.cpp
  src/LyN/Sound/SLib/Mixer/Volume.cpp
  src/LyN/Sound/SLib/Resources/Smx.cpp
  src/LyN/Sound/SLib/Mixer/AuxBus.cpp
  src/LyN/Sound/SLib/Mixer/Positioning.cpp
  src/LyN/Sound/SLib/Mixer/Mix.cpp
  src/LyN/Sound/SLib/Mixer/SLibMixer.cpp
  src/LyN/Sound/SLib/Mixer/Mixer.cpp
  src/LyN/Sound/SLib/Mixer/Voice.cpp
  src/LyN/Sound/SLib/SLibStream.cpp
  src/LyN/Sound/SLib/Resources/ChainSource.cpp
  src/LyN/Sound/SLib/Resources/PlayModes.cpp
  src/LyN/Sound/SLib/System/SLibSystem.cpp
  src/LyN/Sound/SLib/System/SLibSystemPlay.cpp
  src/LyN/Sound/SLib/System/SLibSystemPause.cpp
  src/LyN/Sound/SLib/System/SLibSystemUsers.cpp
  src/LyN/Sound/SLib/System/SLibSystemUpdate.cpp
  src/LyN/Sound/SnkKit.cpp
  src/LyN/Sound/Snf/Field.cpp
  src/LyN/Sound/Snf/BindShape.cpp
  src/LyN/Sound/Snf/BindGeometry.cpp
  src/LyN/Sound/Snf/BindProgress.cpp
  src/LyN/Sound/Snf/BindPerimeter.cpp
  src/LyN/Sound/Snf/LayerUpdate.cpp
  src/LyN/Sound/SoundWorld.cpp
  src/LyN/Sound/SoundWorldInspect.cpp
  src/LyN/Sound/SnkKitModifier.cpp
  src/LyN/Sound/SLib/SlibAI.cpp
  src/LyN/Sound/SnlModifier.cpp
  src/LyN/Sound/SoundNatives.cpp
  src/LyN/Particles/ParticleDefinitions.cpp
  src/LyN/Particles/ParticleVolume.cpp
  src/LyN/Particles/ParticleSystem.cpp
  src/LyN/Particles/ParticleSimulation.cpp
  src/LyN/Particles/ParticleSpawn.cpp
  src/LyN/Particles/ParticleGeometry.cpp
  src/LyN/Particles/ParticleModifier.cpp
  src/LyN/K3D/RenderParamsManager.cpp
  src/LyN/RenderParams/RenderParamsModifier.cpp
  src/LyN/FIRe/Matrix.cpp
  src/LyN/FIRe/Swf/Records.cpp
  src/LyN/FIRe/Swf/Shape.cpp
  src/LyN/FIRe/Movie.cpp
  src/LyN/FIRe/TextLayout.cpp
  src/LyN/FIRe/Manager.cpp
  src/LyN/FIRe/Interface.cpp
  src/LyN/FIRe/DisplayList/DisplayObject.cpp
  src/LyN/FIRe/DisplayList/MovieClip.cpp
  src/LyN/FIRe/Draw.cpp
  src/LyN/FIRe/EdgeAnchors.cpp
  src/LyN/FIRe/EdgeShift.cpp
  src/LyN/FIRe/Tessellation/Fix16Math.cpp
  src/LyN/FIRe/Tessellation/Edge.cpp
  src/LyN/FIRe/Tessellation/Mesh.cpp
  src/LyN/FIRe/Tessellation/Sweep.cpp
  src/LyN/FIRe/Tessellation/Strip.cpp
  src/LyN/FIRe/Tessellation/Stroke.cpp
  src/LyN/FIRe/Tessellation/ShapePaths.cpp
  src/LyN/FIRe/TextLines.cpp
  src/LyN/FIRe/FIRePlayer.cpp
  src/LyN/FIRe/ActionScript/Value.cpp
  src/LyN/FIRe/ActionScript/NumberString.cpp
  src/LyN/FIRe/ActionScript/X87.cpp
  src/LyN/FIRe/ActionScript/ActionNames.cpp
  src/LyN/FIRe/ActionScript/Gc.cpp
  src/LyN/FIRe/ActionScript/ActionScriptObject.cpp
  src/LyN/FIRe/ActionScript/Activation.cpp
  src/LyN/FIRe/ActionScript/ActionQueue.cpp
  src/LyN/FIRe/ActionScript/ActionScriptRuntime.cpp
  src/LyN/FIRe/ActionScript/StageObject.cpp
  src/LyN/FIRe/ActionScript/Tweens.cpp
  src/LyN/FIRe/ActionScript/Builtins/Builtins.cpp
  src/LyN/FIRe/ActionScript/Builtins/ObjectBuiltins.cpp
  src/LyN/FIRe/ActionScript/Builtins/ArrayBuiltins.cpp
  src/LyN/FIRe/ActionScript/Builtins/PrimitiveBuiltins.cpp
  src/LyN/FIRe/ActionScript/Builtins/GlobalBuiltins.cpp
  src/LyN/FIRe/ActionScript/Builtins/MovieClipBuiltins.cpp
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
set_source_files_properties(src/LyN/Math/Vectors.cpp src/LyN/Math/Wml.cpp src/LyN/CollisionObject/CollisionModifier.cpp src/LyN/CollisionObject/COB.cpp src/LyN/CollisionObject/Reaper.cpp
                            src/LyN/Dynamics/Dyn.cpp src/LyN/SweepAndPrune/Reference.cpp src/LyN/SweepAndPrune/Axis.cpp src/LyN/SweepAndPrune/Manager.cpp src/LyN/SweepAndPrune/BodyBoxes.cpp src/LyN/Dynamics/DynSnp.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# So do the animation job (Edge's SSE code), the action tree's timing and the skeleton's matrices
# (docs/formats/animation.md).
set_source_files_properties(src/LyN/EdgeAnimation/EdgeAnimation.cpp src/LyN/EdgeAnimation/AnimationTrackList.cpp src/LyN/Actions/Tree/NodeAction.cpp src/LyN/Actions/Tree/Tree.cpp
                            src/LyN/Actions/Tree/NodeAnim.cpp src/LyN/Actions/Tree/NodeBlend.cpp src/LyN/Actions/Tree/Node.cpp src/LyN/Actions/ActionModifier.cpp src/LyN/Actions/ActionSignals.cpp src/LyN/Actions/Action.cpp src/LyN/Animation/AnimationModifier.cpp src/LyN/Math/Matrices.cpp src/LyN/Math/Vectors.cpp src/LyN/Skeleton/SkeletonModifier.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And MOTION: the engine's layer, the library and the CRT's maths they use (docs/formats/motion.md 11.1).
set_source_files_properties(src/LyN/Motion/MotionSetup/MotionBody.cpp src/LyN/Motion/PhysicsEntity.cpp src/LyN/Motion/MotionSetup/MtnEffector.cpp src/LyN/Motion/PhysicsWorld.cpp src/LyN/Motion/PhysicsBody.cpp src/LyN/Motion/PhysicsZones.cpp src/LyN/Motion/ContactReports.cpp src/LyN/MotionLibrary/Body.cpp
                            src/LyN/MotionLibrary/MotWorld.cpp src/LyN/MotionLibrary/RigidBody.cpp
                            src/LyN/MotionLibrary/Shapes/Shapes.cpp src/LyN/MotionLibrary/Shapes/Convex/Quickhull.cpp src/LyN/MotionLibrary/Shapes/Convex/ConvexPolytope.cpp
                            src/LyN/MotionLibrary/Shapes/ShapeMesh.cpp src/LyN/MotionLibrary/Shapes/MeshTree.cpp src/LyN/CRuntime/Msvcr110.cpp
                            src/LyN/MotionLibrary/Collision/CollideTriangle.cpp src/LyN/MotionLibrary/Collision/CollideMesh.cpp
                            src/LyN/MotionLibrary/Collision/Polytope.cpp src/LyN/MotionLibrary/Collision/PolytopeContacts.cpp src/LyN/MotionLibrary/Collision/Gjk.cpp src/LyN/MotionLibrary/Collision/CollideBox.cpp src/LyN/MotionLibrary/Collision/CollideSphere.cpp src/LyN/MotionLibrary/Collision/CollideConvex.cpp
                            src/LyN/MotionLibrary/Collision/Narrowphase.cpp src/LyN/MotionLibrary/Collision/Contacts.cpp src/LyN/MotionLibrary/Collision/Broadphase.cpp src/LyN/MotionLibrary/Collision/KdTree.cpp src/LyN/MotionLibrary/Collision/KdTreeCells.cpp src/LyN/MotionLibrary/Collision/KdTreeSplit.cpp src/LyN/MotionLibrary/Collision/KdTreeBuild.cpp src/LyN/MotionLibrary/Collision/KdTreeWalk.cpp src/LyN/MotionLibrary/Collision/KdTreeSegment.cpp src/LyN/MotionLibrary/Collision/Overlaps.cpp
                            src/LyN/MotionLibrary/Solver/Islands.cpp src/LyN/MotionLibrary/Solver/Solver.cpp
                            src/LyN/MotionLibrary/Joints/Constraint.cpp src/LyN/MotionLibrary/Joints/JointRows.cpp src/LyN/MotionLibrary/Joints/JointSpherical.cpp
                            src/LyN/MotionLibrary/Queries/Rays.cpp
                            src/LyN/MotionLibrary/Queries/WorldQuery.cpp src/LyN/MotionLibrary/Queries/Sweeps.cpp
                            src/LyN/MotionLibrary/Queries/ContactQueries.cpp src/LyN/MotionLibrary/Queries/ContactMeshQueries.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the occluders and the volume tests (K3D/VolumeTest.cpp: 0xB70D30, 0xB65A20, 0xB79080), the polygon clip (K3D/PolygonClip.cpp: 0xB72AD0, 0xB72650) and the sun cascades' placement (K3D/SunCascades.cpp: the geometry of 0x49DA40) (0x4A4820, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0xB72F10, the matrix routines 0x478AA0 ...: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/K3D/Occluder/OccluderFile.cpp src/LyN/K3D/Occluder/Occluder.cpp src/LyN/K3D/Occluder/OccluderNarrow.cpp src/LyN/K3D/Occluder/OccluderSelect.cpp src/LyN/K3D/VolumeTest.cpp src/LyN/K3D/PolygonClip.cpp src/LyN/K3D/SunCascades.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the skin palette (0x5199A0, K3D/Visual/Skin.h), the K3D mesh ray (0x512940, K3D/Visual/GeometricRay.h) and the sound fields' bind shapes (Sound/Snf/BindShape.h).
set_source_files_properties(src/LyN/K3D/Visual/Skin.cpp src/LyN/K3D/Visual/GeometricRay.cpp src/LyN/Sound/Snf/BindShape.cpp src/LyN/Sound/Snf/BindGeometry.cpp src/LyN/Sound/Snf/BindProgress.cpp src/LyN/Sound/Snf/BindPerimeter.cpp src/LyN/Sound/SnkKit.cpp src/LyN/Zones/ZonePoint.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And SLib's random draws (0x5CA5E0, 0x5EB6F0, 0x5C9510, 0x5F6C10: scalar SSE, no fused multiply-adds), which the golden compares to the bit.
set_source_files_properties(src/LyN/Sound/SLib/Resources/Set.cpp src/LyN/Sound/SLib/Mixer/Volume.cpp src/LyN/Sound/SLib/System/Micro.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the event tracks' positions and advance (0x6FF170, 0x791060: scalar SSE; the slaved tracks' step is a difference of two positions).
set_source_files_properties(src/LyN/Events/Transport.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the particle systems' volume (0x538730: the emitters' boxes carried by the elements' transforms; scalar SSE, no fused multiply-adds), which its golden compares to the bit.
# the particle spawn and update are the exe's float expressions, which no multiply-add fuses (0x4E12A0, 0x4E6FD0); the volume's is checked bit for bit
set_source_files_properties(src/LyN/Particles/ParticleVolume.cpp src/LyN/Particles/ParticleSpawn.cpp src/LyN/Particles/ParticleSimulation.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the views' projections (CAM_View3Dto2D 0x48C7A0, CAM_View2Dto3D 0x48C510) and the aim assist's snap vector (0x102B2750 over
# them: the exe's and the DLL's scalar SSE), which tools/aim_snap_golden.py compares to the bit (aim_snap).
set_source_files_properties(src/LyN/Camera/View.cpp src/Rabbids/Weapons/AimingHelper.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And the GPU sprites' generation and packs (0xC16A30, 0x4EB7E0: the exe's scalar SSE, no fused multiply-adds).
set_source_files_properties(src/LyN/K3D/GpuSprite/ShapeSpriteGen.cpp src/LyN/K3D/GpuSprite/SpritePack.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# And Pilot's navmesh locate, A* and string pull (Pilot/Vec4.h: the exe's SSE lanes), docs/formats/nav.md 3.
set_source_files_properties(src/LyN/Pilot/NavMesh.cpp src/LyN/Pilot/Geometry.cpp
                            src/LyN/Pilot/NavMeshManager.cpp src/LyN/Pilot/AstarWithFanning.cpp src/LyN/Pilot/Pathfinder.cpp src/LyN/Pilot/NavLinks.cpp src/LyN/Pilot/EdgeLinkBuilder.cpp src/LyN/Navigation/Path.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# The gamecode (rabbids::, Rabbids.win32.f.dll) as its own shared library, librabbids.dylib in
# ZOMBI.app's Contents/Frameworks (src/Host/App/App.cmake), which ZOMBI loads at start-up
# (AiNative/library.h). Its includes reach only src/Abi, src/Gear and
# src/Rabbids (docs/conventions.md, 2); it exports
# rabbids_Library_start and the tools' rabbidsToolsGet.
add_library(rabbids SHARED
  src/Rabbids/Library/Library.cpp
  src/Rabbids/Library/LogAttach.cpp
  src/Rabbids/Coop/CoopLink.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorRemote.cpp
  src/Rabbids/Player/HumanPuppetThird/HumanPuppetThirdRemote.cpp
  src/Rabbids/Save/SaveManager/SaveManagerCoop.cpp
  src/Rabbids/Player/PlayerManager/PlayerManagerRemote.cpp
  src/Rabbids/Effects/SFX_ParticuleAutoDestroy.cpp
  src/Rabbids/Effects/LightEffects.cpp
  src/Rabbids/Effects/SFXManager.cpp
  src/Rabbids/Puppet/PuppetEffects.cpp
  src/Rabbids/Effects/CharacterVFX.cpp
  src/Rabbids/Effects/CharacterVfxHits.cpp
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
  src/Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.cpp
  src/Rabbids/Player/HumanPuppetFPS/HumanPuppetFPSMotion.cpp
  src/Rabbids/Player/HumanPuppetFPS/HumanPuppetFPSArms.cpp
  src/Rabbids/Player/HumanPuppetThird/HumanPuppetThird.cpp
  src/Rabbids/Player/HumanPuppetThird/HumanPuppetThirdIK.cpp
  src/Rabbids/Puppet/PuppetActions.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorHealth.cpp
  src/Rabbids/Player/PlayableActor/PlayableActor.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorFlashLight.cpp
  src/Rabbids/Camera/BaseCameras.cpp
  src/Rabbids/Camera/CAM_PlayableActorCamera.cpp
  src/Rabbids/Player/PlayerManager/PlayerManager.cpp
  src/Rabbids/Player/PlayerManager/PlayerManagerInput.cpp
  src/Rabbids/Player/PlayerManager/PlayerManagerLists.cpp
  src/Rabbids/Player/PadRumble.cpp
  src/Rabbids/Player/PlayerManager/PlayerManagerMiniMap.cpp
  src/Rabbids/Puppet/Outfits/CharactersCyclingManager.cpp
  src/Rabbids/Audio/SoundPlayers.cpp
  src/Rabbids/Managers/GameMaterialManagers.cpp
  src/Rabbids/Puppet/PuppetRagdoll.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorPuppets.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorSenses.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorWeapons.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorInventory.cpp
  src/Rabbids/Player/PlayerController/PlayerController.cpp
  src/Rabbids/Player/PlayerController/PlayerControllerLook.cpp
  src/Rabbids/Library/StateMachine.cpp
  src/Rabbids/Behaviours/BehaviourManager.cpp
  src/Rabbids/Behaviours/Behaviour.cpp
  src/Rabbids/Behaviours/Player/PlayerArms.cpp
  src/Rabbids/Behaviours/Player/PlayerMovement.cpp
  src/Rabbids/Behaviours/Player/PlayerInteraction.cpp
  src/Rabbids/Behaviours/Player/PlayerTraversal.cpp
  src/Rabbids/Behaviours/Player/PlayerWeapons.cpp
  src/Rabbids/Behaviours/Player/PlayerPosture.cpp
  src/Rabbids/Entity/EntityCommand.cpp
  src/Rabbids/Puppet/ActionMaps.cpp
  src/Rabbids/Bunnies/Horde/AI_Horde.cpp
  src/Rabbids/Managers/AIManager.cpp
  src/Rabbids/Effects/WeatherManager.cpp
  src/Rabbids/Flow/LevelManager.cpp
  src/Rabbids/Flow/Universe.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/MainMenu.cpp
  src/Rabbids/Flow/Cheats.cpp
  src/Rabbids/Flow/GameFlow/GameFlowDeath.cpp
  src/Rabbids/UserInterface/Menus/DeveloperMenus.cpp
  src/Rabbids/UserInterface/Menus/DeveloperRows.cpp
  src/Rabbids/Gameplay/Interactive/InteractiveObjects.cpp
  src/Rabbids/Gameplay/Interactive/InteractiveObjectsManager.cpp
  src/Rabbids/Gameplay/AI_Mover.cpp
  src/Rabbids/Gameplay/Sondra.cpp
  src/Rabbids/Gameplay/SondraAim.cpp
  src/Rabbids/Gameplay/Interactive/InteractiveTemplate.cpp
  src/Rabbids/Gameplay/Traversal/MovementAreas.cpp
  src/Rabbids/Gameplay/Interactive/InteractiveCallback.cpp
  src/Rabbids/UserInterface/DialogManager.cpp
  src/Rabbids/UserInterface/Hud/Hud.cpp
  src/Rabbids/UserInterface/Hud/HudLogs.cpp
  src/Rabbids/UserInterface/Hud/HudBagItem.cpp
  src/Rabbids/UserInterface/Hud/HudDrc.cpp
  src/Rabbids/UserInterface/Hud/HudElement.cpp
  src/Rabbids/Player/PlayableActor/PlayableActorHud.cpp
  src/Rabbids/Weapons/Weapon_Entity/WeaponEntityHolder.cpp
  src/Rabbids/Weapons/WeaponUpgrades.cpp
  src/Rabbids/Managers/GameManager.cpp
  src/Rabbids/Bunnies/Spawning/PlayerZombieSpawner.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/DrcManagerApps.cpp
  src/Rabbids/Flow/GameFlow/GameFlow.cpp
  src/Rabbids/Flow/GameFlow/GameFlowSession.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/MainMenuOptions.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/MainMenuSlots.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/MainMenuCoop.cpp
  src/Rabbids/UserInterface/Menus/MainMenu/MenuControls.cpp
  src/Rabbids/Flow/Loading/LoadingManager.cpp
  src/Rabbids/Save/SaveManager/SaveManager.cpp
  src/Rabbids/Save/SaveManager/SaveManagerOptions.cpp
  src/Rabbids/Save/SaveManager/SaveManagerPlayer.cpp
  src/Rabbids/Save/SaveManager/SaveManagerRecords.cpp
  src/Rabbids/Save/SaveManager/SaveRecordNodes.cpp
  src/Rabbids/Save/Records/Records.cpp
  src/Rabbids/Save/Records/RecordsWorld.cpp
  src/Rabbids/Save/Records/RecordsProfile.cpp
  src/Rabbids/Flow/MapOverwriter.cpp
  src/Rabbids/Flow/Loading/LoadingKinds.cpp
  src/Rabbids/Triggers/Trigger.cpp
  src/Rabbids/Triggers/TriggerExec.cpp
  src/Rabbids/Triggers/TriggerExecObjects.cpp
  src/Rabbids/Triggers/TriggerExecDisplay.cpp
  src/Rabbids/Triggers/TriggerExecPlayer.cpp
  src/Rabbids/Triggers/TriggerTest.cpp
  src/Rabbids/Triggers/TriggerTestGamePad.cpp
  src/Rabbids/Triggers/TriggerTestObjects.cpp
  src/Rabbids/UserInterface/Hud/TutorialManager.cpp
  src/Rabbids/Triggers/Sequencer_LD.cpp
  src/Rabbids/Bunnies/Spawning/Section_LD.cpp
  src/Rabbids/Triggers/ActivatorEvent.cpp
  src/Rabbids/Flow/Missions/Mission.cpp
  src/Rabbids/Flow/Missions/MissionManager.cpp
  src/Rabbids/UserInterface/Hud/FireManager.cpp
  src/Rabbids/Puppet/Outfits/Shape_Manager.cpp
  src/Rabbids/Entity/Entity.cpp
  src/Rabbids/Entity/Actor.cpp
  src/Rabbids/Entity/ActorDamage.cpp
  src/Rabbids/Weapons/DamageInfo.cpp
  src/Rabbids/Behaviours/ActionBehaviours.cpp
  src/Rabbids/Behaviours/HitBehaviours.cpp
  src/Rabbids/Behaviours/Zombies/ZombieActions.cpp
  src/Rabbids/Behaviours/Zombies/ZombieHitReactions.cpp
  src/Rabbids/Behaviours/Zombies/ZombieGrabs.cpp
  src/Rabbids/Behaviours/Zombies/ZombieEnvironmentGrabs.cpp
  src/Rabbids/Behaviours/Player/PlayerFinishHim.cpp
  src/Rabbids/Bunnies/BunnyController/BunnyController.cpp
  src/Rabbids/Bunnies/BunnyActor/BunnyActorDamage.cpp
  src/Rabbids/Bunnies/BunnyActor/BunnyActorLoot.cpp
  src/Rabbids/Bunnies/BunnyActor/BunnyActor.cpp
  src/Rabbids/Bunnies/BunnyActor/BunnyActorSpecials.cpp
  src/Rabbids/Behaviours/Player/PlayerHit.cpp
  src/Rabbids/Behaviours/DeathBehaviours.cpp
  src/Rabbids/Behaviours/Zombies/ZombiePursuit.cpp
  src/Rabbids/Behaviours/Zombies/ZombieSpecials.cpp
  src/Rabbids/Behaviours/Player/PlayerPaired.cpp
  src/Rabbids/Weapons/Weapon_Entity/Weapon_Entity.cpp
  src/Rabbids/Weapons/Weapon_Entity/WeaponEntityShots.cpp
  src/Rabbids/Weapons/Weapon_Entity/Weapon_Entity_Disposable.cpp
  src/Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.cpp
  src/Rabbids/Weapons/Weapon_Entity/WeaponEntityReload.cpp
  src/Rabbids/Weapons/Projectiles/Projectile_Base.cpp
  src/Rabbids/Weapons/Projectiles/ProjectileKinds.cpp
  src/Rabbids/Weapons/Projectiles/Effect_Base.cpp
  src/Rabbids/Weapons/Weapon_Puppet.cpp
  src/Rabbids/Weapons/WeaponPuppetCartridges.cpp
  src/Rabbids/Behaviours/Player/PlayerShooting.cpp
  src/Rabbids/Player/PlayerController/PlayerControllerWeapon.cpp
  src/Rabbids/Entity/ActorDetector.cpp
  src/Rabbids/Puppet/Puppet.cpp
  src/Rabbids/Puppet/HumanPuppet.cpp
  src/Rabbids/Library/MsvcRuntime.cpp
  src/Rabbids/Puppet/Outfits/EnumManagers.cpp
  src/Rabbids/Gameplay/Doors/Door.cpp
  src/Rabbids/Gameplay/Traversal/Crossable_Gen.cpp
  src/Rabbids/Gameplay/Doors/DoorStates.cpp
  src/Rabbids/Gameplay/Doors/DoorBlocker.cpp
  src/Rabbids/Audio/SoundManager.cpp
  src/Rabbids/Audio/Music.cpp
  src/Rabbids/Entity/EntityManager.cpp
  src/Rabbids/Bunnies/EnemyManager.cpp
  src/Rabbids/Bunnies/Spawning/AI_Spawner_Template.cpp
  src/Rabbids/Bunnies/Horde/EnemyInWave.cpp
  src/Rabbids/Bunnies/BaseEnemy_Puppet.cpp
  src/Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.cpp
  src/Rabbids/Bunnies/BunnyPuppet/BunnyPuppetSpecials.cpp
  src/Rabbids/Bunnies/BunnyPuppet/BunnyPuppetActions.cpp
  src/Rabbids/Effects/CharacterVfxSpecials.cpp
  src/Rabbids/Weapons/Projectiles/Projectile_SentFromHand.cpp
  src/Rabbids/Weapons/Projectiles/Effect_Explosion.cpp
  src/Rabbids/Bunnies/ZombieNavigation.cpp
  src/Rabbids/Puppet/SoftCol.cpp
  src/Rabbids/Bunnies/BunnyController/BunnyControllerStates.cpp
  src/Rabbids/Behaviours/Zombies/ZombiePathMove.cpp
  src/Rabbids/Behaviours/Zombies/ZombiePathMoveLinks.cpp
  src/Rabbids/Bunnies/InterestManager.cpp
  src/Rabbids/Weapons/AimingHelper.cpp
  src/Rabbids/Gameplay/Loot/ItemsDropManager.cpp
  src/Rabbids/Gameplay/Loot/RessourcesManager.cpp
  src/Rabbids/Player/Inventory.cpp
  src/Rabbids/UserInterface/GamePad/DRCApplication.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/AppInventory.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/AppInventoryItems.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/AppInventoryScreen.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/AppInventoryDrag.cpp
  src/Rabbids/UserInterface/GamePad/AppInventory/AppInventoryKeys.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.cpp
  src/Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeaponFire.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/APPAim.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/AppAimScanner.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/AppAimScannerHud.cpp
  src/Rabbids/UserInterface/GamePad/AppAim/AppAimScan.cpp
  src/Rabbids/UserInterface/GamePad/APPMashing.cpp
  src/Rabbids/UserInterface/GamePad/AppDoorPicking.cpp
  src/Rabbids/UserInterface/GamePad/APPDigicode.cpp
  src/Rabbids/UserInterface/GamePad/APP_CCTV.cpp
  src/Rabbids/UserInterface/GamePad/APPQuestItems.cpp
  src/Rabbids/UserInterface/GamePad/DrcSmallApps.cpp
  src/Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.cpp
  src/Rabbids/UserInterface/GamePad/Workbench/AppWorkbenchPerks.cpp
  src/Rabbids/UserInterface/GamePad/MissionRecap.cpp
  src/Rabbids/UserInterface/GamePad/APPNotebook.cpp
  src/Rabbids/UserInterface/GamePad/APPGameManual.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.cpp
  src/Rabbids/UserInterface/GamePad/MacroMap/AppMacroMapScreen.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/MiniMap.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/MiniMapPlaces.cpp
  src/Rabbids/UserInterface/GamePad/MiniMap/MiniMapIcons.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/DRCManager.cpp
  src/Rabbids/UserInterface/GamePad/DrcManager/DrcManagerCarousel.cpp
  src/Rabbids/Gameplay/Interactive/SafeHouseStations.cpp
  src/Rabbids/Gameplay/Scanner/ScannerPickable.cpp
  src/Rabbids/Gameplay/Scanner/ScannerPickableKinds.cpp
  src/Rabbids/Gameplay/MiniMapElements.cpp
  src/Rabbids/Gameplay/Hazards/C4_Wall.cpp
  src/Rabbids/Player/GPE_TorchLight.cpp
  src/Rabbids/Gameplay/GPE_Raven.cpp
  src/Rabbids/Gameplay/MountedWeapon.cpp
  src/Rabbids/Camera/ViewportManager.cpp
  src/Rabbids/Camera/ViewportManagerLayout.cpp
  src/Rabbids/Gameplay/Loot/PickableObject.cpp
  src/Rabbids/Gameplay/Hazards/Traps.cpp
  src/Rabbids/Gameplay/Hazards/Paffable.cpp
  src/Rabbids/Gameplay/Hazards/Destructible.cpp
  src/Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.cpp
  src/Rabbids/Gameplay/Loot/LootSpawners.cpp
)
target_include_directories(rabbids PRIVATE ${ZD_GAMECODE_INCLUDE})
target_link_libraries(rabbids PRIVATE zd_reflx zd_core)
# Only the two exports are visible: the base code linked in stays the library's own.
set_target_properties(rabbids zd_reflx zd_core PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(WIN32)
  # rabbids.dll, the name the engine loads (LyN/AiNative/LibraryLoading.h, GAMECODE_LIBRARY_FILE), with no "lib" in front
  set_target_properties(rabbids PROPERTIES PREFIX "")
endif()
# The torch's placement, the ground ray and the footsteps, landing, first move and breath follow the DLL's SSE
# arithmetic (Rabbids/Math/Matrix.h): no fused multiply-adds
set_source_files_properties(src/Rabbids/Player/PlayableActor/PlayableActorFlashLight.cpp src/Rabbids/Puppet/PuppetActions.cpp
                            src/Rabbids/Managers/GameMaterialManagers.cpp src/Rabbids/Player/HumanPuppetFPS/HumanPuppetFPSMotion.cpp
                            src/Rabbids/Player/PlayableActor/PlayableActorPuppets.cpp src/Rabbids/Behaviours/Player/PlayerMovement.cpp
                            src/Rabbids/Player/PlayableActor/PlayableActorHealth.cpp
                            src/Rabbids/Player/PlayableActor/PlayableActor.cpp src/Rabbids/Player/PlayableActor/PlayableActorSenses.cpp src/Rabbids/Entity/EntityCommand.cpp
                            src/Rabbids/Behaviours/Player/PlayerPosture.cpp src/Rabbids/Behaviours/Player/PlayerTraversal.cpp src/Rabbids/Player/HumanPuppetFPS/HumanPuppetFPSArms.cpp
                            src/Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.cpp
                            src/Rabbids/Gameplay/Interactive/InteractiveObjectsManager.cpp src/Rabbids/Gameplay/Interactive/InteractiveTemplate.cpp
                            src/Rabbids/Gameplay/Traversal/MovementAreas.cpp
                            src/Rabbids/Gameplay/Interactive/InteractiveCallback.cpp
                            src/Rabbids/Gameplay/Doors/Door.cpp src/Rabbids/Gameplay/Doors/DoorStates.cpp src/Rabbids/Entity/Entity.cpp src/Rabbids/Gameplay/Traversal/Crossable_Gen.cpp src/Rabbids/Behaviours/Zombies/ZombiePathMoveLinks.cpp
                            src/Rabbids/Gameplay/Doors/DoorBlocker.cpp src/Rabbids/Gameplay/SondraAim.cpp
                            src/Rabbids/Puppet/Outfits/EnumManagers.cpp
                            src/Rabbids/Puppet/Outfits/Shape_Manager.cpp src/Rabbids/Bunnies/Spawning/AI_Spawner_Template.cpp src/Rabbids/Bunnies/Horde/EnemyInWave.cpp
                            src/Rabbids/Bunnies/BunnyActor/BunnyActor.cpp src/Rabbids/Bunnies/BaseEnemy_Puppet.cpp src/Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.cpp
                            src/Rabbids/Bunnies/ZombieNavigation.cpp src/Rabbids/Puppet/SoftCol.cpp
                            src/Rabbids/Bunnies/EnemyManager.cpp src/Rabbids/Entity/Actor.cpp src/Rabbids/Entity/ActorDetector.cpp
                            src/Rabbids/Bunnies/BunnyController/BunnyController.cpp src/Rabbids/Bunnies/BunnyController/BunnyControllerStates.cpp
                            src/Rabbids/Behaviours/Zombies/ZombiePathMove.cpp src/Rabbids/Behaviours/Zombies/ZombiePursuit.cpp
                            src/Rabbids/Bunnies/InterestManager.cpp src/Rabbids/Gameplay/Loot/ItemsDropManager.cpp
                            src/Rabbids/Gameplay/Loot/RessourcesManager.cpp src/Rabbids/Gameplay/Loot/LootSpawners.cpp src/Rabbids/Behaviours/Zombies/ZombieSpecials.cpp
                            src/Rabbids/Behaviours/Zombies/ZombieGrabs.cpp src/Rabbids/Behaviours/ActionBehaviours.cpp src/Rabbids/Behaviours/Player/PlayerPaired.cpp
                            src/Rabbids/Camera/BaseCameras.cpp src/Rabbids/Camera/CAM_PlayableActorCamera.cpp src/Rabbids/Camera/ViewportManager.cpp
                            src/Rabbids/Puppet/HumanPuppet.cpp
                            src/Rabbids/Puppet/PuppetEffects.cpp src/Rabbids/Effects/SFX_ParticuleAutoDestroy.cpp
                            src/Rabbids/Effects/SFXManager.cpp src/Rabbids/Audio/SoundManager.cpp
                            src/Rabbids/Effects/CharacterVFX.cpp src/Rabbids/Effects/CharacterVfxHits.cpp
                            src/Rabbids/Player/HumanPuppetThird/HumanPuppetThirdIK.cpp
                            src/Rabbids/Player/PlayerController/PlayerControllerLook.cpp
                            src/Rabbids/Weapons/AimingHelper.cpp src/Rabbids/Weapons/WeaponPuppetCartridges.cpp
                            PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# What ZOMBI's window and its headless mode share to run the player: the gamecode library loaded
# and driven through the engine, and the scripted input.
# ZOMBI --headless (src/Host/Tools/Play): the tool's entry, its options and the run, built into ZOMBI.app
# (src/Host/App/App.cmake).
set(ZD_HEADLESS_SOURCES
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/PlayerTool.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessOptions.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessRun.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessFrontEnd.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessFrame.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessScriptedActions.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessFlowLog.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessAppLogs.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessRow.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessWorldLogs.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessSurvivorLogs.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessZombieLog.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessSoundLogs.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessPafLogs.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessGoreLog.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/HeadlessMinimapLag.cpp)
# The exe's launch options (Host/App/ExeOptions.h): the parser of 0x5FEA10, read by the window, the player session and
# zd_dump's check.
add_library(zd_exe_options STATIC src/Host/App/ExeOptions.cpp src/Host/App/DisplayStart.cpp)
target_link_libraries(zd_exe_options PUBLIC zd_core)
target_include_directories(zd_exe_options PRIVATE src)
add_library(zd_play STATIC src/Host/Tools/Play/Checks.cpp src/Host/Tools/Play/PlayerSession.cpp src/Host/Tools/Play/PlayerSessionKits.cpp src/Host/Tools/Play/PlayerSessionTestSwitches.cpp src/Host/Tools/Play/PlayerSessionLevel.cpp src/Host/Tools/Play/PlayerSessionPrefetch.cpp src/Host/Tools/Play/CoopWorld.cpp src/Host/Tools/Play/CoopLaunch.cpp src/Host/Tools/Play/CoopLobby.cpp src/Host/Tools/Play/InputScript.cpp src/Host/Tools/Play/MotionListing.cpp src/Host/Tools/Play/NavigationListing.cpp)
# The turn-about check compares Rabbids::turnAbout bit for bit with the DLL's (tools/aim_snap_golden.py): no fused multiply-adds
set_source_files_properties(src/Host/Tools/Play/Checks.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
target_link_libraries(zd_play PUBLIC zd_engine zd_exe_options PRIVATE zd_reflx)
add_dependencies(zd_play rabbids)

# The dev-only command-line tools for checking the engine against the Python tools: built next to
# the build directory's ffmpeg/lib, never part of ZOMBI.app.
add_executable(zd_dump src/Host/Tools/Dump/Dump.cpp src/Host/Tools/Dump/GeometryChecks.cpp src/Host/Tools/Dump/WorldChecks.cpp src/Host/Tools/Dump/PrefetchCheck.cpp src/Host/Tools/Dump/ParticleCensus.cpp src/Host/Tools/Dump/LogFormatCheck.cpp src/Host/Tools/Dump/AssertCheck.cpp src/Host/Tools/Dump/ExeOptionsCheck.cpp src/Host/Tools/Dump/ShaderManifestCheck.cpp src/Host/Render/ShaderManifest.cpp src/Host/DataPack/Hashing.cpp src/Host/Tools/Dump/DisplayStartCheck.cpp src/Host/Tools/Dump/FunctionsMappingCheck.cpp src/Host/Tools/Dump/LogSinksCheck.cpp src/Host/Tools/Dump/ThreadCheck.cpp src/Host/Tools/Dump/LightSetfCheck.cpp src/Host/Tools/Dump/FrameConstantsCheck.cpp src/Host/Render/Constants/FrameConstants.cpp src/Host/Render/PostProcessing/PostConstants.cpp src/Host/Render/AmbientOcclusion/AmbientOcclusion.cpp src/Host/App/StartupError.cpp)
target_link_libraries(zd_dump PRIVATE zd_engine zd_reflx zd_exe_options)
add_executable(zd_scene src/Host/Tools/Scene.cpp)
target_link_libraries(zd_scene PRIVATE zd_engine)
add_executable(zd_sound src/Host/Tools/Sound/Sound.cpp src/Host/Tools/Sound/SoundCommon.cpp src/Host/Tools/Sound/SoundItems.cpp src/Host/Tools/Sound/SoundSelfTests.cpp src/Host/Tools/Sound/SoundGoldenChecks.cpp src/Host/Tools/Sound/SoundScans.cpp
  src/Host/Tools/Sound/SoundMixerChecks.cpp src/Host/Tools/Sound/SoundVoiceChecks.cpp)
target_link_libraries(zd_sound PRIVATE zd_engine)
add_executable(zd_physics src/Host/Tools/Physics/Physics.cpp src/Host/Tools/Physics/SnpChecks.cpp src/Host/Tools/Physics/Censuses.cpp src/Host/Tools/Play/MotionListing.cpp src/Host/Tools/Physics/MotionChecks.cpp src/Host/Tools/Physics/MotionPairChecks.cpp src/Host/Tools/Physics/MotionTreeChecks.cpp src/Host/Tools/Physics/RayChecks.cpp src/Host/Tools/Physics/MotionCcd.cpp)
target_link_libraries(zd_physics PRIVATE zd_engine)
add_executable(zd_fire src/Host/Tools/Fire/Fire.cpp src/Host/Tools/Fire/FireChecks.cpp)
target_link_libraries(zd_fire PRIVATE zd_engine)
add_executable(zd_nav src/Host/Tools/Nav.cpp src/Host/Tools/NavChecks.cpp)
target_link_libraries(zd_nav PRIVATE zd_engine)
add_executable(zd_scr src/Host/Tools/Scr.cpp src/Host/Tools/ScrVmCheck.cpp)
target_link_libraries(zd_scr PRIVATE zd_engine)
add_executable(zd_bink src/Host/Tools/Bink.cpp)
target_link_libraries(zd_bink PRIVATE zd_engine)

# The host: the renderer, the platform layer, the app, the status overlay and the developer features
# (docs/after-finishing/wave6-platform-layout.md). This file lists only what is portable: the shared
# sources and the libraries they need. Each operating system's own sources, frameworks and packaging
# are in one file under src/Host/Platform, included at the end of this section: macOS's is MacOS.cmake
# (the Metal renderer's sources, Cocoa and CoreAudio glue, the .app bundle). A new OS adds its own file
# and the `if` that picks it; Host/Platform/README.md lists what it has to provide.
# The shader start-up check (Render/ShaderManifest.h, wave 8d) reads the options' /shaderlog level and hashes with the data
# pack's SHA-256 (DataPack/Hashing.cpp: CommonCrypto on Apple systems, a portable one elsewhere)
add_library(zd_render STATIC src/Host/Render/DebugCollision.cpp src/Host/Render/RenderThread.cpp src/Host/Render/FireRecording.cpp
  src/Host/Render/ScreenLayout.cpp src/Host/Render/ShaderManifest.cpp src/Host/Render/Backend.cpp
  src/Host/DataPack/Hashing.cpp)
target_link_libraries(zd_render PUBLIC zd_engine PRIVATE zd_exe_options)
# Shared scene building, resource selection and constants.
if(APPLE OR ZD_VULKAN)
  set(ZD_RENDER_DIR ${CMAKE_SOURCE_DIR}/src/Host/Render)
  set(ZD_RENDER_LOGIC_SOURCES
    ${ZD_RENDER_DIR}/AmbientOcclusion/AmbientOcclusion.cpp
    ${ZD_RENDER_DIR}/Constants/FrameConstants.cpp
    ${ZD_RENDER_DIR}/Lights/Lights.cpp
    ${ZD_RENDER_DIR}/Particles/Particles.cpp
    ${ZD_RENDER_DIR}/PostProcessing/PostConstants.cpp
    ${ZD_RENDER_DIR}/Resources/Resources.cpp
    ${ZD_RENDER_DIR}/Scene/Scene.cpp
    ${ZD_RENDER_DIR}/Shadows/ShadowPool.cpp
    ${ZD_RENDER_DIR}/Shadows/Shadows.cpp
    ${ZD_RENDER_DIR}/ViewSettings/ViewSettings.cpp
  )
  target_sources(zd_render PRIVATE ${ZD_RENDER_LOGIC_SOURCES})
endif()
# The platform: SDL3's window, keyboard and gamepads (fetched at a pinned release,
# src/Host/Platform/Sdl3.cmake); the window's frame, the audio output and the folders are the OS's.
include(src/Host/Platform/Sdl3.cmake)
add_library(zd_platform STATIC src/Host/Platform/Sdl/SdlInput.cpp src/Host/Platform/Sdl/SdlClipboard.cpp)
target_link_libraries(zd_platform PUBLIC zd_engine PRIVATE SDL3::SDL3-static)

# The game: the ZOMBI program, its window and its headless mode (src/Host/App/App.cmake).
include(src/Host/App/App.cmake)
# The host's modules (app/, platform/, render/, tools/) are included from src/Host.
foreach(target zd_exe_options zd_play zd_dump zd_scene zd_sound zd_physics zd_fire zd_nav zd_scr zd_bink zd_render zd_platform)
  target_include_directories(${target} PRIVATE src/Host)
endforeach()
# The status overlay (ZD_OVERLAY) and the text renderer it and the developer features draw with
# (ours, not the game's; docs/engine.md), built into ZOMBI only.
include(src/Host/Overlay/Overlay.cmake)
# The retail game's own developer features (ZD_DEBUG): their keys and text in the window.
include(src/Host/DebugFeatures/DebugFeatures.cmake)
# The developer console (ZD_CONSOLE): ours, off without its variable.
include(src/Host/Console/Console.cmake)
# The operating system's part of all of the above, one file per OS
if(APPLE)
  include(src/Host/Platform/MacOS.cmake)
elseif(WIN32)
  include(src/Host/Platform/Windows.cmake)
elseif(UNIX)
  include(src/Host/Platform/Linux.cmake)
endif()
# Shaders: laid out like the game's Shaders/ folders (docs/engine.md, Shaders); HLSL and Metal libraries, built through the
# operating system's shader chain (src/Host/Platform/MacOS/MetalShaders.cmake) into ZOMBI.app's Resources
if(ZD_VULKAN)
  include(src/Host/Render/Vulkan/Vulkan.cmake)
endif()
include(shaders/Shaders.cmake)
if(ZD_VULKAN)
  include(src/Host/Tools/VulkanSpike/VulkanSpike.cmake)
endif()

# zd_pack, the data optimiser (docs/after-finishing/data-optimiser.md): its library, tool and tests; skipped with a
# message when zstd, libFLAC or libvorbis are not installed. It also builds on its own
# (src/Host/Tools/Pack/CMakeLists.txt).
include(src/Host/Tools/Pack/Pack.cmake)

# zd_net_test, the co-op transport's test tool and its library Host/Network (ENet fetched at a pinned release); it also builds on its own
# (src/Host/Tools/Net/CMakeLists.txt).
include(src/Host/Tools/Net/Net.cmake)
# The co-op session the player session registers for the gamecode (Host/Network/CoopSession.h)
target_link_libraries(zd_play PUBLIC zd_network)

# Stamp only the two session entry points, keeping the network library standalone.
set(zdCoopInclude "${CMAKE_BINARY_DIR}/coop_generated")
add_custom_target(zd_coop_build
  COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}/src" "-DOUT=${zdCoopInclude}/coop_build.h"
          -P "${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/CoopBuild.cmake"
  BYPRODUCTS "${zdCoopInclude}/coop_build.h"
  VERBATIM)
add_dependencies(zd_play zd_coop_build)
set_source_files_properties(src/Host/Tools/Play/CoopLobby.cpp src/Host/Tools/Play/CoopLaunch.cpp
  PROPERTIES INCLUDE_DIRECTORIES "${zdCoopInclude}")
