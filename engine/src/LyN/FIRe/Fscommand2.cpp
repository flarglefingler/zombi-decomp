#include "FIRe/Fscommand2.h"

#include <cctype>
#include <cstring>

namespace LyN::FIRe {

namespace {

// 0xD05E28: Flash Lite's commands, as the table holds them (lower case but for getmaxvolumeLevel)
constexpr const char* kNames[58] = {
    "escape",
    "extendbacklightduration",
    "fullscreen",
    "get",
    "getactionscripttime",
    "getbatterylevel",
    "getcallerinfo",
    "getdateday",
    "getdatemonth",
    "getdateweekday",
    "getdateyear",
    "getdevice",
    "getdeviceid",
    "getframetime",
    "getfreeplayermemory",
    "getjpegdecodingtime",
    "getkeypressduration",
    "getlanguage",
    "getlocalelongdate",
    "getlocaleshortdate",
    "getlocaletime",
    "getmaxbatterylevel",
    "getmaxsignallevel",
    "getmaxvolumeLevel",
    "getmobilecarriercode",
    "getmobilenetworkcode",
    "getnetworkconnectionname",
    "getnetworkconnectstatus",
    "getnetworkgeneration",
    "getnetworkname",
    "getnetworkrequeststatus",
    "getnetworkstatus",
    "getplatform",
    "getpowersource",
    "getrenderingtime",
    "getsignallevel",
    "getsoftkeylocation",
    "gettimehours",
    "gettimeminutes",
    "gettimeseconds",
    "gettimezoneoffset",
    "gettotalplayermemory",
    "getvars",
    "getvolumelevel",
    "quit",
    "resetsoftkeys",
    "retrievefocus",
    "savefocus",
    "send",
    "set",
    "setfocusrectcolor",
    "setinputtexttype",
    "setquality",
    "setsoftkeys",
    "setvars",
    "startvibrate",
    "stopvibrate",
    "unescape",
};

}  // namespace

i32 fsCommand2Id(const std::string& name) {
    // the exe's binary search compares through a case-folding table (0xD08FA8): ASCII letters either way
    for (i32 i = 0; i < 58; i++) {
        const char* t = kNames[i];
        size_t k = 0;
        for (; k < name.size() && t[k]; k++)
            if (std::tolower(static_cast<unsigned char>(name[k])) != std::tolower(static_cast<unsigned char>(t[k])))
                break;
        if (k == name.size() && !t[k]) return i;
    }

    return kFsCommand2Unknown;
}

bool fsCommand2Fixed(i32 id, i32& answer) {
    switch (id) {
        // 0xB00FC0's cases that return -1 before anything else (no battery, signal, network or
        // volume to report), and those that fall to the end with the answer -1 unset
        case 0x05:
        case 0x15:
        case 0x16:
        case 0x17:
        case 0x1B:
        case 0x1C:
        case 0x1E:
        case 0x1F:
        case 0x21:
        case 0x23:
        case 0x24:
        case 0x2B:
        case 0x02:
        case 0x0B:
        case 0x0C:
        case 0x11:
        case 0x29:
        case 0x2C:
        case 0x2D:
        case 0x34:
            answer = -1;
            return true;
        case 0x0E:  // getfreeplayermemory
            answer = 0;
            return true;
        default:
            return false;
    }
}

}  // namespace LyN::FIRe
