#include "Anchor.h"
#include <libultraship/libultraship.h>
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/SohMenu.h"
#include "soh/util.h"
#include "soh/Enhancements/FreeCam.h"

extern "C" {
#include "variables.h"
#include "functions.h"
#include "sfx.h"
}

namespace SohGui {
extern std::shared_ptr<SohMenu> mSohMenu;
extern std::shared_ptr<AnchorRoomWindow> mAnchorRoomWindow;
extern std::shared_ptr<AnchorChatWindow> mAnchorChatWindow;
} // namespace SohGui

static const char* pvpModes[3] = { "Off", "On", "On + Friendly Fire" };
static std::vector<const char*> teleportModes = { "None", "Team Only", "All" };
static std::vector<const char*> showLocationsModes = { "None", "Team Only", "All" };

static const char* chatSfxOptions[] = {
    "Message Pass",   // 0  NA_SE_SY_MESSAGE_PASS
    "Cursor Move",    // 1  NA_SE_SY_CURSOR
    "Cursor Decide",  // 2  NA_SE_SY_DECIDE
    "File Cursor",    // 3  NA_SE_SY_FSEL_CURSOR
    "Enter File",     // 4  NA_SE_SY_FSEL_DECIDE_L
    "Tambourine"      // 5  NA_SE_SY_METRONOME
};

void AnchorMainMenu(WidgetInfo& info) {
    auto anchor = Anchor::Instance;

    std::string host = CVarGetString(CVAR_REMOTE_ANCHOR("Host"), "anchor.hm64.org");
    uint16_t port = CVarGetInteger(CVAR_REMOTE_ANCHOR("Port"), 43383);
    std::string anchorTeamId = CVarGetString(CVAR_REMOTE_ANCHOR("TeamId"), "default");
    std::string anchorRoomId = CVarGetString(CVAR_REMOTE_ANCHOR("RoomId"), "");
    std::string anchorName = CVarGetString(CVAR_REMOTE_ANCHOR("Name"), "");
    bool isFormValid = !SohUtils::IsStringEmpty(host) && port > 1024 && port < 65535 &&
                       !SohUtils::IsStringEmpty(anchorRoomId) && !SohUtils::IsStringEmpty(anchorName);

    ImGui::SeparatorText("Connection Settings");

    ImGui::BeginDisabled(anchor->isEnabled);
    ImGui::Text("Host & Port");
    if (UIWidgets::InputString("##Host", &host,
                               UIWidgets::InputOptions()
                                   .Size(ImGui::GetContentRegionAvail() -
                                         ImVec2((ImGui::GetFontSize() * 5 + ImGui::GetStyle().ItemSpacing.x), 0))
                                   .Color(THEME_COLOR))) {
        CVarSetString(CVAR_REMOTE_ANCHOR("Host"), host.c_str());
        Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }

    ImGui::SameLine();
    UIWidgets::PushStyleInput(THEME_COLOR);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
    if (ImGui::InputScalar("##Port", ImGuiDataType_U16, &port)) {
        CVarSetInteger(CVAR_REMOTE_ANCHOR("Port"), port);
        Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
    UIWidgets::PopStyleInput();

    ImGui::Text("Name & Color");
    static Color_RGBA8 defaultColor = { 100, 255, 100, 255 };
    UIWidgets::CVarColorPicker("##Color", CVAR_REMOTE_ANCHOR("Color"), defaultColor);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (UIWidgets::InputString("##Name", &anchorName, UIWidgets::InputOptions().Color(THEME_COLOR))) {
        CVarSetString(CVAR_REMOTE_ANCHOR("Name"), anchorName.c_str());
        Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
    ImGui::Text("Room ID");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (UIWidgets::InputString("##RoomId", &anchorRoomId,
                               UIWidgets::InputOptions().IsSecret(anchor->isEnabled).Color(THEME_COLOR))) {
        CVarSetString(CVAR_REMOTE_ANCHOR("RoomId"), anchorRoomId.c_str());
        Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
    ImGui::Text("Team ID (Items & Flags Shared)");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (UIWidgets::InputString("##TeamId", &anchorTeamId, UIWidgets::InputOptions().Color(THEME_COLOR))) {
        CVarSetString(CVAR_REMOTE_ANCHOR("TeamId"), anchorTeamId.c_str());
        Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
    ImGui::Spacing();

    if (UIWidgets::Button("Restore Defaults", UIWidgets::ButtonOptions()
                                                  .Size(ImVec2(ImGui::GetContentRegionAvail().x / 2, 0))
                                                  .Color(UIWidgets::Colors::Red))) {
        CVarSetString(CVAR_REMOTE_ANCHOR("Host"), "anchor.hm64.org");
        CVarSetInteger(CVAR_REMOTE_ANCHOR("Port"), 43383);
        CVarSetString(CVAR_REMOTE_ANCHOR("TeamId"), "default");
        CVarSetString(CVAR_REMOTE_ANCHOR("RoomId"), "");
        CVarSetString(CVAR_REMOTE_ANCHOR("Name"), "");
        Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }

    ImGui::SameLine();

    if (UIWidgets::Button("Global Room", UIWidgets::ButtonOptions()
                                             .Color(UIWidgets::Colors::Blue)
                                             .Tooltip("Always-online public room so you don't have to experience "
                                                      "Hyrule alone. PVP and syncing are disabled."))) {
        CVarSetString(CVAR_REMOTE_ANCHOR("Host"), "anchor.hm64.org");
        CVarSetInteger(CVAR_REMOTE_ANCHOR("Port"), 43383);
        CVarSetString(CVAR_REMOTE_ANCHOR("TeamId"), "default");
        CVarSetString(CVAR_REMOTE_ANCHOR("RoomId"), "soh-global");
        Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }

    ImGui::EndDisabled();

    ImGui::Spacing();

    ImGui::BeginDisabled(!isFormValid);
    const char* buttonLabel = anchor->isEnabled ? "Disable" : "Enable";
    UIWidgets::PushStyleButton(anchor->isEnabled ? UIWidgets::ColorValues.at(UIWidgets::Colors::Red)
                                                 : UIWidgets::ColorValues.at(UIWidgets::Colors::Green));
    if (ImGui::Button(buttonLabel, ImVec2(-1.0f, 0.0f))) {
        if (anchor->isEnabled) {
            CVarClear(CVAR_REMOTE_ANCHOR("Enabled"));
            Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
            anchor->Disable();
        } else {
            CVarSetInteger(CVAR_REMOTE_ANCHOR("Enabled"), 1);
            Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
            anchor->Enable();
        }
    }
    UIWidgets::PopStyleButton();
    ImGui::EndDisabled();
    ImGui::Spacing();

    if (!anchor->isEnabled) {
        return;
    }

    if (!anchor->isConnected) {
        ImGui::Text("Connecting...");
        return;
    }

    ImGui::SeparatorText("Current Room");
    ImGui::Text("%s Connected", ICON_FA_CHECK);

    UIWidgets::PushStyleButton(THEME_COLOR);
    if (ImGui::Button("Request Team State")) {
        anchor->SendPacket_RequestTeamState();
    }
    UIWidgets::Tooltip("Try this if you are missing items or flags that your team members have collected");
    UIWidgets::PopStyleButton();

    ImGui::SameLine();

    UIWidgets::WindowButton("Toggle Anchor Room Window", CVAR_WINDOW("AnchorRoom"), SohGui::mAnchorRoomWindow);

    ImGui::Spacing();

    UIWidgets::WindowButton("Toggle Anchor Chat Window", CVAR_WINDOW("AnchorChat"), SohGui::mAnchorChatWindow);

    // MARK: Chat Settings
    ImGui::SeparatorText("Chat Settings");

    // Line the dropdowns up after the longest label
    const float labelWidth = ImGui::CalcTextSize("Chat Message SFX").x + ImGui::GetStyle().ItemSpacing.x;

    auto previewButton = [](const char* id, const char* tooltip) {
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f)); // so the glyph sits in the middle
        const float btnSize = ImGui::GetFrameHeight();
        const bool pressed = ImGui::Button(id, ImVec2(btnSize, btnSize));
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", tooltip);
        }
        ImGui::PopStyleVar(2);
        return pressed;
    };

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Chat Message SFX");
    ImGui::SameLine(labelWidth);
    {
        int sfxIndex = CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatSfx"), 0);
        const int sfxCount = IM_ARRAYSIZE(chatSfxOptions);
        if (sfxIndex < 0 || sfxIndex >= sfxCount) {
            sfxIndex = 0;
        }

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::Combo("##ChatMessageSfx", &sfxIndex, chatSfxOptions, sfxCount)) {
            CVarSetInteger(CVAR_REMOTE_ANCHOR("ChatSfx"), sfxIndex);
            Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
        }
    }
    ImGui::SameLine();
    if (previewButton(ICON_FA_PLAY "##PreviewChatSfx", "Preview selected SFX")) {
        static const u16 chatSfxIds[] = {
            NA_SE_SY_MESSAGE_PASS,
            NA_SE_SY_CURSOR,
            NA_SE_SY_DECIDE,
            NA_SE_SY_FSEL_CURSOR,
            NA_SE_SY_FSEL_DECIDE_L,
            NA_SE_SY_METRONOME
        };

        int idx = CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatSfx"), 0);
        if (idx < 0 || idx >= (int)(sizeof(chatSfxIds) / sizeof(chatSfxIds[0]))) {
            idx = 0;
        }

        Audio_PlaySoundGeneral(chatSfxIds[idx],
                            &gSfxDefaultPos, 4,
                            &gSfxDefaultFreqAndVolScale,
                            &gSfxDefaultFreqAndVolScale,
                            &gSfxDefaultReverb);
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Chat Ping SFX");
    ImGui::SameLine(labelWidth);
    {
        int pingIndex = CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatPingSound"), 0);
        if (pingIndex < 0 || pingIndex >= ANCHOR_CHAT_PING_SFX_COUNT) {
            pingIndex = 0;
        }

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::Combo("##ChatPingSfx", &pingIndex, ANCHOR_CHAT_PING_SFX_NAMES, ANCHOR_CHAT_PING_SFX_COUNT)) {
            CVarSetInteger(CVAR_REMOTE_ANCHOR("ChatPingSound"), pingIndex);
            Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Plays instead of the normal chat sound when someone @mentions you");
        }
    }
    ImGui::SameLine();
    if (previewButton(ICON_FA_PLAY "##PreviewPingSfx", "Preview selected SFX")) {
        AnchorChat_PlayPingSfx();
    }

    static std::vector<const char*> chatHotkeyOptions = {
        "Enter",  // 0
        "T"       // 1
    };

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Chat Hotkey");
    ImGui::SameLine(labelWidth);
    {
        int hotkeyIndex = CVarGetInteger(CVAR_REMOTE_ANCHOR("ChatHotkey"), 0);
        if (hotkeyIndex < 0 || hotkeyIndex >= (int)chatHotkeyOptions.size()) {
            hotkeyIndex = 0;
        }

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        if (ImGui::Combo("##ChatHotkey", &hotkeyIndex, chatHotkeyOptions.data(),
                        (int)chatHotkeyOptions.size())) {
            CVarSetInteger(CVAR_REMOTE_ANCHOR("ChatHotkey"), hotkeyIndex);
            Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
        }
    }

    ImGui::Spacing();

    UIWidgets::CVarCheckbox(
    "Show Timestamps in Chat",
    CVAR_REMOTE_ANCHOR("ChatShowTimestamps"),
    UIWidgets::CheckboxOptions()
        .Color(THEME_COLOR)
        .DefaultValue(false)
        .Tooltip("Show [HH:MM] in front of every chat message.\n"
                 "Tip: you can also right-click the chat window to toggle this."));

    UIWidgets::CVarCheckbox(
    "Show Item Finds in Chat",
    CVAR_REMOTE_ANCHOR("ChatShowItemFinds"),
    UIWidgets::CheckboxOptions()
        .Color(THEME_COLOR)
        .DefaultValue(true)
        .Tooltip("Keep a record in the chat of major items found by you and your teammates (\"Name found Item\"), "
                 "with timestamps if those are on. Needs item syncing to be on in the room.\n"
                 "Tip: you can also right-click the chat window to toggle this."));

    UIWidgets::CVarCheckbox(
    "Ping Pop-ups",
    CVAR_REMOTE_ANCHOR("ChatPingPopups"),
    UIWidgets::CheckboxOptions()
        .Color(THEME_COLOR)
        .DefaultValue(true)
        .Tooltip("When someone @mentions you while the chat window is closed, show the message as a pop-up"));

    // MARK: Dice Settings
    ImGui::SeparatorText("Dice Settings");

    UIWidgets::CVarCheckbox(
    "Show Dice Rolls in Chat",
    CVAR_REMOTE_ANCHOR("ChatShowRolls"),
    UIWidgets::CheckboxOptions()
        .Color(THEME_COLOR)
        .DefaultValue(true)
        .Tooltip("Show other players' /roll results (and play their sounds). Your own rolls always show.\n"
                 "Tip: you can also right-click the chat window to toggle this."));

    UIWidgets::CVarSliderInt("Dice Sound Volume: %d %%", CVAR_REMOTE_ANCHOR("ChatCustomSfxVolume"),
                             UIWidgets::IntSliderOptions()
                                 .Min(0)
                                 .Max(200)
                                 .DefaultValue(100)
                                 .ShowButtons(true)
                                 .Format("")
                                 .Color(THEME_COLOR)
                                 .Tooltip("Volume of the special /roll sounds (1, 67, 69 and max rolls), "
                                          "on top of the Master Volume setting"));

    {
        const bool isGlobalRoom =
            (std::string("soh-global") == CVarGetString(CVAR_REMOTE_ANCHOR("RoomId"), ""));
        const bool isHost = anchor->isEnabled && anchor->isConnected &&
                            anchor->roomState.ownerClientId == anchor->ownClientId && !isGlobalRoom;

        if (isHost) {
            if (UIWidgets::CVarSliderInt("Roll Cooldown: %d sec", CVAR_REMOTE_ANCHOR("RoomSettings.DiceCooldown"),
                                         UIWidgets::IntSliderOptions()
                                             .Min(0)
                                             .Max(ANCHOR_DICE_COOLDOWN_MAX)
                                             .DefaultValue(ANCHOR_DICE_COOLDOWN_DEFAULT)
                                             .ShowButtons(true)
                                             .Format("")
                                             .Color(THEME_COLOR)
                                             .Tooltip("How long everyone in the room has to wait between /rolls. "
                                                      "Only the room host can change this."))) {
                anchor->SendPacket_UpdateRoomState();
            }
        } else if (anchor->isConnected) {
            ImGui::TextDisabled("Roll Cooldown: %d sec (set by the room host)", anchor->GetDiceCooldownSeconds());
        }
    }

    // MARK: Photo Mode
    ImGui::SeparatorText("Photo Mode");

    UIWidgets::CVarCheckbox(
    "Show Player Nametags",
    CVAR_REMOTE_ANCHOR("ShowNametags"),
    UIWidgets::CheckboxOptions()
        .Color(THEME_COLOR)
        .DefaultValue(true)
        .Tooltip("Show other players' names above their heads"));

    {
        // Not saved: the free camera always starts off
        static bool sFreeCamFailed = false;
        bool freeCam = FreeCam_IsActive();
        if (ImGui::Checkbox("Free Camera", &freeCam)) {
            sFreeCamFailed = !FreeCam_SetEnabled(freeCam);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Fly the camera around for screenshots. Link can't move while it's on, and the HUD "
                              "is hidden.\n\n"
                              "Left stick: move\n"
                              "Right stick or C buttons: look around\n"
                              "R / Z: up / down\n"
                              "Hold B: faster    Hold A: slower\n\n"
                              "Turns off by itself on cutscenes and scene changes. Shortcut: /freecam in chat");
        }
        if (sFreeCamFailed && !FreeCam_IsActive()) {
            ImGui::SameLine();
            ImGui::TextDisabled("(only during normal gameplay)");
        }
    }

    if (!SohGui::mAnchorRoomWindow->IsVisible()) {
        SohGui::mAnchorRoomWindow->DrawElement();
    }
}

void AnchorAdminMenu(WidgetInfo& info) {
    auto anchor = Anchor::Instance;
    bool isGlobalRoom = (std::string("soh-global") == CVarGetString(CVAR_REMOTE_ANCHOR("RoomId"), ""));

    if (!anchor->isEnabled || !anchor->isConnected || anchor->roomState.ownerClientId != anchor->ownClientId ||
        isGlobalRoom) {
        return;
    }

    ImGui::SeparatorText("Room Settings (Admin Only)");

    UIWidgets::PushStyleButton(THEME_COLOR);
    if (ImGui::Button("Clear All Team State")) {
        std::set<std::string> teams;
        for (auto& [clientId, client] : Anchor::Instance->clients) {
            teams.insert(client.teamId);
        }
        for (auto& team : teams) {
            anchor->SendPacket_ClearTeamState(team);
        }
    }
    UIWidgets::PopStyleButton();

    if (UIWidgets::CVarCombobox("PvP Mode:", CVAR_REMOTE_ANCHOR("RoomSettings.PvpMode"), pvpModes,
                                UIWidgets::ComboboxOptions()
                                    .DefaultIndex(1)
                                    .LabelPosition(UIWidgets::LabelPositions::Above)
                                    .Color(THEME_COLOR))) {
        anchor->SendPacket_UpdateRoomState();
    }
    if (UIWidgets::CVarCombobox("Show Locations For:", CVAR_REMOTE_ANCHOR("RoomSettings.ShowLocationsMode"),
                                showLocationsModes,
                                UIWidgets::ComboboxOptions()
                                    .DefaultIndex(1)
                                    .LabelPosition(UIWidgets::LabelPositions::Above)
                                    .Color(THEME_COLOR))) {
        anchor->SendPacket_UpdateRoomState();
    }
    if (UIWidgets::CVarCombobox("Allow Teleporting To:", CVAR_REMOTE_ANCHOR("RoomSettings.TeleportMode"), teleportModes,
                                UIWidgets::ComboboxOptions()
                                    .DefaultIndex(1)
                                    .LabelPosition(UIWidgets::LabelPositions::Above)
                                    .Color(THEME_COLOR))) {
        anchor->SendPacket_UpdateRoomState();
    }
    if (UIWidgets::CVarCheckbox("Sync Items & Flags", CVAR_REMOTE_ANCHOR("RoomSettings.SyncItemsAndFlags"),
                                UIWidgets::CheckboxOptions().DefaultValue(true).Color(THEME_COLOR))) {
        anchor->SendPacket_UpdateRoomState();
    }
}

void AnchorInstructionsMenu(WidgetInfo& info) {
    auto anchor = Anchor::Instance;

    ImGui::SeparatorText("Usage Instructions");

    ImGui::TextWrapped("1. All players involved should start at the file select screen");

    ImGui::TextWrapped("2. Come up with a unique Room ID (this is basically your password) and enter it, along with "
                       "your desired player name and team ID and click Enable");

    ImGui::TextWrapped("3. The host should configure the randomizer settings and generate a seed, then share the newly "
                       "generated JSON spoiler file with other players.");

    ImGui::TextWrapped("4. All players should load the same JSON spoiler file (drag it into SoH window), make sure "
                       "seed icons match, then create a new file.");

    ImGui::TextWrapped("5. All players should now load into their game. IMPORTANT! If using an existing save/seed "
                       "ensure the player with the most progress loads the file first.");

    ImGui::TextWrapped("6. After everyone has loaded in, verify on the network tab that it doesn't warn about anyone "
                       "being on a wrong version or seed.");

    ImGui::Spacing();

    ImGui::TextWrapped(
        "Note: Team ID is used to group players together in the same team, sharing items and flags. Make sure all "
        "players who want to share progress use the same Team ID. All players with the same Team ID should be using "
        "the same randomizer seed, while players on different teams can use different seeds.");
}

void RegisterAnchorMenu() {
    WidgetPath path = { "Network", "Anchor", SECTION_COLUMN_1 };
    SohGui::mSohMenu->AddWidget(path, "AnchorMainMenu", WIDGET_CUSTOM)
        .CustomFunction(AnchorMainMenu)
        .HideInSearch(true);
    path.column = SECTION_COLUMN_2;
    SohGui::mSohMenu->AddWidget(path, "AnchorAdminMenu", WIDGET_CUSTOM)
        .CustomFunction(AnchorAdminMenu)
        .HideInSearch(true);
    SohGui::mSohMenu->AddWidget(path, "AnchorInstructionsMenu", WIDGET_CUSTOM)
        .CustomFunction(AnchorInstructionsMenu)
        .HideInSearch(true);
}

static RegisterMenuInitFunc menuInitFunc(RegisterAnchorMenu);
