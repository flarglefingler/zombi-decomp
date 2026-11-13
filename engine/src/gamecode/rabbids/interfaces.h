#pragma once

#include "abi/ai_engine_interface.h"
#include "abi/ai_function_table.h"
#include "abi/display.h"
#include "abi/io.h"
#include "abi/fire.h"
#include "abi/loading.h"
#include "abi/msvcr110.h"
#include "abi/savegame.h"
#include "abi/lyn_user_manager.h"
#include "abi/navigation.h"
#include "abi/physics.h"
#include "abi/reflx.h"
#include "abi/slib_ai.h"
#include "abi/snf_interface.h"
#include "abi/snk_interface.h"
#include "abi/snl_interface.h"
#include "abi/texts.h"
#include "abi/texture_projector.h"
#include "abi/boot_environment.h"

// The engine's interfaces as the gamecode keeps them: rabbids_Library_start (rabbids/library.cpp)
// asks the registry for each by name and fills these, the DLL's globals (named as
// tools/ghidra/ZombiApplyNames.java names them). The gamecode reaches the engine only through
// them.
namespace rabbids {

extern const ai::AIFunctionTable* g_AIFunctionTable;                         // 0x1035C308
extern io::Interface* g_io_Interface;                                       // the pad tests' LyN IO interface
extern ai::EngineInterface* g_ai_EngineInterface;                            // 0x1035C2E4
extern physics::Interface* g_physics_Interface;                              // 0x1039A0B8
extern reflx::ClassRegistratorInterface* g_reflx_ClassRegistratorInterface;  // 0x1035C2F8
extern reflx::IdentifiableServicesInterface* g_reflx_IdentifiableServicesInterface;
extern LyNUserManagerInterface* g_LyNUserManagerInterface;                   // 0x1039A0CC
extern slib::ai* g_slib_ai;                                                  // 0x1039A0DC
extern snk::Interface* g_snk_Interface;                                      // 0x1039A11C
extern snf::Interface* g_snf_Interface;                                      // 0x1039A120
extern snl::Interface* g_snl_Interface;                                      // 0x1039A124
extern TeXTs::DialogSDK* g_TeXTs_DialogSDK_Interface;                        // (named by tools/ghidra)
extern navigation::Interface* g_navigation_Interface;                        // 0x1039A0BC
extern FIRe::FIRe_Interface* g_FIRe_FIRe_Interface;                          // 0x10397C80
extern K3D_TextureProjectorManager* g_Interface;                             // 0x1039A0B4 ("Interface")
extern loading::Interface* g_loading_Interface;                              // 0x1039A0E4
extern lynutils::DisplayInterface* g_lynutils_DisplayInterface;              // 0x10397C8C
extern savegame::SaveInterface* g_savegame_SaveInterface;                   // 0x1039A114
extern bootEnvironment::Interface* g_bootEnvironment_Interface;              // 0x1035C2E0
extern msvcr110::Interface* g_msvcr110_Interface;                            // [I] the CRT's rand() (T334)

}  // namespace rabbids
