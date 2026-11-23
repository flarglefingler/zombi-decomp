#include "App/StartupError.h"

#include <cstdarg>
#include <cstdio>
#include <unistd.h>

#include "Gear/Logging/FatalBox.h"
#include "Gear/Logging/Log.h"
#include "Gear/Types.h"

// StartupError.h's boxes. The titles are the exe's (0x45BED0's "Startup error", 0x45BCB6's "Error").

namespace Host::App {
namespace {

constexpr const char* kStartupErrorTitle = "Startup error";  // 0x45BED0
constexpr const char* kAudioErrorTitle = "Error";            // 0x45BCB6

// What the run ends with after a box (the exe's audio failure calls exit(1); ours does the same after the other five)
constexpr int kExitStatus = 1;

// SLib's error codes for its four lines (0x5C1940)
constexpr int kNoDeviceCode = 6017;
constexpr int kMasteringVoiceCode = 6001;
constexpr int kDeviceDetailsCode = 6002;

// The table at 0xD30020: 27 slots indexed by the text language (DAT_00D3001C). Nine different sentences; the other slots
// hold the English one (the start-up code at 0xC46AA0 fills them from DAT_00D30018, which points at 0xC62740). The strings
// are UTF-16 in the exe, UTF-8 here. Which language each slot is stands on the order of the sentences alone [I].
constexpr int kLanguageSlotCount = 27;

struct LanguageSentence {
    int slot;
    const char* text;
};

constexpr const char* kEnglishSentence =  // 0xC62740
    "This game requires a functioning audio device. Please check your audio hardware then restart the application.";

// clang-format off
constexpr LanguageSentence kTranslations[] = {
    {2, "Ce jeu nécessite un équipement audio fonctionnel pour marcher. Vérifiez votre matériel audio, puis relancez l'application."},  // 0xC62820, French
    {3, "Per funzionare, questo gioco richiede una periferica audio. Verifica la presenza e il funzionamento dell'hardware audio e riavvia l'applicazione."},  // 0xC62918, Italian
    {4, "Este juego necesita un dispositivo de audio en funcionamiento. Revisa tu hardware de audio y reinicia la aplicación."},  // 0xC62A40, Spanish
    {5, "Dieses Spiel erfordert ein funktionierendes Audiogerät. Bitte überprüfe deine Audio-Hardware und starte die Anwendung neu."},  // 0xC62B30, German
    {6, "Voor deze game is een werkend audioapparaat vereist. Controleer je geluidsapparatuur en start de applicatie opnieuw op."},  // 0xC62C28, Dutch
    {7, "このゲームを実行するにはオーディオデバイスが必要です。お使いのオーディオハードウェアを確認いただき、その後アプリケーションを再起動してください。"},  // 0xC62D18, Japanese
    {11, "Este jogo requer um dispositivo de áudio funcionando para rodar. Verifique seu equipamento de áudio e reinicie o aplicativo."},  // 0xC62DB0, Portuguese
    {26, "Для игры требуется подключенное звуковое устройство. Проверьте свое звуковое оборудование и снова запустите приложение."},  // 0xC62EB0, Russian
};
// clang-format on

}  // namespace

const char* audioDeviceSentence(int language) {
    if (language < 0 || language >= kLanguageSlotCount)
        language = 0;  // 0x45BCB6 takes slot 0 for a language past the table

    for (const LanguageSentence& translation : kTranslations)
        if (translation.slot == language) return translation.text;

    return kEnglishSentence;
}

std::string audioErrorText(int code, int language) {
    if (code == kNoDeviceCode) return audioDeviceSentence(language);

    // SLib's line for the code (0x5C1940): the text with its newline, which the exe's box shows as it is
    if (code == kMasteringVoiceCode) return "[Sound]ERR6001: XAudio2 failed to create mastering voice !\n";
    if (code == kDeviceDetailsCode) return "[Sound]ERR6002: XAudio2 failed to get device details !\n";
    return "[Sound]ERR6000: XAudio2 Init() has failed. Check your DirectX version !\n";
}

void startupError(const char* fmt, ...) {
    if (!Gear::fatalBoxInstalled()) return;

    va_list args;
    va_start(args, fmt);
    char text[1024];  // 0x45BED0's stack buffer
    std::vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);

    // 0x45BED0 logs "Fatal error : %s" too; the exe sends it nowhere (0x829D80 returns at once), ours says it plainly
    LOG_ERROR("%s", text);
    Gear::fatalBox(kStartupErrorTitle, text);
    std::fflush(stderr);
    _exit(kExitStatus);
}

void audioStartupError(int code, int language) {
    if (!Gear::fatalBoxInstalled()) return;

    const std::string text = audioErrorText(code, language);
    Gear::fatalBox(kAudioErrorTitle, text.c_str());
    std::fflush(stderr);
    _exit(kExitStatus);
}

}  // namespace Host::App
