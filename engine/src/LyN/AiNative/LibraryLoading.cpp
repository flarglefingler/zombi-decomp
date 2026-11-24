#include "AiNative/LibraryLoading.h"

#include <dlfcn.h>
#include <filesystem>

#include "Actions/ActionNatives.h"
#include "Camera/View.h"
#include "Dynamics/DynamicsModifier.h"
#include "Events/EventModifier.h"
#include "Gear/Logging/Log.h"
#include "Input/Input.h"
#include "K3D/LightModifier.h"
#include "K3D/MaterialAnimation/MaterialAnimationProjector.h"
#include "K3D/Visual/VisualModifier.h"
#include "K3D/WorldVisuals.h"
#include "Math/Float.h"
#include "Math/Matrices.h"
#include "Math/Vectors.h"
#include "NodeNetwork/NodeNetwork.h"
#include "Objects/ObjectNatives.h"
#include "Particles/ParticleModifier.h"
#include "Script/Registry.h"
#include "Skeleton/Skeleton.h"
#include "Sound/SoundNatives.h"
#include "Strings/StringSystem.h"
#include "Tables/TableModifier.h"
#include "Time/Time.h"
#include "World/WorldNatives.h"
#include "Zones/ZoneModifier.h"

// LibraryLoading (source): loading the gamecode library and building the AI function table.
//   Library::Library              dlopen the library next to the executable (or in the app bundle's Frameworks), find
//                                 its start function and call it with the interface registry (0x61F240)
//   InterfaceRegistryImplementation::interfaceGet   the registry's lookup by interface name
//   functionTable()               the AI function table, built once: one line per native the engine implements, the
//                                 table's member names being the exe's (data/abi_map.csv)
// docs/engine.md (The ZOMBI app), data/abi_map.csv.
// Was: library.cpp (Library), interface_registry.cpp (InterfaceRegistryImplementation),
//      function_table.cpp (functionTable)

namespace LyN::AiNative {

namespace {

// The folder of the executable this engine is linked into.
std::filesystem::path executableDir() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void*>(&executableDir), &info) || !info.dli_fname) return ".";

    std::error_code ec;
    const std::filesystem::path executablePath = std::filesystem::canonical(info.dli_fname, ec);

    return ec ? std::filesystem::path(".") : executablePath.parent_path();
}

// Where the executable keeps its libraries: an app bundle's executable (ZOMBI.app's
// Contents/MacOS) keeps them in the bundle's Contents/Frameworks (docs/engine.md, The ZOMBI app),
// any other next to itself, as the exe keeps the DLL.
std::filesystem::path libraryDir() {
    const std::filesystem::path executable = executableDir();
    if (executable.filename() != "MacOS") return executable;

    const std::filesystem::path frameworks = executable.parent_path() / "Frameworks";
    std::error_code ec;

    return std::filesystem::is_directory(frameworks, ec) ? frameworks : executable;
}

}  // namespace

Library::Library(const std::string& fileName, InterfaceRegistry& registry) {
    const std::string path = (libraryDir() / fileName).string();

    handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle_) throw Gear::LoadError(Gear::format("%s: %s", path.c_str(), dlerror()));

    const auto start = reinterpret_cast<LibraryStartFn>(dlsym(handle_, kRabbidsLibraryStart));
    if (!start) throw Gear::LoadError(Gear::format("%s: no %s", path.c_str(), kRabbidsLibraryStart));

    // Ours: the library's own copy of Gear writes its log lines through the engine's sinks (Abi/Library.h)
    if (const auto attach = reinterpret_cast<LogAttachFn>(dlsym(handle_, kRabbidsLogAttach))) attach(&Gear::logRecord);

    LibraryContext context;
    context.registry = &registry;
    start(nullptr, &context);
}

void* Library::symbol(const char* name) const { return dlsym(handle_, name); }

void* InterfaceRegistryImplementation::interfaceGet(const char* name) {
    const auto found = interfaces_.find(name ? name : "");

    return found == interfaces_.end() ? nullptr : found->second;
}

namespace {

// The AI function table: one line per native, the member named as the exe/abi_map spells it.
::ai::AIFunctionTable buildFunctionTable() {
    ::ai::AIFunctionTable table{};  // every slot null
    table.ACT_CurMBMoveGet = LyN::Actions::ACT_CurMBMoveGet;
    table.ACT_CurMBRotGet = LyN::Actions::ACT_CurMBRotGet;
    table.ACT_CurSet = LyN::Actions::ACT_CurSet;
    table.ACT_CurFinished = LyN::Actions::ACT_CurFinished;
    table.ACT_CurGet = LyN::Actions::ACT_CurGet;
    table.ACT_MBFinalPosGet = LyN::Actions::ACT_MBFinalPosGet;
    table.ACT_ActionItemBonePosGet = LyN::Actions::ACT_ActionItemBonePosGet;
    table.ACT_NodeActionGet = LyN::Actions::ACT_NodeActionGet;
    table.ACT_NodeActionSet = LyN::Actions::ACT_NodeActionSet;
    table.ACT_NodeActionSpeedSet = LyN::Actions::ACT_NodeActionSpeedSet;
    table.ACT_NodeAdd = LyN::Actions::ACT_NodeAdd;

    table.ACT_NodeRatioGet = LyN::Actions::ACT_NodeRatioGet;
    table.ACT_NodeRatioSet = LyN::Actions::ACT_NodeRatioSet;
    table.ACT_TreeClear = LyN::Actions::ACT_TreeClear;
    table.ACT_TreeGet = LyN::Actions::ACT_TreeGet;
    table.CAM_View2Dto3D = LyN::Camera::CAM_View2Dto3D;
    table.CAM_View3Dto2D = LyN::Camera::CAM_View3Dto2D;
    table.CAM_ViewFlagsSet = LyN::Camera::CAM_ViewFlagsSet;
    table.CAM_ViewFocalSet = LyN::Camera::CAM_ViewFocalSet;
    table.CAM_ViewMatrixSet = LyN::Camera::CAM_ViewMatrixSet;
    table.CAM_ViewPosGet = LyN::Camera::CAM_ViewPosGet;
    table.CAM_ViewBankingGet = LyN::Camera::CAM_ViewBankingGet;
    table.CAM_ViewHorizonGet = LyN::Camera::CAM_ViewHorizonGet;
    table.CAM_ViewSightGet = LyN::Camera::CAM_ViewSightGet;

    table.CAM_ViewRectSet = LyN::Camera::CAM_ViewRectSet;
    table.K3D_RatioSet = LyN::K3D::K3D_RatioSet;
    table.K3D_ClearUncoveredScreenSet = LyN::K3D::K3D_ClearUncoveredScreenSet;
    table.K3D_LodOffsetSet = LyN::K3D::K3D_LodOffsetSet;
    table.EVE_IsTrackRunning = LyN::Events::EVE_IsTrackRunning;
    table.EVE_PlayAll = LyN::Events::EVE_PlayAll;
    table.EVE_PlayTrack = LyN::Events::EVE_PlayTrack;
    table.EVE_StopAll = LyN::Events::EVE_StopAll;
    table.EVE_ReinitAll = LyN::Events::EVE_ReinitAll;
    table.EVE_GetCurrentFrameNumber = LyN::Events::EVE_GetCurrentFrameNumber;
    table.EVE_Skip = LyN::Events::EVE_Skip;
    table.DYN_FlagsSet = LyN::Dynamics::DYN_FlagsSet;
    table.DYN_FrictionGet = LyN::Dynamics::DYN_FrictionGet;
    table.DYN_FrictionModel_MinSpeedSet = LyN::Dynamics::DYN_FrictionModel_MinSpeedSet;
    table.DYN_FrictionModel_MinTractionSet = LyN::Dynamics::DYN_FrictionModel_MinTractionSet;
    table.DYN_FrictionModel_TimeToStopSet = LyN::Dynamics::DYN_FrictionModel_TimeToStopSet;
    table.DYN_FrictionSet = LyN::Dynamics::DYN_FrictionSet;
    table.DYN_GravitySet = LyN::Dynamics::DYN_GravitySet;
    table.DYN_HasGroundReport = LyN::Dynamics::DYN_HasGroundReport;
    table.DYN_HasWallReport = LyN::Dynamics::DYN_HasWallReport;
    table.DYN_MaxRecSet = LyN::Dynamics::DYN_MaxRecSet;
    table.DYN_MaxStepSet = LyN::Dynamics::DYN_MaxStepSet;
    table.DYN_ReportGetI = LyN::Dynamics::DYN_ReportGetI;
    table.DYN_ReportGetV = LyN::Dynamics::DYN_ReportGetV;
    table.DYN_SpeedGet = LyN::Dynamics::DYN_SpeedGet;

    table.DYN_SpeedSet = LyN::Dynamics::DYN_SpeedSet;
    table.DYN_TractionGet = LyN::Dynamics::DYN_TractionGet;
    table.DYN_TractionSet = LyN::Dynamics::DYN_TractionSet;
    table.DYN_CrossableSet = LyN::Dynamics::DYN_CrossableSet;
    table.DYN_UnColAdd = LyN::Dynamics::DYN_UnColAdd;
    table.DYN_ZDMTypeGet = LyN::Dynamics::DYN_ZDMTypeGet;
    table.NET_GetNodeCount = LyN::NodeNetwork::NET_GetNodeCount;
    table.NET_NodeGetObj = LyN::NodeNetwork::NET_NodeGetObj;
    table.NET_NodeGetPos = LyN::NodeNetwork::NET_NodeGetPos;
    table.NET_ShortPathDijkstra = LyN::NodeNetwork::NET_ShortPathDijkstra;
    table.MDF_GetType = LyN::Objects::MDF_GetType;
    table.OBJ_MdfByRankGet = LyN::Objects::OBJ_MdfByRankGet;
    table.OBJ_MdfCountGet = LyN::Objects::OBJ_MdfCountGet;

    table.LST_ObjectGet = LyN::World::LST_ObjectGet;
    table.LST_ObjectNbGet = LyN::World::LST_ObjectNbGet;
    table.TBL_NumShapeObjsGet = LyN::Tables::TBL_NumShapeObjsGet;
    table.TBL_ShapeObjsGet = LyN::Tables::TBL_ShapeObjsGet;
    table.VIS_DrawMaskGet = LyN::K3D::VIS_DrawMaskGet;
    table.VIS_DrawMaskSet = LyN::K3D::VIS_DrawMaskSet;
    table.VIS_InstanceColorSet = LyN::K3D::VIS_InstanceColorSet;
    table.VIS_InstanceExtraSet = LyN::K3D::VIS_InstanceExtraSet;
    table.VIS_MaterialGet = LyN::K3D::VIS_MaterialGet;
    table.STR_DisplayViewport_W = LyN::Strings::STR_DisplayViewport_W;
    table.STR_InsText_W = LyN::Strings::STR_InsText_W;
    table.STR_MaterialSet = LyN::Strings::STR_MaterialSet;
    table.MAT_SubCountGet = LyN::K3D::MAT_SubCountGet;

    table.MATANIM_CreateInstanceAnim = LyN::K3D::MATANIM_CreateInstanceAnim;
    table.MATANIM_CreateInstanceAnimSpec = LyN::K3D::MATANIM_CreateInstanceAnimSpec;
    table.MATANIM_GetFloat = LyN::K3D::MATANIM_GetFloat;
    table.MATANIM_GetInt = LyN::K3D::MATANIM_GetInt;
    table.MATANIM_SetFloat = LyN::K3D::MATANIM_SetFloat;
    table.MATANIM_SetInt = LyN::K3D::MATANIM_SetInt;
    table.MATANIM_CustomBitsGet = LyN::K3D::MATANIM_CustomBitsGet;
    table.MATANIM_TestType = LyN::K3D::MATANIM_TestType;
    table.MATANIM_CustomBitsGetInst = LyN::K3D::MATANIM_CustomBitsGetInst;
    table.MATANIM_AddProjDesc = LyN::K3D::MATANIM_AddProjDesc;
    table.MATANIM_AddHole = LyN::K3D::MATANIM_AddHole;
    table.MDF_ControlApplySet = LyN::Objects::MDF_ControlApplySet;
    table.OBJ_IsRender = LyN::Objects::OBJ_IsRender;
    table.OBJ_OldPosGet = LyN::Objects::OBJ_OldPosGet;
    table.SKL_BoneExists = LyN::Skeleton::SKL_BoneExists;
    table.DYN_UnColRemove = LyN::Dynamics::DYN_UnColRemove;
    table.DYN_WallCosAngleSet = LyN::Dynamics::DYN_WallCosAngleSet;
    table.DYN_ZDMFlagsSet = LyN::Dynamics::DYN_ZDMFlagsSet;
    table.DYN_ZDMGlobalPosGet = LyN::Dynamics::DYN_ZDMGlobalPosGet;
    table.DYN_ZDMLocalPosGet = LyN::Dynamics::DYN_ZDMLocalPosGet;
    table.DYN_ZDMLocalPosSet = LyN::Dynamics::DYN_ZDMLocalPosSet;
    table.DYN_ZDMSizeGet = LyN::Dynamics::DYN_ZDMSizeGet;
    table.DYN_ZDMSizeSet = LyN::Dynamics::DYN_ZDMSizeSet;
    table.IO_KeyboardKeyPressed = LyN::Input::IO_KeyboardKeyPressed;
    table.IO_MouseButtonPressed = LyN::Input::IO_MouseButtonPressed;

    table.IO_MouseMove = LyN::Input::IO_MouseMove;
    table.MDF_Getf = LyN::Objects::MDF_Getf;
    table.MDF_OwnerGet = LyN::Objects::MDF_OwnerGet;
    table.MDF_Setf = LyN::Objects::MDF_Setf;
    table.LIG_TypeGet = LyN::K3D::LIG_TypeGet;
    table.MDF_Seti = LyN::Objects::MDF_Seti;
    table.MDF_Setv = LyN::Objects::MDF_Setv;
    table.MTH_FloatCurve = LyN::Math::MTH_FloatCurve;
    table.MTH_FloatCurveMaxXGet = LyN::Math::MTH_FloatCurveMaxXGet;
    table.MTH_FloatCurveMaxYGet = LyN::Math::MTH_FloatCurveMaxYGet;
    table.MTH_FloatCurveMinXGet = LyN::Math::MTH_FloatCurveMinXGet;
    table.MTH_M44FromRotation = LyN::Math::MTH_M44FromRotation;
    table.MTH_VecBlendRotate = LyN::Math::MTH_VecBlendRotate;

    table.MTH_FloatAbs = LyN::Math::MTH_FloatAbs;
    table.MTH_FloatNullEpsilon = LyN::Math::MTH_FloatNullEpsilon;
    table.MTH_FloatBlend = LyN::Math::MTH_FloatBlend;
    table.MTH_FloatMax = LyN::Math::MTH_FloatMax;
    table.MTH_FloatMin = LyN::Math::MTH_FloatMin;
    table.MTH_IntAbs = LyN::Math::MTH_IntAbs;
    table.MTH_IntRand = LyN::Math::MTH_IntRand;
    table.MTH_VecDistance = LyN::Math::MTH_VecDistance;
    table.OBJ_ControlApplySet = LyN::Objects::OBJ_ControlApplySet;
    table.OBJ_ControlRenderSet = LyN::Objects::OBJ_ControlRenderSet;
    table.TBL_SetShape = LyN::Tables::TBL_SetShape;
    table.TBL_ObjGetById = LyN::Tables::TBL_ObjGetById;
    table.TBL_DuplicateShapeObj = LyN::Tables::TBL_DuplicateShapeObj;

    table.TBL_NumShapesGet = LyN::Tables::TBL_NumShapesGet;
    table.OBJ_ApplyRankGet = LyN::Objects::OBJ_ApplyRankGet;
    table.OBJ_ApplyRankSet = LyN::Objects::OBJ_ApplyRankSet;
    table.OBJ_CustomBitsGet = LyN::Objects::OBJ_CustomBitsGet;
    table.OBJ_CustomBitsSet = LyN::Objects::OBJ_CustomBitsSet;
    table.OBJ_Duplicate = LyN::Objects::OBJ_Duplicate;
    table.OBJ_DuplicatePosSet = LyN::Objects::OBJ_DuplicatePosSet;
    table.OBJ_BankingSet = LyN::Objects::OBJ_BankingSet;
    table.OBJ_ScaleSet = LyN::Objects::OBJ_ScaleSet;
    table.OBJ_BVCenterGet = LyN::Objects::OBJ_BVCenterGet;
    table.OBJ_BVView3Dto2DRect = LyN::Objects::OBJ_BVView3Dto2DRect;
    table.OBJ_OwnerGet = LyN::Objects::OBJ_OwnerGet;
    table.MDF_Geti = LyN::Objects::MDF_Geti;
    table.PAR_AreAllSubFXDead = LyN::Particles::PAR_AreAllSubFXDead;
    table.PAR_NumActiveGet = LyN::Particles::PAR_NumActiveGet;
    table.PAR_SubFX_Setf = LyN::Particles::PAR_SubFX_Setf;
    table.PAR_SubFX_Seti = LyN::Particles::PAR_SubFX_Seti;
    table.PAR_SubFX_Geti = LyN::Particles::PAR_SubFX_Geti;
    table.OBJ_MDFGet = LyN::Objects::OBJ_MDFGet;
    table.OBJ_MDFGetByID = LyN::Objects::OBJ_MDFGetByID;
    table.OBJ_PosSetCut = LyN::Objects::OBJ_PosSetCut;
    table.OBJ_VecGlobalToLocal = LyN::Objects::OBJ_VecGlobalToLocal;
    table.OBJ_VecLocalToGlobal = LyN::Objects::OBJ_VecLocalToGlobal;
    table.SND_InstanceIsPlaying = LyN::Sound::SND_InstanceIsPlaying;
    table.SND_InstanceStop = LyN::Sound::SND_InstanceStop;

    table.SND_InstanceRqPlay = LyN::Sound::SND_InstanceRqPlay;
    table.SND_Play = LyN::Sound::SND_Play;
    table.SND_Stop = LyN::Sound::SND_Stop;
    table.TIME_Get = LyN::Time::TIME_Get;
    table.TIME_GetDT = LyN::Time::TIME_GetDT;
    table.SKL_OwnerGet = LyN::Skeleton::SKL_OwnerGet;
    table.SKL_GlobalGet = LyN::Skeleton::SKL_GlobalGet;
    table.SKL_GlobalSet = LyN::Skeleton::SKL_GlobalSet;
    table.SKL_LocalSightGet = LyN::Skeleton::SKL_LocalSightGet;
    table.SKL_LocalHorizonGet = LyN::Skeleton::SKL_LocalHorizonGet;
    table.SKL_LocalRotationSet = LyN::Skeleton::SKL_LocalRotationSet;
    table.SKL_LocalBankingGet = LyN::Skeleton::SKL_LocalBankingGet;
    table.SKL_GlobalBankingGet = LyN::Skeleton::SKL_GlobalBankingGet;
    table.SKL_OwnerSet = LyN::Skeleton::SKL_OwnerSet;
    table.SKL_GlobalTranslationGet = LyN::Skeleton::SKL_GlobalTranslationGet;
    table.SKL_GlobalTranslationSet = LyN::Skeleton::SKL_GlobalTranslationSet;
    table.SKL_GlobalRotationGet = LyN::Skeleton::SKL_GlobalRotationGet;
    table.SKL_GlobalRotationSet = LyN::Skeleton::SKL_GlobalRotationSet;
    table.SKL_OwnerTranslationGet = LyN::Skeleton::SKL_OwnerTranslationGet;
    table.SKL_OwnerTranslationSet = LyN::Skeleton::SKL_OwnerTranslationSet;
    table.SKL_LocalGet = LyN::Skeleton::SKL_LocalGet;
    table.SKL_LocalSet = LyN::Skeleton::SKL_LocalSet;
    table.SKL_GlobalHorizonGet = LyN::Skeleton::SKL_GlobalHorizonGet;
    table.SKL_GlobalSightGet = LyN::Skeleton::SKL_GlobalSightGet;
    table.SKL_RankByChannelGet = LyN::Skeleton::SKL_RankByChannelGet;

    table.ACT_ActionCustomBitGet = LyN::Actions::ACT_ActionCustomBitGet;
    table.ACT_ActionExists = LyN::Actions::ACT_ActionExists;
    table.ACT_CurActionNodeSet = LyN::Actions::ACT_CurActionNodeSet;
    table.ACT_TreeVarFloatSet = LyN::Actions::ACT_TreeVarFloatSet;
    table.ACT_NodeActionIsFinished = LyN::Actions::ACT_NodeActionIsFinished;
    table.OBJ_MdfCountGetByType = LyN::Objects::OBJ_MdfCountGetByType;
    table.ZDE_OverlapBvPos = LyN::Zones::ZDE_OverlapBvPos;
    table.ACT_NodeActionIsTransition = LyN::Actions::ACT_NodeActionIsTransition;
    table.ACT_NodeActionNextGet = LyN::Actions::ACT_NodeActionNextGet;
    table.ACT_TreeVarExists = LyN::Actions::ACT_TreeVarExists;
    table.ACT_ItemCurGet = LyN::Actions::ACT_ItemCurGet;
    table.ACT_ActionItemsNbGet = LyN::Actions::ACT_ActionItemsNbGet;
    table.ACT_CurNumSignalsGet = LyN::Actions::ACT_CurNumSignalsGet;
    table.ACT_CurSignalIdIdGet = LyN::Actions::ACT_CurSignalIdIdGet;
    table.ACT_CurSignalTypeGet = LyN::Actions::ACT_CurSignalTypeGet;
    table.ACT_CurSignalWeightGet = LyN::Actions::ACT_CurSignalWeightGet;
    table.ACT_CurSignalLengthGet = LyN::Actions::ACT_CurSignalLengthGet;
    table.ACT_CurSignalFlagsGet = LyN::Actions::ACT_CurSignalFlagsGet;
    table.ACT_CurSignalInvokingActionGet = LyN::Actions::ACT_CurSignalInvokingActionGet;
    table.ACT_CurSignalSoundIdGet = LyN::Actions::ACT_CurSignalSoundIdGet;
    table.ACT_CurSignalSoundIsStopOnOut = LyN::Actions::ACT_CurSignalSoundIsStopOnOut;
    table.ACT_CurSignalSoundModifierRankGet = LyN::Actions::ACT_CurSignalSoundModifierRankGet;
    table.ACT_CurSignalSoundChannelGet = LyN::Actions::ACT_CurSignalSoundChannelGet;
    table.ACT_CurSignalSoundBankGet = LyN::Actions::ACT_CurSignalSoundBankGet;
    table.SND_InstanceParamSet = LyN::Sound::SND_InstanceParamSet;

    // The doors (docs/gpe/doors.md, stage 1)
    table.DYN_FlagsGet = LyN::Dynamics::DYN_FlagsGet;
    table.MDF_ControlRenderSet = LyN::Objects::MDF_ControlRenderSet;
    table.MDF_IsApply = LyN::Objects::MDF_IsApply;
    table.OBJ_BankingInitGet = LyN::Objects::OBJ_BankingInitGet;
    table.OBJ_IsApply = LyN::Objects::OBJ_IsApply;
    table.OBJ_IsDuplicated = LyN::Objects::OBJ_IsDuplicated;
    table.OBJ_PosInitGet = LyN::Objects::OBJ_PosInitGet;
    table.OBJ_RenderRankGet = LyN::Objects::OBJ_RenderRankGet;
    table.OBJ_ControlOldPosSet = LyN::Objects::OBJ_ControlOldPosSet;
    table.OBJ_ControlSet = LyN::Objects::OBJ_ControlSet;
    table.OBJ_ObjRefGet = LyN::Objects::OBJ_ObjRefGet;
    table.OBJ_MdfMergeById = LyN::Objects::OBJ_MdfMergeById;
    table.OBJ_DestroyRequest = LyN::Objects::OBJ_DestroyRequest;
    table.SCR_ObjRefResolve = LyN::Script::SCR_ObjRefResolve;
    table.TBL_LinkCreate = LyN::Tables::TBL_LinkCreate;
    table.TBL_LinkDestroy = LyN::Tables::TBL_LinkDestroy;
    table.TBL_LinkExists = LyN::Tables::TBL_LinkExists;
    table.OBJ_RenderRankSet = LyN::Objects::OBJ_RenderRankSet;
    table.OBJ_SightInitGet = LyN::Objects::OBJ_SightInitGet;
    table.OBJ_SightGet = LyN::Objects::OBJ_SightGet;

    // The zombies' perception (docs/gameplay/zombies.md 5)
    table.OBJ_IsDying = LyN::Objects::OBJ_IsDying;
    table.OBJ_PosGet = LyN::Objects::OBJ_PosGet;
    table.MTH_VecNorm = LyN::Math::MTH_VecNorm;

    // The minimap (docs/gameplay/minimap.md)
    table.MTH_VecNullEpsilon = LyN::Math::MTH_VecNullEpsilon;
    table.MTH_IntMax = LyN::Math::MTH_IntMax;
    table.MTH_IntMin = LyN::Math::MTH_IntMin;
    table.OBJ_BVMaxGet = LyN::Objects::OBJ_BVMaxGet;
    table.OBJ_BVMinGet = LyN::Objects::OBJ_BVMinGet;
    table.ZDE_TypeGet = LyN::Zones::ZDE_TypeGet;
    table.SCR_AddFilter = LyN::Script::SCR_AddFilter;
    table.ZDE_OverlapSnPBvBvGetAllObj = LyN::Zones::ZDE_OverlapSnPBvBvGetAllObj;
    table.ZDE_OverlapSnPBvPosGetAllObj = LyN::Zones::ZDE_OverlapSnPBvPosGetAllObj;

    // The zombies' locomotion and steering (docs/gameplay/zombies.md 6.4, 6.5, 7.4)
    table.ACT_CurIsBlending = LyN::Actions::ACT_CurIsBlending;
    table.ACT_ItemSpeedGet = LyN::Actions::ACT_ItemSpeedGet;
    table.ACT_NodeMBMoveGet = LyN::Actions::ACT_NodeMBMoveGet;
    table.DYN_ZDMFlagsGet = LyN::Dynamics::DYN_ZDMFlagsGet;
    table.MDF_IDGet = LyN::Objects::MDF_IDGet;
    table.MTH_FloatCos = LyN::Math::MTH_FloatCos;
    table.MTH_FloatRand = LyN::Math::MTH_FloatRand;
    table.MTH_IntRandSeed = LyN::Math::MTH_IntRandSeed;  // the horde's spawn points (rabbids::AI_Horde)
    table.MTH_RandSeedSet = LyN::Math::MTH_RandSeedSet;   // the AI director's start (rabbids::AIDirector)
    table.ZDE_CustomBitsGet = LyN::Zones::ZDE_CustomBitsGet;
    table.ZDE_CustomBitsSet = LyN::Zones::ZDE_CustomBitsSet;
    table.ZDE_GlobalPosGet = LyN::Zones::ZDE_GlobalPosGet;
    table.ZDE_LayerSet = LyN::Zones::ZDE_LayerSet;
    table.ZDE_OverlapSnPBvBvGetAllMdf = LyN::Zones::ZDE_OverlapSnPBvBvGetAllMdf;
    table.ZDE_SizeGet = LyN::Zones::ZDE_SizeGet;
    table.ZDE_SizeSet = LyN::Zones::ZDE_SizeSet;

    // Melee (docs/gameplay/melee.md, stage 1)
    table.ACT_KitMerge = LyN::Actions::ACT_KitMerge;
    table.ACT_ActionDurationGet = LyN::Actions::ACT_ActionDurationGet;
    table.IO_KeyboardKeyJustPressed = LyN::Input::IO_KeyboardKeyJustPressed;
    table.IO_KeyboardKeyJustReleased = LyN::Input::IO_KeyboardKeyJustReleased;
    table.IO_MouseButtonJustPressed = LyN::Input::IO_MouseButtonJustPressed;
    table.IO_MouseButtonJustReleased = LyN::Input::IO_MouseButtonJustReleased;
    table.OBJ_HieSetFather = LyN::Objects::OBJ_HieSetFather;
    table.OBJ_HieGetFather = LyN::Objects::OBJ_HieGetFather;
    table.OBJ_SetViewportVisibility = LyN::Objects::OBJ_SetViewportVisibility;
    table.OBJ_HieResetFather = LyN::Objects::OBJ_HieResetFather;
    table.OBJ_Rejoin = LyN::Objects::OBJ_Rejoin;
    table.OBJ_RejoinAndOrient = LyN::Objects::OBJ_RejoinAndOrient;
    table.TIME_Elapsed = LyN::Time::TIME_Elapsed;

    table.TBL_LinkOffsetSet = LyN::Tables::TBL_LinkOffsetSet;
    table.ZDE_LocalPosGet = LyN::Zones::ZDE_LocalPosGet;
    table.ZDE_GetMin = LyN::Zones::ZDE_GetMin;
    table.ZDE_GetMax = LyN::Zones::ZDE_GetMax;
    table.WOR_PauseApply = LyN::World::WOR_PauseApply;
    table.WOR_UnPauseApply = LyN::World::WOR_UnPauseApply;
    table.WOR_Reinit = LyN::World::WOR_Reinit;
    table.WOR_PauseIsActive = LyN::World::WOR_PauseIsActive;
    table.WOR_MDFGetByID = LyN::World::WOR_MDFGetByID;
    table.WOR_CountGet = LyN::World::WOR_CountGet;
    table.WOR_MDFGetByIndex = LyN::World::WOR_MDFGetByIndex;
    table.ViD_SectoUpdateApply = LyN::World::ViD_SectoUpdateApply;
    table.OBJ_IsLoaded = LyN::World::OBJ_IsLoaded;

    return table;
}

}  // namespace

const ::ai::AIFunctionTable& functionTable() {
    static const ::ai::AIFunctionTable table = buildFunctionTable();
    return table;
}

}  // namespace LyN::AiNative
