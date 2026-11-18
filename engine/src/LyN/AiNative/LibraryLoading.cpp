#include "AiNative/LibraryLoading.h"

#include <dlfcn.h>
#include <filesystem>

#include "Gear/Logging/Log.h"
#include "Actions/ActionNatives.h"
#include "Camera/View.h"
#include "Dynamics/DynamicsModifier.h"
#include "Input/Input.h"
#include "K3D/MaterialAnimation/MaterialAnimationProjector.h"
#include "Events/EventModifier.h"
#include "K3D/WorldVisuals.h"
#include "K3D/LightModifier.h"
#include "K3D/Visual/VisualModifier.h"
#include "Math/Float.h"
#include "Math/Matrices.h"
#include "Math/Vectors.h"
#include "NodeNetwork/NodeNetwork.h"
#include "Objects/ObjectNatives.h"
#include "Script/Registry.h"
#include "Skeleton/Skeleton.h"
#include "Sound/SoundNatives.h"
#include "Strings/StringSystem.h"
#include "Tables/TableModifier.h"
#include "Particles/ParticleModifier.h"
#include "Time/Time.h"
#include "World/WorldNatives.h"
#include "Zones/ZoneModifier.h"

// LibraryLoading (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   library.cpp                        (no class of its own)
//   interface_registry.cpp             (no class of its own)
//   function_table.cpp                 (no class of its own)

namespace LyN::AiNative {

namespace {
// The folder of the executable this engine is linked into.
std::filesystem::path executableDir() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void*>(&executableDir), &info) || !info.dli_fname) return ".";
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::canonical(info.dli_fname, ec);

    return ec ? std::filesystem::path(".") : p.parent_path();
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
    LibraryContext context;
    context.registry = &registry;
    start(nullptr, &context);
}

void* Library::symbol(const char* name) const { return dlsym(handle_, name); }

void* InterfaceRegistryImplementation::interfaceGet(const char* name) {
    const auto it = interfaces_.find(name ? name : "");
    return it == interfaces_.end() ? nullptr : it->second;
}

namespace {

::ai::AIFunctionTable build() {
    ::ai::AIFunctionTable t{};  // every slot null
    t.ACT_CurMBMoveGet = LyN::Actions::ACT_CurMBMoveGet;
    t.ACT_CurMBRotGet = LyN::Actions::ACT_CurMBRotGet;
    t.ACT_CurSet = LyN::Actions::ACT_CurSet;
    t.ACT_CurFinished = LyN::Actions::ACT_CurFinished;
    t.ACT_CurGet = LyN::Actions::ACT_CurGet;
    t.ACT_MBFinalPosGet = LyN::Actions::ACT_MBFinalPosGet;
    t.ACT_ActionItemBonePosGet = LyN::Actions::ACT_ActionItemBonePosGet;
    t.ACT_NodeActionGet = LyN::Actions::ACT_NodeActionGet;
    t.ACT_NodeActionSet = LyN::Actions::ACT_NodeActionSet;
    t.ACT_NodeActionSpeedSet = LyN::Actions::ACT_NodeActionSpeedSet;
    t.ACT_NodeAdd = LyN::Actions::ACT_NodeAdd;

    t.ACT_NodeRatioGet = LyN::Actions::ACT_NodeRatioGet;
    t.ACT_NodeRatioSet = LyN::Actions::ACT_NodeRatioSet;
    t.ACT_TreeClear = LyN::Actions::ACT_TreeClear;
    t.ACT_TreeGet = LyN::Actions::ACT_TreeGet;
    t.CAM_View2Dto3D = LyN::Camera::CAM_View2Dto3D;
    t.CAM_View3Dto2D = LyN::Camera::CAM_View3Dto2D;
    t.CAM_ViewFlagsSet = LyN::Camera::CAM_ViewFlagsSet;
    t.CAM_ViewFocalSet = LyN::Camera::CAM_ViewFocalSet;
    t.CAM_ViewMatrixSet = LyN::Camera::CAM_ViewMatrixSet;
    t.CAM_ViewPosGet = LyN::Camera::CAM_ViewPosGet;
    t.CAM_ViewBankingGet = LyN::Camera::CAM_ViewBankingGet;
    t.CAM_ViewHorizonGet = LyN::Camera::CAM_ViewHorizonGet;
    t.CAM_ViewSightGet = LyN::Camera::CAM_ViewSightGet;

    t.CAM_ViewRectSet = LyN::Camera::CAM_ViewRectSet;
    t.K3D_RatioSet = LyN::K3D::K3D_RatioSet;
    t.K3D_ClearUncoveredScreenSet = LyN::K3D::K3D_ClearUncoveredScreenSet;
    t.K3D_LodOffsetSet = LyN::K3D::K3D_LodOffsetSet;
    t.EVE_IsTrackRunning = LyN::Events::EVE_IsTrackRunning;
    t.EVE_PlayAll = LyN::Events::EVE_PlayAll;
    t.EVE_PlayTrack = LyN::Events::EVE_PlayTrack;
    t.EVE_StopAll = LyN::Events::EVE_StopAll;
    t.EVE_ReinitAll = LyN::Events::EVE_ReinitAll;
    t.EVE_GetCurrentFrameNumber = LyN::Events::EVE_GetCurrentFrameNumber;
    t.EVE_Skip = LyN::Events::EVE_Skip;
    t.DYN_FlagsSet = LyN::Dynamics::DYN_FlagsSet;
    t.DYN_FrictionGet = LyN::Dynamics::DYN_FrictionGet;
    t.DYN_FrictionModel_MinSpeedSet = LyN::Dynamics::DYN_FrictionModel_MinSpeedSet;
    t.DYN_FrictionModel_MinTractionSet = LyN::Dynamics::DYN_FrictionModel_MinTractionSet;
    t.DYN_FrictionModel_TimeToStopSet = LyN::Dynamics::DYN_FrictionModel_TimeToStopSet;
    t.DYN_FrictionSet = LyN::Dynamics::DYN_FrictionSet;
    t.DYN_GravitySet = LyN::Dynamics::DYN_GravitySet;
    t.DYN_HasGroundReport = LyN::Dynamics::DYN_HasGroundReport;
    t.DYN_HasWallReport = LyN::Dynamics::DYN_HasWallReport;
    t.DYN_MaxRecSet = LyN::Dynamics::DYN_MaxRecSet;
    t.DYN_MaxStepSet = LyN::Dynamics::DYN_MaxStepSet;
    t.DYN_ReportGetI = LyN::Dynamics::DYN_ReportGetI;
    t.DYN_ReportGetV = LyN::Dynamics::DYN_ReportGetV;
    t.DYN_SpeedGet = LyN::Dynamics::DYN_SpeedGet;

    t.DYN_SpeedSet = LyN::Dynamics::DYN_SpeedSet;
    t.DYN_TractionGet = LyN::Dynamics::DYN_TractionGet;
    t.DYN_TractionSet = LyN::Dynamics::DYN_TractionSet;
    t.DYN_CrossableSet = LyN::Dynamics::DYN_CrossableSet;
    t.DYN_UnColAdd = LyN::Dynamics::DYN_UnColAdd;
    t.DYN_ZDMTypeGet = LyN::Dynamics::DYN_ZDMTypeGet;
    t.NET_GetNodeCount = LyN::NodeNetwork::NET_GetNodeCount;
    t.NET_NodeGetObj = LyN::NodeNetwork::NET_NodeGetObj;
    t.NET_NodeGetPos = LyN::NodeNetwork::NET_NodeGetPos;
    t.NET_ShortPathDijkstra = LyN::NodeNetwork::NET_ShortPathDijkstra;
    t.MDF_GetType = LyN::Objects::MDF_GetType;
    t.OBJ_MdfByRankGet = LyN::Objects::OBJ_MdfByRankGet;
    t.OBJ_MdfCountGet = LyN::Objects::OBJ_MdfCountGet;

    t.LST_ObjectGet = LyN::World::LST_ObjectGet;
    t.LST_ObjectNbGet = LyN::World::LST_ObjectNbGet;
    t.TBL_NumShapeObjsGet = LyN::Tables::TBL_NumShapeObjsGet;
    t.TBL_ShapeObjsGet = LyN::Tables::TBL_ShapeObjsGet;
    t.VIS_DrawMaskGet = LyN::K3D::VIS_DrawMaskGet;
    t.VIS_DrawMaskSet = LyN::K3D::VIS_DrawMaskSet;
    t.VIS_InstanceColorSet = LyN::K3D::VIS_InstanceColorSet;
    t.VIS_InstanceExtraSet = LyN::K3D::VIS_InstanceExtraSet;
    t.VIS_MaterialGet = LyN::K3D::VIS_MaterialGet;
    t.STR_DisplayViewport_W = LyN::Strings::STR_DisplayViewport_W;
    t.STR_InsText_W = LyN::Strings::STR_InsText_W;
    t.STR_MaterialSet = LyN::Strings::STR_MaterialSet;
    t.MAT_SubCountGet = LyN::K3D::MAT_SubCountGet;

    t.MATANIM_CreateInstanceAnim = LyN::K3D::MATANIM_CreateInstanceAnim;
    t.MATANIM_CreateInstanceAnimSpec = LyN::K3D::MATANIM_CreateInstanceAnimSpec;
    t.MATANIM_GetFloat = LyN::K3D::MATANIM_GetFloat;
    t.MATANIM_GetInt = LyN::K3D::MATANIM_GetInt;
    t.MATANIM_SetFloat = LyN::K3D::MATANIM_SetFloat;
    t.MATANIM_SetInt = LyN::K3D::MATANIM_SetInt;
    t.MATANIM_CustomBitsGet = LyN::K3D::MATANIM_CustomBitsGet;
    t.MATANIM_TestType = LyN::K3D::MATANIM_TestType;
    t.MATANIM_CustomBitsGetInst = LyN::K3D::MATANIM_CustomBitsGetInst;
    t.MATANIM_AddProjDesc = LyN::K3D::MATANIM_AddProjDesc;
    t.MATANIM_AddHole = LyN::K3D::MATANIM_AddHole;
    t.MDF_ControlApplySet = LyN::Objects::MDF_ControlApplySet;
    t.OBJ_IsRender = LyN::Objects::OBJ_IsRender;
    t.OBJ_OldPosGet = LyN::Objects::OBJ_OldPosGet;
    t.SKL_BoneExists = LyN::Skeleton::SKL_BoneExists;
    t.DYN_UnColRemove = LyN::Dynamics::DYN_UnColRemove;
    t.DYN_WallCosAngleSet = LyN::Dynamics::DYN_WallCosAngleSet;
    t.DYN_ZDMFlagsSet = LyN::Dynamics::DYN_ZDMFlagsSet;
    t.DYN_ZDMGlobalPosGet = LyN::Dynamics::DYN_ZDMGlobalPosGet;
    t.DYN_ZDMLocalPosGet = LyN::Dynamics::DYN_ZDMLocalPosGet;
    t.DYN_ZDMLocalPosSet = LyN::Dynamics::DYN_ZDMLocalPosSet;
    t.DYN_ZDMSizeGet = LyN::Dynamics::DYN_ZDMSizeGet;
    t.DYN_ZDMSizeSet = LyN::Dynamics::DYN_ZDMSizeSet;
    t.IO_KeyboardKeyPressed = LyN::Input::IO_KeyboardKeyPressed;
    t.IO_MouseButtonPressed = LyN::Input::IO_MouseButtonPressed;

    t.IO_MouseMove = LyN::Input::IO_MouseMove;
    t.MDF_Getf = LyN::Objects::MDF_Getf;
    t.MDF_OwnerGet = LyN::Objects::MDF_OwnerGet;
    t.MDF_Setf = LyN::Objects::MDF_Setf;
    t.LIG_TypeGet = LyN::K3D::LIG_TypeGet;
    t.MDF_Seti = LyN::Objects::MDF_Seti;
    t.MDF_Setv = LyN::Objects::MDF_Setv;
    t.MTH_FloatCurve = LyN::Math::MTH_FloatCurve;
    t.MTH_FloatCurveMaxXGet = LyN::Math::MTH_FloatCurveMaxXGet;
    t.MTH_FloatCurveMaxYGet = LyN::Math::MTH_FloatCurveMaxYGet;
    t.MTH_FloatCurveMinXGet = LyN::Math::MTH_FloatCurveMinXGet;
    t.MTH_M44FromRotation = LyN::Math::MTH_M44FromRotation;
    t.MTH_VecBlendRotate = LyN::Math::MTH_VecBlendRotate;

    t.MTH_FloatAbs = LyN::Math::MTH_FloatAbs;
    t.MTH_FloatNullEpsilon = LyN::Math::MTH_FloatNullEpsilon;
    t.MTH_FloatBlend = LyN::Math::MTH_FloatBlend;
    t.MTH_FloatMax = LyN::Math::MTH_FloatMax;
    t.MTH_FloatMin = LyN::Math::MTH_FloatMin;
    t.MTH_IntAbs = LyN::Math::MTH_IntAbs;
    t.MTH_IntRand = LyN::Math::MTH_IntRand;
    t.MTH_VecDistance = LyN::Math::MTH_VecDistance;
    t.OBJ_ControlApplySet = LyN::Objects::OBJ_ControlApplySet;
    t.OBJ_ControlRenderSet = LyN::Objects::OBJ_ControlRenderSet;
    t.TBL_SetShape = LyN::Tables::TBL_SetShape;
    t.TBL_ObjGetById = LyN::Tables::TBL_ObjGetById;
    t.TBL_DuplicateShapeObj = LyN::Tables::TBL_DuplicateShapeObj;

    t.TBL_NumShapesGet = LyN::Tables::TBL_NumShapesGet;
    t.OBJ_ApplyRankGet = LyN::Objects::OBJ_ApplyRankGet;
    t.OBJ_ApplyRankSet = LyN::Objects::OBJ_ApplyRankSet;
    t.OBJ_CustomBitsGet = LyN::Objects::OBJ_CustomBitsGet;
    t.OBJ_CustomBitsSet = LyN::Objects::OBJ_CustomBitsSet;
    t.OBJ_Duplicate = LyN::Objects::OBJ_Duplicate;
    t.OBJ_DuplicatePosSet = LyN::Objects::OBJ_DuplicatePosSet;
    t.OBJ_BankingSet = LyN::Objects::OBJ_BankingSet;
    t.OBJ_ScaleSet = LyN::Objects::OBJ_ScaleSet;
    t.OBJ_BVCenterGet = LyN::Objects::OBJ_BVCenterGet;
    t.OBJ_BVView3Dto2DRect = LyN::Objects::OBJ_BVView3Dto2DRect;
    t.OBJ_OwnerGet = LyN::Objects::OBJ_OwnerGet;
    t.MDF_Geti = LyN::Objects::MDF_Geti;
    t.PAR_AreAllSubFXDead = LyN::Particles::PAR_AreAllSubFXDead;
    t.PAR_NumActiveGet = LyN::Particles::PAR_NumActiveGet;
    t.PAR_SubFX_Setf = LyN::Particles::PAR_SubFX_Setf;
    t.PAR_SubFX_Seti = LyN::Particles::PAR_SubFX_Seti;
    t.PAR_SubFX_Geti = LyN::Particles::PAR_SubFX_Geti;
    t.OBJ_MDFGet = LyN::Objects::OBJ_MDFGet;
    t.OBJ_MDFGetByID = LyN::Objects::OBJ_MDFGetByID;
    t.OBJ_PosSetCut = LyN::Objects::OBJ_PosSetCut;
    t.OBJ_VecGlobalToLocal = LyN::Objects::OBJ_VecGlobalToLocal;
    t.OBJ_VecLocalToGlobal = LyN::Objects::OBJ_VecLocalToGlobal;
    t.SND_InstanceIsPlaying = LyN::Sound::SND_InstanceIsPlaying;
    t.SND_InstanceStop = LyN::Sound::SND_InstanceStop;

    t.SND_InstanceRqPlay = LyN::Sound::SND_InstanceRqPlay;
    t.SND_Play = LyN::Sound::SND_Play;
    t.SND_Stop = LyN::Sound::SND_Stop;
    t.TIME_Get = LyN::Time::TIME_Get;
    t.TIME_GetDT = LyN::Time::TIME_GetDT;
    t.SKL_OwnerGet = LyN::Skeleton::SKL_OwnerGet;
    t.SKL_GlobalGet = LyN::Skeleton::SKL_GlobalGet;
    t.SKL_GlobalSet = LyN::Skeleton::SKL_GlobalSet;
    t.SKL_LocalSightGet = LyN::Skeleton::SKL_LocalSightGet;
    t.SKL_LocalHorizonGet = LyN::Skeleton::SKL_LocalHorizonGet;
    t.SKL_LocalRotationSet = LyN::Skeleton::SKL_LocalRotationSet;
    t.SKL_LocalBankingGet = LyN::Skeleton::SKL_LocalBankingGet;
    t.SKL_GlobalBankingGet = LyN::Skeleton::SKL_GlobalBankingGet;
    t.SKL_OwnerSet = LyN::Skeleton::SKL_OwnerSet;
    t.SKL_GlobalTranslationGet = LyN::Skeleton::SKL_GlobalTranslationGet;
    t.SKL_GlobalTranslationSet = LyN::Skeleton::SKL_GlobalTranslationSet;
    t.SKL_GlobalRotationGet = LyN::Skeleton::SKL_GlobalRotationGet;
    t.SKL_GlobalRotationSet = LyN::Skeleton::SKL_GlobalRotationSet;
    t.SKL_OwnerTranslationGet = LyN::Skeleton::SKL_OwnerTranslationGet;
    t.SKL_OwnerTranslationSet = LyN::Skeleton::SKL_OwnerTranslationSet;
    t.SKL_LocalGet = LyN::Skeleton::SKL_LocalGet;
    t.SKL_LocalSet = LyN::Skeleton::SKL_LocalSet;
    t.SKL_GlobalHorizonGet = LyN::Skeleton::SKL_GlobalHorizonGet;
    t.SKL_GlobalSightGet = LyN::Skeleton::SKL_GlobalSightGet;
    t.SKL_RankByChannelGet = LyN::Skeleton::SKL_RankByChannelGet;

    t.ACT_ActionCustomBitGet = LyN::Actions::ACT_ActionCustomBitGet;
    t.ACT_ActionExists = LyN::Actions::ACT_ActionExists;
    t.ACT_CurActionNodeSet = LyN::Actions::ACT_CurActionNodeSet;
    t.ACT_TreeVarFloatSet = LyN::Actions::ACT_TreeVarFloatSet;
    t.ACT_NodeActionIsFinished = LyN::Actions::ACT_NodeActionIsFinished;
    t.OBJ_MdfCountGetByType = LyN::Objects::OBJ_MdfCountGetByType;
    t.ZDE_OverlapBvPos = LyN::Zones::ZDE_OverlapBvPos;
    t.ACT_NodeActionIsTransition = LyN::Actions::ACT_NodeActionIsTransition;
    t.ACT_NodeActionNextGet = LyN::Actions::ACT_NodeActionNextGet;
    t.ACT_TreeVarExists = LyN::Actions::ACT_TreeVarExists;
    t.ACT_ItemCurGet = LyN::Actions::ACT_ItemCurGet;
    t.ACT_ActionItemsNbGet = LyN::Actions::ACT_ActionItemsNbGet;
    t.ACT_CurNumSignalsGet = LyN::Actions::ACT_CurNumSignalsGet;
    t.ACT_CurSignalIdIdGet = LyN::Actions::ACT_CurSignalIdIdGet;
    t.ACT_CurSignalTypeGet = LyN::Actions::ACT_CurSignalTypeGet;
    t.ACT_CurSignalWeightGet = LyN::Actions::ACT_CurSignalWeightGet;
    t.ACT_CurSignalLengthGet = LyN::Actions::ACT_CurSignalLengthGet;
    t.ACT_CurSignalFlagsGet = LyN::Actions::ACT_CurSignalFlagsGet;
    t.ACT_CurSignalInvokingActionGet = LyN::Actions::ACT_CurSignalInvokingActionGet;
    t.ACT_CurSignalSoundIdGet = LyN::Actions::ACT_CurSignalSoundIdGet;
    t.ACT_CurSignalSoundIsStopOnOut = LyN::Actions::ACT_CurSignalSoundIsStopOnOut;
    t.ACT_CurSignalSoundModifierRankGet = LyN::Actions::ACT_CurSignalSoundModifierRankGet;
    t.ACT_CurSignalSoundChannelGet = LyN::Actions::ACT_CurSignalSoundChannelGet;
    t.ACT_CurSignalSoundBankGet = LyN::Actions::ACT_CurSignalSoundBankGet;
    t.SND_InstanceParamSet = LyN::Sound::SND_InstanceParamSet;

    // The doors (docs/gpe/doors.md, stage 1)
    t.DYN_FlagsGet = LyN::Dynamics::DYN_FlagsGet;
    t.MDF_ControlRenderSet = LyN::Objects::MDF_ControlRenderSet;
    t.MDF_IsApply = LyN::Objects::MDF_IsApply;
    t.OBJ_BankingInitGet = LyN::Objects::OBJ_BankingInitGet;
    t.OBJ_IsApply = LyN::Objects::OBJ_IsApply;
    t.OBJ_IsDuplicated = LyN::Objects::OBJ_IsDuplicated;
    t.OBJ_PosInitGet = LyN::Objects::OBJ_PosInitGet;
    t.OBJ_RenderRankGet = LyN::Objects::OBJ_RenderRankGet;
    t.OBJ_ControlOldPosSet = LyN::Objects::OBJ_ControlOldPosSet;
    t.OBJ_ControlSet = LyN::Objects::OBJ_ControlSet;
    t.OBJ_ObjRefGet = LyN::Objects::OBJ_ObjRefGet;
    t.OBJ_MdfMergeById = LyN::Objects::OBJ_MdfMergeById;
    t.OBJ_DestroyRequest = LyN::Objects::OBJ_DestroyRequest;
    t.SCR_ObjRefResolve = LyN::Script::SCR_ObjRefResolve;
    t.TBL_LinkCreate = LyN::Tables::TBL_LinkCreate;
    t.TBL_LinkDestroy = LyN::Tables::TBL_LinkDestroy;
    t.TBL_LinkExists = LyN::Tables::TBL_LinkExists;
    t.OBJ_RenderRankSet = LyN::Objects::OBJ_RenderRankSet;
    t.OBJ_SightInitGet = LyN::Objects::OBJ_SightInitGet;
    t.OBJ_SightGet = LyN::Objects::OBJ_SightGet;

    // The zombies' perception (docs/gameplay/zombies.md 5)
    t.OBJ_IsDying = LyN::Objects::OBJ_IsDying;
    t.OBJ_PosGet = LyN::Objects::OBJ_PosGet;
    t.MTH_VecNorm = LyN::Math::MTH_VecNorm;

    // The minimap (docs/gameplay/minimap.md)
    t.MTH_VecNullEpsilon = LyN::Math::MTH_VecNullEpsilon;
    t.MTH_IntMax = LyN::Math::MTH_IntMax;
    t.MTH_IntMin = LyN::Math::MTH_IntMin;
    t.OBJ_BVMaxGet = LyN::Objects::OBJ_BVMaxGet;
    t.OBJ_BVMinGet = LyN::Objects::OBJ_BVMinGet;
    t.ZDE_TypeGet = LyN::Zones::ZDE_TypeGet;
    t.SCR_AddFilter = LyN::Script::SCR_AddFilter;
    t.ZDE_OverlapSnPBvBvGetAllObj = LyN::Zones::ZDE_OverlapSnPBvBvGetAllObj;
    t.ZDE_OverlapSnPBvPosGetAllObj = LyN::Zones::ZDE_OverlapSnPBvPosGetAllObj;

    // The zombies' locomotion and steering (docs/gameplay/zombies.md 6.4, 6.5, 7.4)
    t.ACT_CurIsBlending = LyN::Actions::ACT_CurIsBlending;
    t.ACT_ItemSpeedGet = LyN::Actions::ACT_ItemSpeedGet;
    t.ACT_NodeMBMoveGet = LyN::Actions::ACT_NodeMBMoveGet;
    t.DYN_ZDMFlagsGet = LyN::Dynamics::DYN_ZDMFlagsGet;
    t.MDF_IDGet = LyN::Objects::MDF_IDGet;
    t.MTH_FloatCos = LyN::Math::MTH_FloatCos;
    t.MTH_FloatRand = LyN::Math::MTH_FloatRand;
    t.MTH_IntRandSeed = LyN::Math::MTH_IntRandSeed;  // the horde's spawn points (rabbids::AI_Horde)
    t.MTH_RandSeedSet = LyN::Math::MTH_RandSeedSet;   // the AI director's start (rabbids::AIDirector)
    t.ZDE_CustomBitsGet = LyN::Zones::ZDE_CustomBitsGet;
    t.ZDE_CustomBitsSet = LyN::Zones::ZDE_CustomBitsSet;
    t.ZDE_GlobalPosGet = LyN::Zones::ZDE_GlobalPosGet;
    t.ZDE_LayerSet = LyN::Zones::ZDE_LayerSet;
    t.ZDE_OverlapSnPBvBvGetAllMdf = LyN::Zones::ZDE_OverlapSnPBvBvGetAllMdf;
    t.ZDE_SizeGet = LyN::Zones::ZDE_SizeGet;
    t.ZDE_SizeSet = LyN::Zones::ZDE_SizeSet;

    // Melee (docs/gameplay/melee.md, stage 1)
    t.ACT_KitMerge = LyN::Actions::ACT_KitMerge;
    t.ACT_ActionDurationGet = LyN::Actions::ACT_ActionDurationGet;
    t.IO_KeyboardKeyJustPressed = LyN::Input::IO_KeyboardKeyJustPressed;
    t.IO_KeyboardKeyJustReleased = LyN::Input::IO_KeyboardKeyJustReleased;
    t.IO_MouseButtonJustPressed = LyN::Input::IO_MouseButtonJustPressed;
    t.IO_MouseButtonJustReleased = LyN::Input::IO_MouseButtonJustReleased;
    t.OBJ_HieSetFather = LyN::Objects::OBJ_HieSetFather;
    t.OBJ_HieGetFather = LyN::Objects::OBJ_HieGetFather;
    t.OBJ_SetViewportVisibility = LyN::Objects::OBJ_SetViewportVisibility;
    t.OBJ_HieResetFather = LyN::Objects::OBJ_HieResetFather;
    t.OBJ_Rejoin = LyN::Objects::OBJ_Rejoin;
    t.OBJ_RejoinAndOrient = LyN::Objects::OBJ_RejoinAndOrient;
    t.TIME_Elapsed = LyN::Time::TIME_Elapsed;

    t.TBL_LinkOffsetSet = LyN::Tables::TBL_LinkOffsetSet;
    t.ZDE_LocalPosGet = LyN::Zones::ZDE_LocalPosGet;
    t.ZDE_GetMin = LyN::Zones::ZDE_GetMin;
    t.ZDE_GetMax = LyN::Zones::ZDE_GetMax;
    t.WOR_PauseApply = LyN::World::WOR_PauseApply;
    t.WOR_UnPauseApply = LyN::World::WOR_UnPauseApply;
    t.WOR_Reinit = LyN::World::WOR_Reinit;
    t.WOR_PauseIsActive = LyN::World::WOR_PauseIsActive;
    t.WOR_MDFGetByID = LyN::World::WOR_MDFGetByID;
    t.WOR_CountGet = LyN::World::WOR_CountGet;
    t.WOR_MDFGetByIndex = LyN::World::WOR_MDFGetByIndex;
    t.ViD_SectoUpdateApply = LyN::World::ViD_SectoUpdateApply;
    t.OBJ_IsLoaded = LyN::World::OBJ_IsLoaded;

    return t;
}

}  // namespace

const ::ai::AIFunctionTable& functionTable() {
    static const ::ai::AIFunctionTable table = build();
    return table;
}

}  // namespace LyN::AiNative
