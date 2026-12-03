// The CO-OP CAMPAIGN pages of the PC menus (ours, docs/after-finishing/coop.md 12.25, deviation T548): the top menu's
// CO-OP CAMPAIGN row (action 1, the multiplayer action the PC list never shows) posts the multiplayer event (0x1A) into
// the multiplayer state (0x21), which the PC DLL registers with no handlers (0x101AF790). These pages fill it, as lists
// of the HUD_MENU movie (MenuList::addText rows, the menu's own look): host a game (the saved one or a new one) or
// join one by its address, the player's name, the lobby (who is in, the host's address to copy, START, LEAVE) and a
// message page for a session that ended or could not start. The session is the host's (CoopLink::lobby, Abi/Coop.h);
// the texts are ours and English [I] (the menu bank has no co-op strings on PC).

#include <string>

#include "Abi/Coop.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Flow/LevelManager.h"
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
};

// The longest name and address typed
constexpr int kNameLength = 15;
constexpr int kAddressLength = 40;

// The normal game's slot (MainMenuSlots.cpp's kNormalSlot) and the menu's cues
constexpr u32 kNormalSlot = 0;

// The menu's load of the chosen game: the M00 opening's state for a new one (MainMenuSlots.cpp's)
constexpr u32 kNightmare = 0xADD199BF;
constexpr i32 kNightmareMap = 0x68;

// The outgame camera's way back to the top menu (MainMenuSlots.cpp's: transition 4, cue 6)
constexpr i32 kOutgameTopTransition = 4;
constexpr i32 kCueOutgameCamera = 6;

SaveManager* saveManager() {
    Universe* universe = Universe::instance();
    return universe ? &universe->saves() : nullptr;
}

std::string caret(const std::string& text) { return text + "_"; }

}  // namespace

void MainMenu::coopEnter() {
    // The co-op log's switch for this library's own lines (its own copy of the switches; in play CoopLink::frame keeps it)
    if (coop::Lobby* lobby = CoopLink::lobby()) Gear::traceForce(Gear::Channel::Coop, lobby->logOn());
    selection_ = 0;
    timer_ = 0;
    coopShown_.clear();
    coopPage_ = CoopPage::Root;
    // A lobby left over from a session that ended in game (the menu comes back to its first page)
    if (coop::Lobby* lobby = CoopLink::lobby(); lobby && lobby->state() == coop::LobbyState::Closed) {
        coopMessage(lobby->messageTake());
        lobby->leave();
    }

    Gear::trace(Gear::Channel::Coop, "coop menu enter\n");
}

void MainMenu::coopExit() {
    if (coop::Lobby* lobby = CoopLink::lobby()) lobby->typingEnd();
    menuListsHide();
}

void MainMenu::coopPageSet(CoopPage page) {
    coopPage_ = page;
    selection_ = 0;
    coopShown_.clear();
    Gear::trace(Gear::Channel::Coop, "coop menu page %d\n", int(page));
}

void MainMenu::coopMessage(const std::string& text) {
    coopMessageText_ = text.empty() ? std::string("The session ended.") : text;
    coopPageSet(CoopPage::Message);
    Gear::trace(Gear::Channel::Coop, "coop menu message \"%s\"\n", coopMessageText_.c_str());
}

void MainMenu::coopShow() {
    coop::Lobby* lobby = CoopLink::lobby();
    if (!lobby) return;

    MenuList list;
    std::string typed;
    const coop::Typing typing = lobby->typing(typed);
    const std::string version = "Co-op " + lobby->version() + ".";
    switch (coopPage_) {
        case CoopPage::Root: {
            const std::string name = lobby->name();
            list.addText("HOST A GAME", kCoopHost, "Start a session other players can join. " + version);
            list.addText("JOIN A GAME", kCoopJoin, "Join a session by its host's address. " + version);
            list.addText("NAME: " + (name.empty() ? std::string("(Player1, Player2... by joining order)") : name),
                         kCoopName, "The name over your head in a session. " + version);
            const std::string folder = lobby->logFolder();
            list.addText(std::string("CO-OP LOG: ") + (lobby->logOn() ? "ON" : "OFF"), kCoopLog,
                         "Writes the session's lines into the game's log" +
                             (folder.empty() ? std::string() : " (" + folder + ")") + ", for a bug report. " + version);
            break;
        }
        case CoopPage::HostChoice: {
            const SaveManager* saves = saveManager();
            if (saves && saves->slotInfo(kNormalSlot).present)
                list.addText("CONTINUE THE SAVED GAME", kCoopContinue,
                             "Your campaign's save: each player joins it with a survivor of their own.");
            list.addText("NEW GAME", kCoopNewGame, "A new campaign from the start, for everyone in the session.");
            break;
        }
        case CoopPage::Name:
            list.addText("NAME: " + caret(typing == coop::Typing::Typing ? typed : lobby->name()), kCoopNone,
                         "Type your name, then Enter. Esc keeps the old one.");
            break;
        case CoopPage::Address:
            list.addText("HOST: " + caret(typing == coop::Typing::Typing ? typed : coopAddress_), kCoopNone,
                         "Type the host's address (as 192.168.1.20 or 192.168.1.20:" +
                             std::to_string(coop::kDefaultPort) + "), then Enter. Esc goes back.");
            break;
        case CoopPage::Lobby: {
            const coop::LobbyState state = lobby->state();
            std::string players;
            for (int i = 0; i < lobby->playerCount(); i++) players += (i ? ", " : "") + lobby->playerName(i);
            if (state == coop::LobbyState::Hosting) {
                list.addText("START", kCoopStart, "Everyone in the session plays from here.");
                list.addText("COPY ADDRESS " + lobby->address(), kCoopCopy,
                             "Give this address to the players who join (port " + std::to_string(coop::kDefaultPort) +
                                 ", UDP). " + version);
            } else if (state == coop::LobbyState::Joining) {
                list.addText("JOINING " + coopAddress_ + "...", kCoopNone, "Waiting for the host's answer. " + version);
            } else {
                list.addText("WAITING FOR THE HOST TO START", kCoopNone, "The host chooses when to start. " + version);
            }

            list.addText("PLAYERS: " + (players.empty() ? std::string("-") : players), kCoopNone,
                         "Who is in the session.");
            list.addText("LEAVE", kCoopLeave, "Leave the session.");
            break;
        }
        case CoopPage::Message:
            list.addText("OK", kCoopOk, coopMessageText_);
            break;
    }

    // Sent again only when a row changed (the names come and go, a typed line grows)
    std::string shown;
    for (u32 i = 0; i < list.count(); i++) shown += std::to_string(i);
    shown +=
        std::to_string(int(coopPage_)) + "|" + typed + "|" + std::to_string(selection_) + "|" + lobby->name() + "|";
    for (int i = 0; i < lobby->playerCount(); i++) shown += lobby->playerName(i) + ",";
    shown += std::to_string(int(lobby->state())) + (lobby->logOn() ? "|log" : "");
    if (shown == coopShown_) return;

    coopShown_ = shown;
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

    Gear::trace(Gear::Channel::Coop, "coop menu load host=%d new=%d easy=%d\n", int(host), int(newGame), int(easy));
    if (host || newGame) {
        stateToLoad_ = kNightmare;
        mapToLoad_ = kNightmareMap;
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
        coopMessage(lobby->messageTake());
        lobby->leave();
    }

    // A guest's START
    coop::LobbyStart start;
    if (coopPage_ == CoopPage::Lobby && lobby->started(start)) {
        coopLoad(false, start.newGame, start.easy);
        return;
    }

    // A line being typed: its keys are the lobby's until Enter or Esc
    std::string typed;
    const coop::Typing typing = lobby->typing(typed);
    if (typing == coop::Typing::Entered || typing == coop::Typing::Cancelled) {
        lobby->typingEnd();
        const bool entered = typing == coop::Typing::Entered;
        if (coopPage_ == CoopPage::Name) {
            if (entered) lobby->nameSet(typed);
            coopPageSet(CoopPage::Root);
        } else if (coopPage_ == CoopPage::Address) {
            if (!entered) {
                coopPageSet(CoopPage::Root);
            } else {
                coopAddress_ = typed;
                std::string message;
                if (lobby->join(typed, &message))
                    coopPageSet(CoopPage::Lobby);
                else
                    coopMessage(message);
            }
        }

        menuSound(entered ? kCueConfirm : kCueBack);
    }

    coopShow();
    if (typing == coop::Typing::Typing) return;

    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, false, kInputAllDevices);
    switch (code) {
        case kMenuConfirm:
        case kMenuStart: {
            menuSound(kCueConfirm);
            std::string message;
            switch (menuListAction(selection_)) {
                case kCoopHost:
                    coopPageSet(CoopPage::HostChoice);
                    return;
                case kCoopJoin:
                    coopPageSet(CoopPage::Address);
                    lobby->typingBegin(coopAddress_, kAddressLength);
                    return;
                case kCoopName:
                    coopPageSet(CoopPage::Name);
                    lobby->typingBegin(lobby->name(), kNameLength);
                    return;
                case kCoopLog:
                    lobby->logSet(!lobby->logOn());
                    Gear::traceForce(Gear::Channel::Coop,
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
                    coopPageSet(CoopPage::Root);
                    return;
                case kCoopOk:
                    coopPageSet(CoopPage::Root);
                    return;
                default:
                    return;
            }
        }
        case kMenuBack:
            menuSound(kCueBack);
            switch (coopPage_) {
                case CoopPage::Root:
                    // Back to the top menu, the campaign's camera back (transition 4 returns from camera 1)
                    if (OutgameManager* outgame = OutgameManager::instance())
                        if (outgame->transition(kOutgameTopTransition)) menuSound(kCueOutgameCamera);
                    transitionQueue(kEventBack, kTransitionTime, -1);
                    return;
                case CoopPage::Lobby:
                    lobby->leave();
                    coopPageSet(CoopPage::Root);
                    return;
                default:
                    coopPageSet(CoopPage::Root);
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
