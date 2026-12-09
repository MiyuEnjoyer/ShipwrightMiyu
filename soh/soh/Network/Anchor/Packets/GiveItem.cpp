#include "soh/Network/Anchor/Anchor.h"
#include <nlohmann/json.hpp>
#include <libultraship/libultraship.h>
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Notification/Notification.h"
#include "soh/Enhancements/randomizer/randomizer.h"
#include "soh/SohGui/ImGuiUtils.h"
#include "soh/Enhancements/item-tables/ItemTableManager.h"
#include "soh/OTRGlobals.h"
#include "soh/Network/Anchor/ChatLog.h"

extern "C" {
#include "functions.h"
extern PlayState* gPlayState;
}

/**
 * GIVE_ITEM
 */

uint8_t incomingIceTrapsFromAnchor = 0;

static GetItemEntry RetrieveGetItemEntry(u16 modId, u16 getItemId) {
    if (modId == MOD_NONE) {
        return ItemTableManager::Instance->RetrieveItemEntry(MOD_NONE, getItemId);
    }
    return Rando::StaticData::RetrieveItem(static_cast<RandomizerGet>(getItemId)).GetGIEntry_Copy();
}

// Name shown in the "found" notification / chat, or "" for items that aren't announced (junk)
static std::string GetAnnouncedItemName(const GetItemEntry& getItemEntry) {
    if (getItemEntry.getItemCategory == ITEM_CATEGORY_JUNK) {
        return "";
    }
    if (getItemEntry.modIndex == MOD_NONE) {
        return SohUtils::GetItemName(getItemEntry.itemId);
    }
    if (getItemEntry.modIndex == MOD_RANDOMIZER) {
        return Rando::StaticData::RetrieveItem((RandomizerGet)getItemEntry.getItemId).GetName().english;
    }
    return "";
}

// Keeps a record of finds in the chat (shown unless "Show Item Finds in Chat" is off)
static void LogItemFindToChat(const AnchorClient* client, const std::string& fallbackName, const std::string& itemName) {
    if (itemName.empty()) {
        return;
    }
    float r = 1.0f, g = 1.0f, b = 1.0f;
    std::string name = fallbackName;
    uint32_t clientId = 0;
    if (client != nullptr) {
        r = client->color.r / 255.0f;
        g = client->color.g / 255.0f;
        b = client->color.b / 255.0f;
        name = client->name;
        clientId = client->clientId;
    }
    ChatLog::AddItemFind(clientId, name, r, g, b, itemName);
}

void Anchor::SendPacket_GiveItem(u16 modId, s16 getItemId) {
    if (!IsSaveLoaded() || isProcessingIncomingPacket || !roomState.syncItemsAndFlags) {
        return;
    }

    if (modId == MOD_RANDOMIZER && getItemId == RG_ICE_TRAP && incomingIceTrapsFromAnchor > 0) {
        incomingIceTrapsFromAnchor = MAX(incomingIceTrapsFromAnchor - 1, 0);
        return;
    }

    // Ignore sending master sword in final Ganon fight
    if (modId == MOD_RANDOMIZER && getItemId == RG_MASTER_SWORD && gPlayState->sceneNum == SCENE_GANON_BOSS) {
        return;
    }

    nlohmann::json payload;
    payload["type"] = GIVE_ITEM;
    payload["targetTeamId"] = CVarGetString(CVAR_REMOTE_ANCHOR("TeamId"), "default");
    payload["addToQueue"] = true;
    payload["modId"] = modId;
    payload["getItemId"] = getItemId;

    SendJsonToRemote(payload);

    // Your own finds go in the chat log too (teammates get them through HandlePacket_GiveItem)
    auto ownIt = clients.find(ownClientId);
    LogItemFindToChat(ownIt != clients.end() ? &ownIt->second : nullptr,
                      CVarGetString(CVAR_REMOTE_ANCHOR("Name"), ""),
                      GetAnnouncedItemName(RetrieveGetItemEntry(modId, getItemId)));
}

void Anchor::HandlePacket_GiveItem(nlohmann::json payload) {
    if (!IsSaveLoaded() || !roomState.syncItemsAndFlags) {
        return;
    }

    uint32_t clientId = payload["clientId"].get<uint32_t>();
    AnchorClient& client = clients[clientId];
    u16 modId = payload["modId"].get<u16>();
    u16 getItemId = payload["getItemId"].get<u16>();

    GetItemEntry getItemEntry = RetrieveGetItemEntry(modId, getItemId);

    if (getItemEntry.modIndex == MOD_NONE) {
        if (getItemEntry.getItemId == GI_SWORD_BGS) {
            gSaveContext.bgsFlag = true;
        }
        Item_Give(gPlayState, getItemEntry.itemId);
    } else if (getItemEntry.modIndex == MOD_RANDOMIZER) {
        if (getItemEntry.getItemId == RG_ICE_TRAP) {
            gSaveContext.ship.pendingIceTrapCount++;
            incomingIceTrapsFromAnchor++;
        } else {
            Randomizer_Item_Give(gPlayState, getItemEntry);
        }
    }

    // Full heal if getting a heart container or piece
    if (getItemEntry.gid == GID_HEART_CONTAINER || getItemEntry.gid == GID_HEART_PIECE) {
        gSaveContext.healthAccumulator = 0x140;
    }

    // Handle if the player gets a 4th heart piece (usually handled in z_message)
    s32 heartPieces = (s32)(gSaveContext.inventory.questItems & 0xF0000000) >> (QUEST_HEART_PIECE + 4);
    if (heartPieces >= 4) {
        gSaveContext.inventory.questItems &= ~0xF0000000;
        gSaveContext.inventory.questItems += (heartPieces % 4) << (QUEST_HEART_PIECE + 4);
        gSaveContext.healthCapacity += 0x10 * (heartPieces / 4);
        gSaveContext.health += 0x10 * (heartPieces / 4);
    }

    LogItemFindToChat(&client, client.name, GetAnnouncedItemName(getItemEntry));

    if (getItemEntry.getItemCategory != ITEM_CATEGORY_JUNK) {
        if (getItemEntry.modIndex == MOD_NONE) {
            Notification::Emit({
                .itemIcon = GetTextureForItemId(getItemEntry.itemId),
                .prefix = client.name,
                .message = "found",
                .suffix = SohUtils::GetItemName(getItemEntry.itemId),
            });
        } else if (getItemEntry.modIndex == MOD_RANDOMIZER) {
            Notification::Emit({
                .prefix = client.name,
                .message = "found",
                .suffix = Rando::StaticData::RetrieveItem((RandomizerGet)getItemEntry.getItemId).GetName().english,
            });
        }
    }
}
