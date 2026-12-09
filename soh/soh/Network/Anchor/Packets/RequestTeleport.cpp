#include "soh/Network/Anchor/Anchor.h"
#include "soh/Network/Anchor/ChatLog.h"
#include <nlohmann/json.hpp>
#include <libultraship/libultraship.h>
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include <algorithm>
#include <cctype>

/**
 * REQUEST_TELEPORT
 *
 * Because we don't have all the necessary information to directly teleport to a player, we emit a request,
 * in which they will respond with a TELEPORT_TO packet, with the necessary information.
 */

void Anchor::SendPacket_RequestTeleport(uint32_t clientId, bool hostOverride) {
    if (!GetTeleportBlockReason(clientId, hostOverride).empty()) {
        return;
    }

    nlohmann::json payload;
    payload["type"] = REQUEST_TELEPORT;
    payload["targetClientId"] = clientId;

    SendJsonToRemote(payload);
}

void Anchor::HandlePacket_RequestTeleport(nlohmann::json payload) {
    if (!IsSaveLoaded()) {
        return;
    }

    uint32_t clientId = payload["clientId"].get<uint32_t>();
    SendPacket_TeleportTo(clientId);
}

// Reusable function to check if teleporting to a client is allowed
bool Anchor::CanTeleportTo(uint32_t clientId) {
    return GetTeleportBlockReason(clientId).empty();
}

std::string Anchor::GetTeleportBlockReason(uint32_t clientId, bool hostOverride) {
    // Teleporting is disabled
    if (roomState.teleportMode == 0 && !hostOverride) {
        return "Teleporting is turned off in this room";
    }

    // You're not loaded into a save
    if (!IsSaveLoaded()) {
        return "You need to be in a save to teleport";
    }

    // The client doesn't exist
    if (clients.find(clientId) == clients.end()) {
        return "That player isn't in the room";
    }

    AnchorClient& client = clients[clientId];

    // The client is yourself
    if (client.self) {
        return "You can't teleport to yourself";
    }

    // The client isn't online or loaded into a save
    if (!client.online || !client.isSaveLoaded) {
        return client.name + " isn't in a save right now";
    }

    // Teleporting to team only, but the client is not on your team
    std::string ownTeamId = CVarGetString(CVAR_REMOTE_ANCHOR("TeamId"), "default");
    if (roomState.teleportMode == 1 && client.teamId != ownTeamId && !hostOverride) {
        return client.name + " is on a different team (this room only allows teleporting within a team)";
    }

    // Problematic scenes for teleporting
    if (client.sceneNum == SCENE_ID_MAX || client.sceneNum == SCENE_GROTTOS || client.sceneNum == SCENE_MARKET_DAY ||
        client.sceneNum == SCENE_MARKET_NIGHT || client.sceneNum == SCENE_MARKET_RUINS ||
        client.sceneNum == SCENE_MARKET_ENTRANCE_DAY || client.sceneNum == SCENE_MARKET_ENTRANCE_NIGHT ||
        client.sceneNum == SCENE_MARKET_ENTRANCE_RUINS || client.sceneNum == SCENE_TEMPLE_OF_TIME_EXTERIOR_DAY ||
        client.sceneNum == SCENE_TEMPLE_OF_TIME_EXTERIOR_NIGHT ||
        client.sceneNum == SCENE_TEMPLE_OF_TIME_EXTERIOR_RUINS || client.sceneNum == SCENE_BACK_ALLEY_DAY ||
        client.sceneNum == SCENE_BACK_ALLEY_NIGHT) {
        return client.name + " is somewhere teleporting doesn't work (Market, Temple of Time outside, back alley "
                             "or a grotto)";
    }

    // Child can't teleport to Ganon's Castle exterior
    if (client.sceneNum == SCENE_OUTSIDE_GANONS_CASTLE && gSaveContext.linkAge == LINK_AGE_CHILD) {
        return client.name + " is outside Ganon's Castle, which child Link can't teleport to";
    }

    // Adult can't teleport to Hyrule Castle exterior
    if (client.sceneNum == SCENE_HYRULE_CASTLE && gSaveContext.linkAge == LINK_AGE_ADULT) {
        return client.name + " is at Hyrule Castle, which adult Link can't teleport to";
    }

    return "";
}

// MARK: - Chat commands: /tp, /tphere, /tpall
//
// /tphere sends a private message (riding on CHAT_MESSAGE, addressed with targetClientId) asking the other player to
// come over. If they accept, *their* game runs the normal teleport-to-player flow above, so all of the safety
// checks apply from their side. The room host's requests (and /tpall) skip the asking, and the room's
// teleport/team rules, but not the safety checks.

static constexpr int TELEPORT_REQUEST_SECONDS = 60;

static std::string ToLowerCopy(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}

bool Anchor::IsRoomHost() {
    const bool isGlobalRoom = (std::string("soh-global") == CVarGetString(CVAR_REMOTE_ANCHOR("RoomId"), ""));
    return isConnected && !isGlobalRoom && roomState.ownerClientId == ownClientId;
}

// Finds an online player by name: "@" optional, case-insensitive; an exact match wins, otherwise a unique prefix
bool Anchor::FindClientByName(const std::string& arg, uint32_t& clientIdOut, std::string& errorOut) {
    std::string name = arg;
    if (!name.empty() && name[0] == '@') {
        name.erase(0, 1);
    }
    while (!name.empty() && name.back() == ' ') {
        name.pop_back();
    }
    if (name.empty()) {
        errorOut = "Which player? e.g. /tp Name (Tab completes names)";
        return false;
    }

    const std::string wanted = ToLowerCopy(name);
    std::vector<const AnchorClient*> prefixMatches;
    for (auto& [id, client] : clients) {
        if (client.self || !client.online) {
            continue;
        }
        const std::string candidate = ToLowerCopy(client.name);
        if (candidate == wanted) {
            clientIdOut = id;
            return true;
        }
        if (candidate.rfind(wanted, 0) == 0) {
            prefixMatches.push_back(&client);
        }
    }

    if (prefixMatches.size() == 1) {
        clientIdOut = prefixMatches[0]->clientId;
        return true;
    }
    errorOut = prefixMatches.empty() ? "No player called \"" + name + "\" in the room"
                                     : "More than one player matches \"" + name + "\", type more of their name";
    return false;
}

void Anchor::SendTeleportChatPacket(uint32_t targetClientId, nlohmann::json fields) {
    if (!isConnected) {
        return;
    }
    nlohmann::json payload = fields;
    payload["type"] = CHAT_MESSAGE;
    payload["message"] = ""; // never shown, teleport packets are handled before normal chat
    payload["targetClientId"] = targetClientId;
    SendJsonToRemote(payload);
}

void Anchor::SendTeleportReply(uint32_t targetClientId, const std::string& status, const std::string& reason) {
    SendTeleportChatPacket(targetClientId, { { "tpAction", "reply" }, { "status", status }, { "reason", reason } });
}

void Anchor::HandleTeleportCommand(const std::string& command, const std::string& arg) {
    if (command == "tpall") {
        if (!IsRoomHost()) {
            ChatLog::AddSystemMessage("Only the room host can use /tpall");
            return;
        }
        if (!IsSaveLoaded()) {
            ChatLog::AddSystemMessage("You need to be in a save to bring players to you");
            return;
        }

        int sent = 0;
        std::string skipped;
        for (auto& [id, client] : clients) {
            if (client.self || !client.online) {
                continue;
            }
            if (!client.isSaveLoaded) {
                skipped += (skipped.empty() ? "" : ", ") + client.name;
                continue;
            }
            SendTeleportChatPacket(id, { { "tpAction", "request" }, { "force", true } });
            sent++;
        }

        std::string summary = "Bringing " + std::to_string(sent) + (sent == 1 ? " player" : " players") + " to you.";
        if (!skipped.empty()) {
            summary += " Skipped (not in a save): " + skipped + ".";
        }
        ChatLog::AddSystemMessage(summary);
        return;
    }

    uint32_t targetId = 0;
    std::string error;
    if (!FindClientByName(arg, targetId, error)) {
        ChatLog::AddSystemMessage(error);
        return;
    }
    AnchorClient& target = clients[targetId];

    if (command == "tp") {
        const std::string reason = GetTeleportBlockReason(targetId);
        if (!reason.empty()) {
            ChatLog::AddSystemMessage("Can't teleport: " + reason);
            return;
        }
        SendPacket_RequestTeleport(targetId);
        ChatLog::AddSystemMessage("Teleporting to " + target.name + "...");
        return;
    }

    // /tphere
    if (!IsSaveLoaded()) {
        ChatLog::AddSystemMessage("You need to be in a save to bring players to you");
        return;
    }
    if (!target.isSaveLoaded) {
        ChatLog::AddSystemMessage(target.name + " isn't in a save right now");
        return;
    }

    if (IsRoomHost()) {
        SendTeleportChatPacket(targetId, { { "tpAction", "request" }, { "force", true } });
        ChatLog::AddSystemMessage("Bringing " + target.name + " to you...");
        return;
    }

    if (roomState.teleportMode == 0) {
        ChatLog::AddSystemMessage("Can't teleport: Teleporting is turned off in this room");
        return;
    }
    const std::string ownTeamId = CVarGetString(CVAR_REMOTE_ANCHOR("TeamId"), "default");
    if (roomState.teleportMode == 1 && target.teamId != ownTeamId) {
        ChatLog::AddSystemMessage("Can't teleport: " + target.name +
                                  " is on a different team (this room only allows teleporting within a team)");
        return;
    }

    SendTeleportChatPacket(targetId, { { "tpAction", "request" }, { "force", false } });
    ChatLog::AddSystemMessage("Teleport request sent to " + target.name + ".");
}

// Teleports us to the player who asked (used when accepting, or straight away for the host)
void Anchor::BringPlayerHere(uint32_t requesterId, const std::string& requesterName) {
    const bool fromHost = (roomState.ownerClientId == requesterId);
    const std::string reason = GetTeleportBlockReason(requesterId, fromHost);
    if (!reason.empty()) {
        ChatLog::AddSystemMessage("Couldn't teleport to " + requesterName + ": " + reason);
        SendTeleportReply(requesterId, "failed", reason);
        return;
    }
    SendPacket_RequestTeleport(requesterId, fromHost);
    SendTeleportReply(requesterId, "accepted");
}

void Anchor::HandleTeleportChatPacket(nlohmann::json payload, uint32_t fromClientId, const std::string& fromName) {
    const std::string action = payload.value("tpAction", "");

    if (action == "reply") {
        const std::string status = payload.value("status", "");
        const std::string reason = payload.value("reason", "");
        if (status == "declined") {
            ChatLog::AddSystemMessage(fromName + " declined your teleport request.");
        } else if (status == "failed") {
            ChatLog::AddSystemMessage("Couldn't bring " + fromName + " to you: " + reason);
        } else if (status == "accepted") {
            ChatLog::AddSystemMessage(fromName + " is on their way!");
        }
        return;
    }

    if (action != "request") {
        return;
    }

    // Only trust "skip the asking" from whoever this client thinks is the room host
    const bool isGlobalRoom = (std::string("soh-global") == CVarGetString(CVAR_REMOTE_ANCHOR("RoomId"), ""));
    const bool force = payload.value("force", false) && !isGlobalRoom && roomState.ownerClientId == fromClientId;

    if (!IsSaveLoaded()) {
        SendTeleportReply(fromClientId, "failed", "they aren't in a save right now");
        return;
    }

    if (force) {
        ChatLog::AddSystemMessage(fromName + " (room host) brought you to them.");
        BringPlayerHere(fromClientId, fromName);
        return;
    }

    // A newer request from the same player replaces their older one
    for (auto& [id, request] : teleportRequests) {
        if (request.fromClientId == fromClientId && request.status == TeleportRequest::Status::Pending) {
            request.status = TeleportRequest::Status::Replaced;
        }
    }

    const uint32_t requestId = nextTeleportRequestId++;
    teleportRequests[requestId] = { fromClientId, fromName,
                                    std::chrono::steady_clock::now() +
                                        std::chrono::seconds(TELEPORT_REQUEST_SECONDS),
                                    TeleportRequest::Status::Pending };

    float r = 1.0f, g = 1.0f, b = 1.0f;
    auto it = clients.find(fromClientId);
    if (it != clients.end()) {
        r = it->second.color.r / 255.0f;
        g = it->second.color.g / 255.0f;
        b = it->second.color.b / 255.0f;
    }
    ChatLog::AddTeleportRequest(fromClientId, fromName, r, g, b, requestId);
}

const Anchor::TeleportRequest* Anchor::GetTeleportRequest(uint32_t requestId) {
    auto it = teleportRequests.find(requestId);
    return it == teleportRequests.end() ? nullptr : &it->second;
}

bool Anchor::IsTeleportRequestOpen(uint32_t requestId) {
    const TeleportRequest* request = GetTeleportRequest(requestId);
    return request != nullptr && request->status == TeleportRequest::Status::Pending &&
           std::chrono::steady_clock::now() < request->expires;
}

void Anchor::AcceptTeleportRequest(uint32_t requestId) {
    if (!IsTeleportRequestOpen(requestId)) {
        return;
    }
    TeleportRequest& request = teleportRequests[requestId];
    request.status = TeleportRequest::Status::Accepted;
    BringPlayerHere(request.fromClientId, request.fromName);
}

void Anchor::DeclineTeleportRequest(uint32_t requestId) {
    if (!IsTeleportRequestOpen(requestId)) {
        return;
    }
    TeleportRequest& request = teleportRequests[requestId];
    request.status = TeleportRequest::Status::Declined;
    SendTeleportReply(request.fromClientId, "declined");
}
