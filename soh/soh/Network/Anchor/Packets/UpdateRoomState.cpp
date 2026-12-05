#include "soh/Network/Anchor/Anchor.h"
#include "soh/Network/Anchor/JsonConversions.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <libultraship/libultraship.h>
#include "soh/OTRGlobals.h"

extern "C" {
#include "variables.h"
extern PlayState* gPlayState;
}

/**
 * UPDATE_ROOM_STATE
 */

nlohmann::json Anchor::PrepRoomState() {
    nlohmann::json payload;
    payload["ownerClientId"] = ownClientId;
    bool isGlobalRoom = (std::string("soh-global") == CVarGetString(CVAR_REMOTE_ANCHOR("RoomId"), ""));

    if (isGlobalRoom) {
        // Global room uses hardcoded settings
        payload["pvpMode"] = 0;
        payload["showLocationsMode"] = 0;
        payload["teleportMode"] = 0;
        payload["syncItemsAndFlags"] = 0;
        payload["diceCooldown"] = ANCHOR_DICE_COOLDOWN_DEFAULT;
    } else {
        payload["pvpMode"] = CVarGetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.PvpMode"), 1);
        payload["showLocationsMode"] = CVarGetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.ShowLocationsMode"), 1);
        payload["teleportMode"] = CVarGetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.TeleportMode"), 1);
        payload["syncItemsAndFlags"] = CVarGetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.SyncItemsAndFlags"), 1);
        payload["diceCooldown"] =
            CVarGetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.DiceCooldown"), ANCHOR_DICE_COOLDOWN_DEFAULT);
    }

    return payload;
}

void Anchor::SendPacket_UpdateRoomState() {
    nlohmann::json payload;
    payload["type"] = UPDATE_ROOM_STATE;
    payload["state"] = PrepRoomState();

    Network::SendJsonToRemote(payload);
}

void Anchor::HandlePacket_UpdateRoomState(nlohmann::json payload) {
    if (!payload.contains("state")) {
        return;
    }

    roomState.ownerClientId = payload["state"]["ownerClientId"].get<uint32_t>();
    roomState.pvpMode = payload["state"]["pvpMode"].get<u8>();
    roomState.showLocationsMode = payload["state"]["showLocationsMode"].get<u8>();
    roomState.teleportMode = payload["state"]["teleportMode"].get<u8>();
    roomState.syncItemsAndFlags = payload["state"]["syncItemsAndFlags"].get<u8>();
    // Optional so rooms created by builds without it still work
    roomState.diceCooldown = payload["state"].contains("diceCooldown")
                                 ? payload["state"]["diceCooldown"].get<u8>()
                                 : ANCHOR_DICE_COOLDOWN_DEFAULT;
}

int Anchor::GetDiceCooldownSeconds() {
    if (std::string("soh-global") == CVarGetString(CVAR_REMOTE_ANCHOR("RoomId"), "")) {
        return ANCHOR_DICE_COOLDOWN_DEFAULT;
    }

    // The server doesn't echo room settings back to the host, so the host reads its own setting directly
    int seconds = (roomState.ownerClientId == ownClientId)
                      ? CVarGetInteger(CVAR_REMOTE_ANCHOR("RoomSettings.DiceCooldown"), ANCHOR_DICE_COOLDOWN_DEFAULT)
                      : roomState.diceCooldown;
    return std::clamp(seconds, 0, ANCHOR_DICE_COOLDOWN_MAX);
}
