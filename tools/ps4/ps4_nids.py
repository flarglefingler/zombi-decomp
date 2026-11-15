#!/usr/bin/env python3
"""PS4 import names: the NID algorithm and a table of the imports of a PS4 SELF/PRX, per library.

A PS4 module imports a system function by NID, not by name: the dynamic symbol is `<NID>#<library id>#<module id>`
and the NID is the first 8 bytes of SHA-1(name + a fixed 16-byte salt), byte-reversed, in base64 with `/` replaced by
`-` and the `=` padding dropped (documented by the homebrew scene; checked here against the file itself: the NID of
`memcpy` is `Q3VBxCXhUHs` and the prx imports exactly that symbol).

    tools/ps4/ps4_nids.py FILE        imports per library, with the name where it is one of the public libc/kernel names
                                      listed below (the NID of a candidate is computed, never looked up)

The candidate list is plain public C library and POSIX names; a NID that matches none stays a NID. Nothing is written.
"""
import base64
import collections
import hashlib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ps4_self import PS4File  # noqa: E402

SALT = bytes.fromhex("518D64A635DED8C1E6B039B1C3E55230")
ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-"  # a module/library id is one index into it

CANDIDATES = """
memcpy memmove memset memcmp memchr strlen strcmp strncmp strcpy strncpy strcat strncat strchr strrchr strstr strtok
strtol strtoul strtoll strtoull strtod strtof atoi atol atof abs labs fabs fabsf floor floorf ceil ceilf sqrt sqrtf
sin sinf cos cosf tan tanf atan atanf atan2 atan2f asin asinf acos acosf exp expf log logf log10 pow powf fmod fmodf
sprintf snprintf vsnprintf vsprintf vfprintf printf fprintf puts putchar fputs fputc fgets fopen fclose fread fwrite
fseek ftell fflush sscanf malloc calloc realloc free memalign posix_memalign aligned_alloc qsort bsearch rand srand
time clock gettimeofday localtime gmtime mktime strftime isalpha isdigit isspace isupper islower toupper tolower
getenv setenv exit abort atexit longjmp setjmp pthread_create pthread_join pthread_mutex_lock pthread_mutex_unlock
pthread_mutex_init pthread_mutex_destroy pthread_cond_wait pthread_cond_signal pthread_cond_broadcast pthread_self
pthread_key_create pthread_getspecific pthread_setspecific pthread_once pthread_attr_init sem_init sem_wait sem_post
sem_destroy usleep sleep nanosleep sched_yield open close read write lseek stat fstat mkdir rmdir unlink rename
opendir readdir closedir wcslen wcscpy wcscmp wcsncmp wcsncpy mbstowcs wcstombs towlower towupper swprintf vswprintf
_Znwm _Znam _ZdlPv _ZdaPv _ZnwmRKSt9nothrow_t _ZnamRKSt9nothrow_t _ZdlPvRKSt9nothrow_t __cxa_atexit __cxa_pure_virtual
__stack_chk_fail __stack_chk_guard sceKernelUsleep sceKernelGetProcessTime sceKernelGetProcessTimeCounter
sceKernelGetProcessTimeCounterFrequency sceKernelCreateEqueue sceKernelDeleteEqueue sceKernelWaitEqueue
sceKernelAllocateDirectMemory sceKernelMapDirectMemory sceKernelReleaseDirectMemory sceKernelGetDirectMemorySize
sceKernelOpen sceKernelClose sceKernelRead sceKernelWrite sceKernelLseek sceKernelStat sceKernelFstat
sceKernelCreateSema sceKernelDeleteSema sceKernelWaitSema sceKernelSignalSema sceKernelCreateEventFlag
sceKernelSetEventFlag sceKernelWaitEventFlag sceKernelGetCurrentCpu sceKernelIsNeoMode sceKernelSleep sceKernelLoadStartModule
sceKernelDlsym sceKernelGetModuleInfo scePthreadCreate scePthreadJoin scePthreadSelf scePthreadMutexLock
scePthreadMutexUnlock scePthreadMutexInit scePthreadMutexDestroy scePthreadCondWait scePthreadCondSignal
scePthreadCondBroadcast scePthreadYield scePthreadSetaffinity scePthreadAttrInit scePthreadAttrSetstacksize
scePthreadRename sceKernelUsleep sceKernelGettimeofday sceKernelClockGettime sceRtcGetCurrentTick sceRtcGetCurrentClock
sceRtcGetCurrentClockLocalTime sceRtcGetTick sceRtcSetTick sceRtcTickAddSeconds sceRtcGetDayOfWeek sceRtcGetTickResolution
scePadInit scePadOpen scePadClose scePadReadState scePadRead scePadSetVibration scePadSetLightBar scePadGetControllerInformation
sceUserServiceInitialize sceUserServiceGetInitialUser sceUserServiceGetLoginUserIdList sceUserServiceGetUserName
sceSysmoduleLoadModule sceSysmoduleUnloadModule sceSysmoduleIsLoaded sceVideoOutOpen sceVideoOutClose
sceVideoOutSetBufferAttribute sceVideoOutRegisterBuffers sceVideoOutSubmitFlip sceVideoOutAddFlipEvent
sceAudioOutInit sceAudioOutOpen sceAudioOutClose sceAudioOutOutput sceAudioOutOutputs sceAudioOutSetVolume
sceSaveDataInitialize sceSaveDataMount sceSaveDataUmount sceSaveDataDirNameSearch sceSaveDataDelete sceSaveDataSetParam
sceSaveDataGetParam sceSaveDataGetMountInfo sceSaveDataTransferringMount sceSaveDataSetupSaveDataMemory
sceSaveDataGetSaveDataMemory sceSaveDataSetSaveDataMemory sceCommonDialogInitialize sceCommonDialogUpdateStatus
sceSystemServiceGetStatus sceSystemServiceReceiveEvent sceSystemServiceParamGetInt sceSystemServiceHideSplashScreen
sceSystemServiceGetDisplaySafeAreaInfo sceNetInit sceNetTerm sceNetSocket sceNetSocketClose sceNetConnect sceNetSend
sceNetRecv sceNetSendto sceNetRecvfrom sceNetBind sceNetListen sceNetAccept sceNetSetsockopt sceNetGetsockopt sceNetPoolCreate
sceNetPoolDestroy sceNetHtons sceNetHtonl sceNetNtohs sceNetNtohl sceNetInetPton sceNetInetNtop sceNetResolverCreate
sceNetResolverDestroy sceNetResolverStartNtoa sceNetCtlInit sceNetCtlTerm sceNetCtlGetInfo sceNetCtlGetState
sceNetCtlRegisterCallback sceNetCtlUnregisterCallback sceNetEpollCreate sceNetEpollWait sceNetEpollControl
sceNetEpollDestroy sceNetSetBlock sceNetShutdown sceNetErrnoLoc sceNetGetsockname sceNetGetpeername
sceHttpInit sceHttpTerm sceHttpCreateTemplate sceHttpDeleteTemplate sceHttpCreateConnectionWithURL sceHttpCreateRequestWithURL
sceHttpSendRequest sceHttpReadData sceHttpGetStatusCode sceHttpDeleteRequest sceHttpDeleteConnection
sceSslInit sceSslTerm sceUltInitialize sceUltFinalize sceFiosInitialize sceFiosTerminate sceFiosFileReadSync
sceFiosFileGetSizeSync sceFiosFileExistsSync sceFiosFileWriteSync sceFiosFileReadAsync sceFiosFileOpenSync sceFiosFileCloseSync
sceNgs2Init sceNgs2SystemCreate sceNgs2SystemDestroy sceNgs2SystemRender sceNgs2RackCreate sceNgs2VoiceGetState sceNgs2VoiceKickEvent
sceNgs2VoiceControl sceNgs2VoiceGetStateFlags sceNgs2GeomResetListenerParam sceNgs2GeomApply sceNgs2RackGetVoiceHandle sceNgs2RackDestroy
sceNgs2ReportRegisterHandler sceNgs2ReportUnregisterHandler sceNgs2SystemGetInfo sceNgs2RackQueryBufferSize
sceAppContentInitialize sceAppContentGetAddcontInfoList sceAppContentGetEntitlementKey sceAppContentAppParamGetInt
sceAppContentAddcontMount sceAppContentAddcontUnmount sceAppContentGetAddcontInfo sceAppContentTemporaryDataMount2
sceNpInit sceNpTerm sceNpCheckCallback sceNpGetAccountId sceNpGetOnlineId sceNpTrophyCreateContext sceNpTrophyUnlockTrophy
sceNpTrophyCreateHandle sceNpTrophyRegisterContext sceNpTrophyDestroyContext sceNpTrophyDestroyHandle sceNpTrophyGetGameInfo
sceNpTrophyGetTrophyInfo sceNpTrophyGetTrophyUnlockState sceNpSetNpTitleId sceNpRegisterStateCallback sceNpRegisterStateCallbackA
sceNpGetState sceNpCheckPlus sceNpAuthCreateRequest sceNpAuthDeleteRequest sceNpAuthGetAuthorizationCode
sceNpWebApiInitialize sceNpWebApiTerminate sceNpWebApiCreateContext sceNpWebApiDeleteContext sceNpWebApiCreateRequest
sceNpWebApiSendRequest sceNpWebApiDeleteRequest sceNpWebApiReadData sceNpWebApiCreatePushEventFilter
sceNpWebApiCreateHandle sceNpWebApiDeleteHandle sceNpWebApiCreateServicePushEventFilter sceNpWebApiRegisterPushEventCallback
sceNpMatching2Init sceNpMatching2Term sceNpMatching2CreateContext sceNpMatching2DestroyContext sceNpMatching2ContextStart
sceNpMatching2ContextStop sceNpMatching2SetDefaultRequestOptParam sceNpMatching2GetServerIdListLocal
sceNpScoreInit sceNpScoreTerm sceNpScoreCreateNpTitleCtx sceNpScoreCreateTransactionCtx sceNpScoreDeleteNpTitleCtx
sceNpScoreDeleteTransactionCtx sceNpScoreRecordScore sceNpScoreGetRankingByRange sceNpScoreGetRankingByNpId
sceNpTusInit sceNpTusTerm sceNpTusCreateNpTitleCtx sceNpTusCreateRequest sceNpTusDeleteNpTitleCtx sceNpTusDeleteRequest
sceNpUtilBitCompareNpId sceNpUtilCmpNpId sceNpUtilCanonicalizeNpIdForPs4 sceNpUtilCmpNpIdInOrder
sceNpCommerceDialogInitialize sceNpCommerceDialogOpen sceNpCommerceDialogUpdateStatus sceNpCommerceDialogTerminate
sceNpSnsFacebookDialogInitialize sceNpSnsFacebookDialogOpen sceNpSnsFacebookDialogUpdateStatus sceNpSnsFacebookDialogTerminate
sceNpSnsFacebookDialogGetResult sceNpSnsFacebookDialogClose
sceSaveDataDialogInitialize sceSaveDataDialogOpen sceSaveDataDialogUpdateStatus sceSaveDataDialogTerminate
sceSaveDataDialogProgressBarSetValue sceSaveDataDialogGetResult sceSaveDataDialogClose sceSaveDataDialogIsReadyToDisplay
sceErrorDialogInitialize sceErrorDialogOpen sceErrorDialogUpdateStatus sceErrorDialogTerminate sceErrorDialogClose
sceInvitationDialogInitialize sceInvitationDialogOpen sceInvitationDialogUpdateStatus sceInvitationDialogTerminate
sceInvitationDialogClose sceInvitationDialogGetResult sceGameCustomDataDialogInitialize sceGameCustomDataDialogOpen
sceGameCustomDataDialogTerminate sceGameCustomDataDialogUpdateStatus sceGameCustomDataDialogGetResult
sceWebBrowserDialogInitialize sceWebBrowserDialogOpen sceWebBrowserDialogUpdateStatus sceWebBrowserDialogTerminate
sceWebBrowserDialogClose sceWebBrowserDialogGetResult sceRandomGetRandomNumber
scePlayGoInitialize scePlayGoTerminate scePlayGoOpen scePlayGoClose scePlayGoGetLocus scePlayGoSetToDoList scePlayGoGetProgress
scePlayGoPrefetch scePlayGoGetEta scePlayGoGetInstallSpeed scePlayGoSetInstallSpeed scePlayGoGetLanguageMask scePlayGoSetLanguageMask
scePlayGoGetToDoList scePlayGoSetChunkIdToLocus scePlayGoGetChunkInfo
"""


def nid(name):
    """The NID string of a function name."""
    digest = hashlib.sha1(name.encode() + SALT).digest()[:8][::-1]
    return base64.b64encode(digest).decode().rstrip("=").replace("/", "-")


def candidate_names():
    return sorted(set(CANDIDATES.split()))


def imports(pf):
    """Per library name: the list of NIDs imported through it (from the dynamic symbol table and the SCE tags)."""
    import struct
    tb = pf.dyn_tables()
    if tb is None:
        return {}
    d = pf.data

    def string(off):
        return pf.cstr(tb["strtab"] + off).decode("latin1")

    libs = {}
    for ph in pf.phdrs:
        if ph["type"] != 2:
            continue
        base = pf.seg_file_off(ph)
        for i in range(ph["filesz"] // 16):
            tag, val = struct.unpack_from("<QQ", d, base + 16 * i)
            if tag == 0:
                break
            if tag == 0x61000015:  # SCE_IMPORT_LIB: (library id << 48) | string offset
                libs[(val >> 48) & 0xffff] = string(val & 0xffffffff)
    out = collections.defaultdict(list)
    for sym in pf.symbols()[1:]:
        parts = string(sym[0]).split("#")
        if len(parts) == 3 and parts[1] in ALPHABET:
            out[libs.get(ALPHABET.index(parts[1]), "?")].append(parts[0])
    return out


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    known = {nid(n): n for n in candidate_names()}
    total = resolved = 0
    for lib, ids in sorted(imports(PS4File(sys.argv[1])).items()):
        names = [known.get(i) for i in ids]
        total += len(ids)
        resolved += sum(1 for n in names if n)
        print("%-30s %4d imports, %3d resolved" % (lib, len(ids), sum(1 for n in names if n)))
    print("total %d imports, %d resolved to a public name" % (total, resolved))
    return 0


if __name__ == "__main__":
    sys.exit(main())
