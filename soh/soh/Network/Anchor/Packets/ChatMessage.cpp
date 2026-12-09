#include "soh/Network/Anchor/Anchor.h"
#include "soh/Network/Anchor/ChatLog.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/audio/CustomSfx.h"
#include "soh/Notification/Notification.h"
#include "soh/Enhancements/FreeCam.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <random>

extern "C" {
#include "macros.h"
#include "variables.h"
#include "functions.h"
#include "sfx.h"
extern PlayState* gPlayState;
}

namespace SohGui {
extern std::shared_ptr<AnchorChatWindow> mAnchorChatWindow;
}

/**
 * CHAT_MESSAGE
 *
 * Dice rolls ride along on CHAT_MESSAGE packets (extra "diceMax"/"diceRoll" fields) so they get relayed
 * by the server exactly like normal chat does.
 */

static void PlaySystemSfx(u16 sfxId) {
    Audio_PlaySoundGeneral(sfxId,
                         &gSfxDefaultPos,
                         4,
                         &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultReverb);
}

static void PlayDiceRollSfx(uint32_t diceMax, uint32_t diceRoll);

static void PlayChatSfx() {
    static const u16 chatSfxIds[] = {
        NA_SE_SY_MESSAGE_PASS,
        NA_SE_SY_CURSOR,
        NA_SE_SY_DECIDE,
        NA_SE_SY_FSEL_CURSOR,
        NA_SE_SY_FSEL_DECIDE_L,
        NA_SE_SY_METRONOME
    };

    int sfxIndex = CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatSfx"), 0);
    if (sfxIndex < 0 || sfxIndex >= (int)(sizeof(chatSfxIds) / sizeof(chatSfxIds[0]))) {
        sfxIndex = 0;
    }

    PlaySystemSfx(chatSfxIds[sfxIndex]);
}

// Played instead of the normal chat sound when someone @mentions you
const char* const ANCHOR_CHAT_PING_SFX_NAMES[] = {
    "Navi (Call)", "Secret Chime", "Rupee", "Attention",
};
static const u16 PING_SFX_IDS[] = {
    NA_SE_VO_NAVY_CALL, NA_SE_SY_CORRECT_CHIME, NA_SE_SY_GET_RUPY, NA_SE_SY_ATTENTION_ON,
};
const int ANCHOR_CHAT_PING_SFX_COUNT = (int)(sizeof(PING_SFX_IDS) / sizeof(PING_SFX_IDS[0]));

void AnchorChat_PlayPingSfx() {
    int index = CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatPingSound"), 0);
    if (index < 0 || index >= ANCHOR_CHAT_PING_SFX_COUNT) {
        index = 0;
    }
    PlaySystemSfx(PING_SFX_IDS[index]);
}

void Anchor::SendPacket_ChatMessage(const std::string& message) {
    if (!isConnected || message.empty()) {
        return;
    }

    nlohmann::json payload;
    payload["type"] = CHAT_MESSAGE;
    payload["message"] = message;
    SendJsonToRemote(payload);

    const std::string ownName = CVarGetString(CVAR_REMOTE_ANCHOR("Name"), "");

    float r = 0.8f, g = 1.0f, b = 0.8f;
    auto ownIt = clients.find(ownClientId);
    if (ownIt != clients.end()) {
        r = ownIt->second.color.r / 255.0f;
        g = ownIt->second.color.g / 255.0f;
        b = ownIt->second.color.b / 255.0f;
    }

    bool mentionsMe = false; // pinging yourself doesn't ping
    const auto highlights = ChatLog::FindMentions(message, GetMentionableNames(), "", mentionsMe);
    ChatLog::AddMessage(ownClientId, ownName, r, g, b, message, highlights);

    PlayChatSfx();
}

std::vector<std::string> Anchor::GetMentionableNames() {
    std::vector<std::string> names;
    for (auto& [clientId, client] : clients) {
        if (client.online && !client.name.empty()) {
            names.push_back(client.name);
        }
    }
    names.push_back(CVarGetString(CVAR_REMOTE_ANCHOR("Name"), ""));
    return names;
}

void Anchor::HandlePacket_ChatMessage(nlohmann::json payload) {
    const uint32_t clientId = payload.at("clientId").get<uint32_t>();

    std::string senderName = "Unknown";
    float r = 1.0f, g = 1.0f, b = 1.0f;

    auto it = clients.find(clientId);
    if (it != clients.end()) {
        senderName = it->second.name;
        r = it->second.color.r / 255.0f;
        g = it->second.color.g / 255.0f;
        b = it->second.color.b / 255.0f;
    }

    // Teleport requests / replies (/tphere, /tpall)
    if (payload.contains("tpAction")) {
        HandleTeleportChatPacket(payload, clientId, senderName);
        return;
    }

    // Dice roll from another player
    if (payload.contains("diceMax") && payload.contains("diceRoll")) {
        const uint32_t diceMax = payload.at("diceMax").get<uint32_t>();
        const uint32_t diceRoll = payload.at("diceRoll").get<uint32_t>();
        if (diceMax < 2 || diceRoll < 1 || diceRoll > diceMax) {
            return;
        }

        ChatLog::AddDiceRoll(clientId, senderName, r, g, b, diceMax, diceRoll);

        // Hidden rolls stay in the log (so they reappear when re-enabled) but don't make noise
        if (CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatShowRolls"), 1)) {
            PlayDiceRollSfx(diceMax, diceRoll);
        }
        return;
    }

    const std::string message = payload.at("message").get<std::string>();

    bool mentionsMe = false;
    const auto highlights = ChatLog::FindMentions(message, GetMentionableNames(),
                                                  CVarGetString(CVAR_REMOTE_ANCHOR("Name"), ""), mentionsMe);
    ChatLog::AddMessage(clientId, senderName, r, g, b, message, highlights, mentionsMe);

    if (!mentionsMe) {
        PlayChatSfx();
        return;
    }

    AnchorChat_PlayPingSfx();

    // With the chat window closed, a ping would be easy to miss, so pop it up as a notification too
    const bool chatOpen = SohGui::mAnchorChatWindow != nullptr && SohGui::mAnchorChatWindow->IsVisible();
    if (!chatOpen && CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatPingPopups"), 1)) {
        Notification::Emit({
            .prefix = senderName + ":",
            .prefixColor = ImVec4(r, g, b, 1.0f),
            .message = message,
            .messageColor = ImVec4(1.0f, 1.0f, 0.0f, 1.0f),
            .mute = true, // the ping sound already played
        });
    }
}

// MARK: - Chat commands

bool Anchor::HandleChatCommand(const std::string& message) {
    if (message.size() < 2 || message[0] != '/') {
        return false;
    }

    const size_t space = message.find(' ');
    std::string command = message.substr(1, space == std::string::npos ? std::string::npos : space - 1);
    std::transform(command.begin(), command.end(), command.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });

    std::string arg = (space == std::string::npos) ? "" : message.substr(space + 1);
    arg.erase(0, arg.find_first_not_of(" \t"));
    arg.erase(arg.find_last_not_of(" \t") + 1);

    if (command == "roll" || command == "dice") {
        HandleDiceCommand(arg);
        return true;
    }

    if (command == "tp" || command == "tphere" || command == "tpall") {
        HandleTeleportCommand(command, arg);
        return true;
    }

    if (command == "freecam") {
        if (FreeCam_IsActive()) {
            FreeCam_SetEnabled(false);
            ChatLog::AddSystemMessage("Free camera off.");
        } else if (FreeCam_SetEnabled(true)) {
            ChatLog::AddSystemMessage("Free camera on. Left stick: move, right stick / C buttons: look, R/Z: up/down, "
                                      "hold B: faster, hold A: slower. Type /freecam again to turn it off.");
        } else {
            ChatLog::AddSystemMessage("The free camera can only be used during normal gameplay.");
        }
        return true;
    }

    // Anything else (e.g. "/shrug") is sent as a normal message
    return false;
}

// MARK: - Dice rolls

// Ported from the sm64coopdx dice-roll.lua mod.
// Special rolls play the coop mod's sound files, packed into soh.o2r from soh/assets/custom/sounds/dice/.
// If a file is missing (e.g. soh.o2r wasn't regenerated), the built-in OoT sound next to it plays instead.
struct DiceSound {
    const char* file;
    u16 fallbackSfx;
};
static constexpr DiceSound DICE_SOUND_ROLLED_ONE = { "sounds/dice/bad_roll.mp3", NA_SE_EN_GANON_LAUGH };
static constexpr DiceSound DICE_SOUND_ROLLED_67 = { "sounds/dice/miyu_roll.ogg", NA_SE_VO_NA_HELLO_0 };
static constexpr DiceSound DICE_SOUND_ROLLED_69 = { "sounds/dice/kokonut_roll.mp3", NA_SE_VO_FR_SMILE_0 };
static constexpr DiceSound DICE_SOUND_ROLLED_MAX = { "sounds/dice/good_roll.mp3", NA_SE_SY_CORRECT_CHIME };

static constexpr uint32_t DICE_DEFAULT_MAX = 100;

static void PlayDiceSound(const DiceSound& sound) {
    // Follows the game's master volume, plus its own slider in the Anchor menu
    const float volume = (CVarGetInteger(CVAR_SETTING("Volume.Master"), 40) / 100.0f) *
                         (CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatCustomSfxVolume"), 100) / 100.0f);

    if (!CustomSfx::Play(sound.file, volume)) {
        PlaySystemSfx(sound.fallbackSfx);
    }
}

static void PlayDiceRollSfx(uint32_t diceMax, uint32_t diceRoll) {
    if (diceRoll == 1) {
        PlayDiceSound(DICE_SOUND_ROLLED_ONE);
    } else if (diceRoll == 67) {
        PlayDiceSound(DICE_SOUND_ROLLED_67);
    } else if (diceRoll == 69) {
        PlayDiceSound(DICE_SOUND_ROLLED_69);
    } else if (diceRoll == diceMax) {
        PlayDiceSound(DICE_SOUND_ROLLED_MAX);
    } else {
        PlayChatSfx();
    }
}

void Anchor::HandleDiceCommand(const std::string& arg) {
    const auto now = std::chrono::steady_clock::now();
    const auto sinceLastRoll = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastDiceRollTime);
    const auto cooldown = std::chrono::milliseconds(GetDiceCooldownSeconds() * 1000); // set by the room host
    if (lastDiceRollTime.time_since_epoch().count() != 0 && sinceLastRoll < cooldown) {
        const long long secondsLeft = ((cooldown - sinceLastRoll).count() + 999) / 1000;
        ChatLog::AddSystemMessage("Dice Error: Cooldown " + std::to_string(secondsLeft) +
                                   (secondsLeft == 1 ? " second" : " seconds"));
        return;
    }

    uint32_t diceMax = DICE_DEFAULT_MAX;
    if (!arg.empty()) {
        const bool isNumber = std::all_of(arg.begin(), arg.end(), [](unsigned char c) { return std::isdigit(c); });
        if (!isNumber) {
            ChatLog::AddSystemMessage("Dice Error: Not a number. Usage: /roll [number]");
            return;
        }

        // Up to 9 digits always fits in a uint32_t
        const std::string digits = arg.substr(std::min(arg.find_first_not_of('0'), arg.size()));
        if (digits.size() > 9) {
            ChatLog::AddSystemMessage("Dice Error: Number is too big");
            return;
        }
        diceMax = digits.empty() ? 0 : (uint32_t)std::stoul(digits);
    }

    if (diceMax <= 1) {
        ChatLog::AddSystemMessage("Dice Error: Number must be greater than 1");
        return;
    }

    static std::mt19937 rng{ std::random_device{}() };
    std::uniform_int_distribution<uint32_t> dist(1, diceMax);
    const uint32_t diceRoll = dist(rng);

    lastDiceRollTime = now;
    SendPacket_DiceRoll(diceMax, diceRoll);

    if (diceRoll == 1) {
        if (IsSaveLoaded()) {
            // Applied from the game frame hook, once Link is in a state where he can be blown up
            pendingDiceDeath = true;
        } else {
            ChatLog::AddSystemMessage("Lucky you, there's no Link here to blow up.");
        }
    }
}

void Anchor::SendPacket_DiceRoll(uint32_t diceMax, uint32_t diceRoll) {
    if (!isConnected) {
        return;
    }

    nlohmann::json payload;
    payload["type"] = CHAT_MESSAGE;
    payload["message"] = "rolled a d" + std::to_string(diceMax) + " and got: " + std::to_string(diceRoll);
    payload["diceMax"] = diceMax;
    payload["diceRoll"] = diceRoll;
    SendJsonToRemote(payload);

    const std::string ownName = CVarGetString(CVAR_REMOTE_ANCHOR("Name"), "");

    float r = 0.8f, g = 1.0f, b = 0.8f;
    auto ownIt = clients.find(ownClientId);
    if (ownIt != clients.end()) {
        r = ownIt->second.color.r / 255.0f;
        g = ownIt->second.color.g / 255.0f;
        b = ownIt->second.color.b / 255.0f;
    }

    // Your own rolls always show (and play their sound), even with "Show Dice Rolls" turned off
    ChatLog::AddDiceRoll(ownClientId, ownName, r, g, b, diceMax, diceRoll);
    PlayDiceRollSfx(diceMax, diceRoll);
}

void Anchor::ProcessPendingDiceDeath() {
    if (!pendingDiceDeath || !IsSaveLoaded()) {
        return;
    }

    Player* self = GET_PLAYER(gPlayState);

    // Wait until Link is somewhere he can actually die (not paused, in a cutscene or getting an item)
    if (GameInteractor::IsGameplayPaused() || Player_InBlockingCsMode(gPlayState, self) ||
        self->stateFlags1 & (PLAYER_STATE1_IN_ITEM_CS | PLAYER_STATE1_GETTING_ITEM | PLAYER_STATE1_DEAD)) {
        return;
    }

    pendingDiceDeath = false;

    // Same as the coop mod: an explosion on top of the player, then zero health
    GameInteractor::RawAction::SpawnActor(ACTOR_EN_BOM, 1);
    GameInteractor::RawAction::SetPlayerHealth(0);
}
