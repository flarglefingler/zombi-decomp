// The CO-OP CAMPAIGN pages of the PC menus (ours, docs/after-finishing/coop.md 12.25, deviation T548): the top menu's
// CO-OP CAMPAIGN row (action 1, the multiplayer action the PC list never shows) posts the multiplayer event (0x1A) into
// the multiplayer state (0x21), which the PC DLL registers with no handlers (0x101AF790). These pages fill it, as lists
// of the HUD_MENU movie (MenuList::addText rows, the menu's own look): host a game (the saved one or a new one) or
// join one by its address, the player's name, the lobby (who is in, the host's address to copy, START, LEAVE) and a
// message page for a session that ended or could not start. The session is the host's (CoopLink::lobby, Abi/Coop.h);
// the texts are ours and English [I] (the menu bank has no co-op strings on PC).

#include <algorithm>
#include <string>

#include "Abi/Coop.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/UserInterface/Menus/MainMenu/MainMenu.h"
#include "Rabbids/UserInterface/Menus/MainMenu/MenuControls.h"

namespace Rabbids {

namespace {

// The rows' actions (menuListAction)
enum CoopAction : i32 {
    kCoopNone = 0,
    kCoopHost,
    kCoopJoin,
    kCoopName,
    kCoopContinue,
    kCoopNewGame,
    kCoopStart,
    kCoopCopy,
    kCoopLeave,
    kCoopOk,
    kCoopLog,
    kCoopSettings,
    kCoopTags,
    kCoopHideIp,
    kCoopCheats,
    kCoopAppearance,
    kCoopGender,
    kCoopProfession,
    kCoopJob,
    kCoopPrevious,
    kCoopNext,
    kCoopJoinAddress,
    kCoopJoinLan,
    kCoopLanFirst = 100,  // the local network's games: kCoopLanFirst + its index (coop::Lobby::lanGame)
};

// Eight visible rows, with room for both page controls.
constexpr i32 kJobsPerPage = 6;

// The longest name and address typed
constexpr int kNameLength = 15;
constexpr int kAddressLength = 40;

// The normal game's slot (MainMenuSlots.cpp's kNormalSlot) and the menu's cues
constexpr u32 kNormalSlot = 0;

// The menu's load of the chosen game: the M00 opening's state for a new one (MainMenuSlots.cpp's)
constexpr u32 kNightmare = 0xADD199BF;
constexpr i32 kNightmareMap = 0x68;

// The outgame camera's way back to the top menu (MainMenuSlots.cpp's: transition 4, cue 6)
constexpr i32 kOutgameTopTransition = 5;  // CAM03 to CAM01
constexpr i32 kCueOutgameCamera = 6;

SaveManager* saveManager() {
    Universe* universe = Universe::instance();
    return universe ? &universe->saves() : nullptr;
}

std::string caret(const std::string& text) { return text + "_"; }

}  // namespace

void MainMenu::coopEnter() {
    // The co-op log's switch for this library's own lines (its own copy of the switches; in play CoopLink::frame keeps it)
    if (coop::Lobby* lobby = CoopLink::lobby()) Gear::traceForce(Gear::Channel::CoopEvent, lobby->logOn());
    selection_ = 0;
    timer_ = 0;
    coopShown_.clear();
    coopTransition_ = 0;
    coopPage_ = CoopPage::Root;
    // A lobby left over from a session that ended in game (the menu comes back to its first page)
    if (coop::Lobby* lobby = CoopLink::lobby(); lobby && lobby->state() == coop::LobbyState::Closed) {
        coopMessage(lobby->messageTake());
        lobby->leave();
    }

    Gear::trace(Gear::Channel::CoopEvent, "coop menu enter\n");
}

void MainMenu::coopExit() {
    if (coop::Lobby* lobby = CoopLink::lobby()) {
        lobby->campaignIntroShow(false);
        lobby->typingEnd();
        lobby->lanSearch(false);
    }
    menuListsHide();
}

void MainMenu::coopPageSet(CoopPage page) {
    // The local network is searched while its list is shown
    if (coop::Lobby* lobby = CoopLink::lobby()) lobby->lanSearch(page == CoopPage::LocalNetwork);
    if (page == CoopPage::Root || page == CoopPage::HostChoice || page == CoopPage::JoinChoice) {
        coopWoman_ = false;
        coopProfession_ = -1;
        coopJobs_.clear();
    }
    coopTransition_ = 0;
    coopPage_ = page;
    selection_ = 0;
    coopShown_.clear();
    Gear::trace(Gear::Channel::CoopEvent, "coop menu page %d\n", int(page));
}

void MainMenu::coopMessage(const std::string& text) {
    coopMessageText_ = text.empty() ? std::string("The session ended.") : text;
    coopPageSet(CoopPage::Message);
    Gear::trace(Gear::Channel::CoopEvent, "coop menu message \"%s\"\n", coopMessageText_.c_str());
}

void MainMenu::coopProfessionsLoad() {
    coopJobs_.clear();
    if (auto* players = PlayerManager::instance())
        for (const auto& job : players->professions(coopWoman_)) coopJobs_.push_back(job.label);
    Gear::trace(Gear::Channel::Coop, "coop appearance woman=%d jobs=%zu\n", int(coopWoman_), coopJobs_.size());
}

void MainMenu::coopShow() {
    coop::Lobby* lobby = CoopLink::lobby();
    if (!lobby) return;

    MenuList list;
    std::string typed;
    const coop::Typing typing = lobby->typing(typed);
    const bool hideIp = lobby->hideIp();
    switch (coopPage_) {
        case CoopPage::Root: {
            list.addText("HOST A GAME", kCoopHost, "Create a lobby.");
            list.addText("JOIN A GAME", kCoopJoin, "Join a friend's lobby.");
            list.addText("SETTINGS", kCoopSettings, "Configure co-op settings.");
            break;
        }
        case CoopPage::Settings: {
            list.addText(std::string("DEBUG LOG: ") + (lobby->logOn() ? "ON" : "OFF"), kCoopLog,
                         "Log connections and game progress.");
            list.addText(std::string("DISPLAY NAMETAGS: ") + (lobby->nameTagsOn() ? "ON" : "OFF"), kCoopTags,
                         "Toggle nametags above players' heads");
            list.addText(std::string("HIDE IP ADDRESS: ") + (hideIp ? "ON" : "OFF"), kCoopHideIp,
                         "Hide addresses on screen while streaming or recording.");
            if (lobby->state() == coop::LobbyState::Hosting)
                list.addText(std::string("CHEATS: ") + (lobby->cheatsOn() ? "ON" : "OFF"), kCoopCheats,
                             "Host only. Press ~ in game to open the console. Press Tab for suggestions.");
            const auto name = lobby->name();
            list.addText("NAME: " + (name.empty() ? std::string("AUTO") : name), kCoopName,
                         lobby->state() == coop::LobbyState::Idle ? "Change your name."
                                                                  : "Change your name for the next lobby.");
            break;
        }
        case CoopPage::Appearance: {
            const std::string job = coopProfession_ < 0 ? "RANDOM" : coopJobs_[coopProfession_];
            list.addText(std::string("GENDER: ") + (coopWoman_ ? "Female" : "Male"), kCoopGender,
                         "Choose your survivor's gender.");
            list.addText("Profession: " + job, kCoopProfession, "Choose your survivor's profession.");
            break;
        }
        case CoopPage::Professions: {
            const i32 end = std::min(coopJobStart_ + kJobsPerPage, i32(coopJobs_.size()));
            for (i32 i = coopJobStart_; i < end; ++i)
                list.addText(coopJobs_[i], kCoopJob, "Choose your survivor's profession.");
            if (end < i32(coopJobs_.size())) list.addText("NEXT", kCoopNext, "More professions.");
            if (coopJobStart_ > 0) list.addText("PREVIOUS", kCoopPrevious, "Previous professions.");
            break;
        }
        case CoopPage::HostChoice: {
            const SaveManager* saves = saveManager();
            if (saves && saves->slotInfo(kNormalSlot).present)
                list.addText("CONTINUE", kCoopContinue, "Resume your campaign.");
            list.addText("NEW GAME", kCoopNewGame, "Start a new campaign.");
            break;
        }
        case CoopPage::Name:
            list.addText("NAME: " + caret(typing == coop::Typing::Typing ? typed : lobby->name()), kCoopNone,
                         "Press Enter to save your name.");
            break;
        case CoopPage::Address:
            list.addText("HOST: " + caret(hideIp ? std::string(typed.size(), '*') : typed), kCoopNone,
                         "Enter the host's IP or IP:port.");
            break;
        case CoopPage::Lobby: {
            const coop::LobbyState state = lobby->state();
            std::string players;
            for (int i = 0; i < lobby->playerCount(); i++) players += (i ? ", " : "") + lobby->playerName(i);
            if (state == coop::LobbyState::Hosting) {
                list.addText("START", kCoopStart, "Start the game.");
                list.addText(hideIp ? "COPY LAN ADDRESS" : "COPY LAN ADDRESS " + lobby->address(), kCoopCopy,
                             "For players on your network.");
            } else if (state == coop::LobbyState::Joining) {
                list.addText(hideIp ? "JOINING..." : "JOINING " + coopAddress_ + "...", kCoopNone, "Connecting...");
            } else {
                list.addText("WAITING FOR HOST", kCoopCopy, "Select to copy the host's address.");
            }
            list.addText("PLAYERS: " + (players.empty() ? std::string("-") : players), kCoopNone,
                         "Players in the lobby.");
            if (lobby->freshLobby()) list.addText("APPEARANCE", kCoopAppearance, "Choose your first survivor.");
            list.addText("SETTINGS", kCoopSettings, "Configure co-op settings.");
            list.addText("LEAVE", kCoopLeave, "Leave the lobby.");
            break;
        }
        case CoopPage::Message:
            list.addText("OK", kCoopOk, coopMessageText_);
            break;
        case CoopPage::JoinChoice:
            list.addText("JOIN BY ADDRESS", kCoopJoinAddress, "Enter the host's IP to play online.");
            list.addText("FIND LAN GAMES", kCoopJoinLan, "Find games on your network.");
            break;
        case CoopPage::LocalNetwork: {
            coop::LanGame game;
            for (int i = 0; lobby->lanGame(i, game); i++) {
                std::string row = game.name + " - " + std::to_string(game.players) + "/" +
                                  std::to_string(coop::kMaxPlayers) + " PLAYERS";
                if (!game.sameBuild)
                    row += " (ANOTHER BUILD)";
                else if (game.playing)
                    row += " (PLAYING)";
                list.addText(row, kCoopLanFirst + i,
                             !game.sameBuild ? "Your builds don't match."
                             : hideIp        ? "Join this game."
                                             : "Join " + game.address);
            }
            if (list.count() == 0) list.addText("SEARCHING...", kCoopNone, "On another network? Use Join by Address.");
            break;
        }
    }

    // Sent again only when a row changed (the names come and go, a typed line grows)
    std::string shown;
    for (u32 i = 0; i < list.count(); i++) shown += std::to_string(i);
    shown +=
        std::to_string(int(coopPage_)) + "|" + typed + "|" + std::to_string(selection_) + "|" + lobby->name() + "|";
    for (int i = 0; i < lobby->playerCount(); i++) shown += lobby->playerName(i) + ",";
    shown += std::to_string(int(lobby->state())) + (lobby->logOn() ? "|log" : "");
    shown += (lobby->nameTagsOn() ? "|tags" : "|hidden") + std::to_string(coopProfession_) + (coopWoman_ ? "F" : "M");
    shown += hideIp ? "|private" : "|public";
    coop::LanGame game;
    for (int i = 0; coopPage_ == CoopPage::LocalNetwork && lobby->lanGame(i, game); i++)
        shown += "|" + game.name + game.address + std::to_string(game.players) + std::to_string(int(game.playing)) +
                 std::to_string(int(game.sameBuild));
    if (shown == coopShown_) return;

    coopShown_ = shown;
    lobby->campaignIntroShow(coopPage_ == CoopPage::Root);
    list.show(selection_, 0, false, true);
    menuEvent(kHudCommanderPlayer, "displaySoloMultiDRCEvent", {"1", "0"});
    menuEvent(kHudMenuPlayer, "hideMultiplayerElementsEvent", {});
}

void MainMenu::coopLoad(bool host, bool newGame, bool easy) {
    // The host's game is its slot 0's, as the campaign's slot page chooses it (slotChosen: a new game, or the saved one
    // read); a guest's is its own slot of the host's campaign (coop::kGuestSaveSlot): a new game, or the host's save it
    // was given, read now
    SaveManager* saves = saveManager();
    if (!saves) return;

    if (newGame && coopProfession_ >= 0 && PlayerManager::instance()) {
        const auto jobs = PlayerManager::instance()->professions(coopWoman_);
        if (size_t(coopProfession_) < jobs.size()) {
            const auto& choice = jobs[coopProfession_];
            saves->coopReset(choice.entry, choice.model, choice.job);
            Gear::trace(Gear::Channel::Coop, "coop appearance selected entry=%d model=%d job=%d\n", choice.entry,
                        choice.model, choice.job);
        } else
            saves->coopReset();
    } else
        saves->coopReset();
    if (host) CoopLink::campaignBegin(false, 0);
    Gear::trace(Gear::Channel::CoopEvent, "coop menu load host=%d new=%d easy=%d\n", int(host), int(newGame),
                int(easy));
    if (host || newGame) {
        stateToLoad_ = kNightmare;
        mapToLoad_ = kNightmareMap;
        // (ours, coop.md 12.34: a co-op campaign skips the Nightmare; the host's play of it loads the Safe House at once)
        if (host && newGame) CoopLink::nightmareSkipSet();
        slotChosen(host ? i32(kNormalSlot) : i32(coop::kGuestSaveSlot), newGame, easy);
        return;
    }

    if (!saves->continueLoad(coop::kGuestSaveSlot)) {
        coopMessage("The host's saved game could not be read.");
        if (coop::Lobby* lobby = CoopLink::lobby()) lobby->leave();
        return;
    }

    stateToLoad_ = saves->resumeWog();
    mapToLoad_ = saves->resumeMapId();
    menuEvent(kHudMenuPlayer, "resetSoloMultiEvent", {});
    musicSet(false);
    transitionQueue(kEventForward, kTransitionTime, -1);
}

// coopUpdate stays whole: each page's confirm and back read and write the menu's private members
void MainMenu::coopUpdate() {
    coop::Lobby* lobby = CoopLink::lobby();
    if (!lobby) {
        machine_.post(kEventBack);
        return;
    }

    // A session that ended (a refusal, the host closing it, the link lost) is told on the message page
    const coop::LobbyState state = lobby->state();
    if (state == coop::LobbyState::Closed && coopPage_ != CoopPage::Message) {
        lobby->typingEnd();
        coopMessage(lobby->messageTake());
        lobby->leave();
    }

    // A guest's START
    coop::LobbyStart start;
    if ((coopPage_ == CoopPage::Lobby || coopPage_ == CoopPage::Settings || coopPage_ == CoopPage::Appearance ||
         coopPage_ == CoopPage::Professions || coopPage_ == CoopPage::Name) &&
        lobby->started(start)) {
        if (coopPage_ == CoopPage::Name) lobby->typingEnd();
        CoopLink::campaignBegin(start.late, start.areaSerial);
        coopLoad(false, start.newGame, start.easy);
        return;
    }

    // The co-op pages share one state, so wait for the usual row animation here
    // instead of posting an event that would leave the multiplayer state.
    if (coopTransition_ > 0) {
        coopTransition_ -= dt_;
        if (coopTransition_ > 0) return;
        coopPageSet(coopDestination_);
        if (coopDestination_ == CoopPage::Appearance) selection_ = 1;  // Back from professions
        coopShow();
        return;
    }

    const auto transition = [this](CoopPage page, i32 row = -1) {
        coopDestination_ = page;
        coopTransition_ = kTransitionTime;
        menuTransitionShow(row);
    };

    // A line being typed: its keys are the lobby's until Enter or Esc
    std::string typed;
    const coop::Typing typing = lobby->typing(typed);
    if (typing == coop::Typing::Entered || typing == coop::Typing::Cancelled) {
        lobby->typingEnd();
        const bool entered = typing == coop::Typing::Entered;
        if (!entered) {
            menuSound(kCueBack);
            transition(coopPage_ == CoopPage::Name ? CoopPage::Settings : CoopPage::JoinChoice);
            return;
        }
        if (coopPage_ == CoopPage::Name) {
            lobby->nameSet(typed);
            coopPageSet(CoopPage::Settings);
        } else if (coopPage_ == CoopPage::Address) {
            coopAddress_ = typed;
            std::string message;
            if (lobby->join(typed, &message))
                coopPageSet(CoopPage::Lobby);
            else
                coopMessage(message);
        }
        menuSound(kCueConfirm);
        return;
    }

    coopShow();
    if (typing == coop::Typing::Typing) return;

    const u32 choices = menuListCount();
    const i32 code = menuInputRead(&selection_, choices, &timer_, false, kInputAllDevices);
    const bool left = code == kMenuLeft || code == kMenuStickLeft;
    const bool right = code == kMenuRight || code == kMenuStickRight;
    if ((left || right) && coopPage_ != CoopPage::Appearance && coopPage_ != CoopPage::Settings) return;
    switch (code) {
        case kMenuLeft:
        case kMenuRight:
        case kMenuStickLeft:
        case kMenuStickRight:
        case kMenuConfirm:
        case kMenuStart: {
            menuSound(kCueConfirm);
            std::string message;
            switch (menuListAction(selection_)) {
                case kCoopHost:
                case kCoopJoin:
                case kCoopSettings: {
                    const i32 action = menuListAction(selection_);
                    const auto page = action == kCoopHost   ? CoopPage::HostChoice
                                      : action == kCoopJoin ? CoopPage::JoinChoice
                                                            : CoopPage::Settings;
                    if (coopPage_ == CoopPage::Root) {
                        transition(page, selection_);
                    } else {
                        coopPageSet(page);
                    }
                    return;
                }
                case kCoopJoinAddress:
                    coopPageSet(CoopPage::Address);
                    lobby->typingBegin(coopAddress_, kAddressLength);
                    return;
                case kCoopJoinLan:
                    coopPageSet(CoopPage::LocalNetwork);
                    return;
                case kCoopName:
                    coopPageSet(CoopPage::Name);
                    lobby->typingBegin(lobby->name(), kNameLength);
                    return;
                case kCoopCheats:
                    lobby->cheatsSet(!lobby->cheatsOn());
                    coopShow();
                    return;
                case kCoopHideIp:
                    lobby->hideIpSet(!lobby->hideIp());
                    coopShow();
                    return;
                case kCoopTags:
                    lobby->nameTagsEnable(!lobby->nameTagsOn());
                    coopShow();
                    return;
                case kCoopAppearance:
                    if (lobby->freshLobby()) {
                        coopProfessionsLoad();
                        if (!coopJobs_.empty()) {
                            if (size_t(coopProfession_) >= coopJobs_.size()) coopProfession_ = 0;
                            coopPageSet(CoopPage::Appearance);
                        }
                    }
                    return;
                case kCoopGender: {
                    const auto previous = coopProfession_ < 0 ? std::string{} : coopJobs_[coopProfession_];
                    coopWoman_ = !coopWoman_;
                    coopProfessionsLoad();
                    const auto match = std::find(coopJobs_.begin(), coopJobs_.end(), previous);
                    coopProfession_ = coopJobs_.empty()          ? -1
                                      : match == coopJobs_.end() ? 0
                                                                 : i32(match - coopJobs_.begin());
                    coopShow();
                    return;
                }
                case kCoopProfession:
                    if (coopJobs_.empty()) return;
                    if (!left && !right) {
                        coopJobStart_ = coopProfession_ / kJobsPerPage * kJobsPerPage;
                        coopPageSet(CoopPage::Professions);
                        selection_ = coopProfession_ - coopJobStart_;
                    } else {
                        const i32 count = i32(coopJobs_.size());
                        coopProfession_ = (coopProfession_ + (left ? -1 : 1) + count) % count;
                        coopShow();
                    }
                    return;
                case kCoopNext:
                case kCoopPrevious:
                    coopJobStart_ += menuListAction(selection_) == kCoopNext ? kJobsPerPage : -kJobsPerPage;
                    coopPageSet(CoopPage::Professions);
                    return;
                case kCoopJob:
                    coopProfession_ = coopJobStart_ + selection_;
                    coopPageSet(CoopPage::Appearance);
                    selection_ = 1;
                    return;
                case kCoopLog:
                    lobby->logSet(!lobby->logOn());
                    Gear::traceForce(Gear::Channel::CoopEvent,
                                     lobby->logOn());  // (the gamecode's own lines: its own switches)
                    coopShow();
                    return;
                case kCoopContinue:
                case kCoopNewGame: {
                    const bool newGame = menuListAction(selection_) == kCoopNewGame;
                    if (lobby->host(0, newGame ? -1 : i32(kNormalSlot), &message)) {
                        coopHostNewGame_ = newGame;
                        coopPageSet(CoopPage::Lobby);
                    } else {
                        coopMessage(message);
                    }
                    return;
                }
                case kCoopStart:
                    if (lobby->start({coopHostNewGame_, false})) coopLoad(true, coopHostNewGame_, false);
                    return;
                case kCoopCopy:
                    lobby->addressCopy();
                    return;
                case kCoopLeave:
                    lobby->leave();
                    transition(CoopPage::Root);
                    return;
                case kCoopOk:
                    transition(CoopPage::Root);
                    return;
                default: {
                    // A game of the local network's list: joined by its address
                    coop::LanGame game;
                    if (menuListAction(selection_) < kCoopLanFirst ||
                        !lobby->lanGame(menuListAction(selection_) - kCoopLanFirst, game))
                        return;
                    coopAddress_ = game.address;
                    Gear::trace(Gear::Channel::CoopEvent, "coop menu lan join \"%s\" %s\n", game.name.c_str(),
                                lobby->hideIp() ? "[hidden]" : game.address.c_str());
                    if (lobby->join(game.address, &message))
                        coopPageSet(CoopPage::Lobby);
                    else
                        coopMessage(message);
                    return;
                }
            }
        }
        case kMenuBack:
            menuSound(kCueBack);
            switch (coopPage_) {
                case CoopPage::Root:
                    if (OutgameManager* outgame = OutgameManager::instance())
                        if (outgame->transition(kOutgameTopTransition)) menuSound(kCueOutgameCamera);
                    transitionQueue(kEventBack, kTransitionTime, -1);
                    return;
                case CoopPage::Professions:
                    transition(CoopPage::Appearance);
                    return;
                case CoopPage::Settings:
                case CoopPage::Appearance:
                    transition(state == coop::LobbyState::Idle ? CoopPage::Root : CoopPage::Lobby);
                    return;
                case CoopPage::Lobby:
                    lobby->leave();
                    transition(CoopPage::Root);
                    return;
                case CoopPage::LocalNetwork:
                    transition(CoopPage::JoinChoice);
                    return;
                default:
                    transition(CoopPage::Root);
                    return;
            }
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            menuSound(kCueMove);
            return;
        default:
            return;
    }
}

}  // namespace Rabbids
