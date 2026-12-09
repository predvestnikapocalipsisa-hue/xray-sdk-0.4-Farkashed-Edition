#pragma once
#include "imgui.h"
#include "XrUIManager.h"
#include "SDKSettingsUI.h"
#include "../../Launcher/DiscordSettings.h"
#include <algorithm>
#include <cstring>
#include <cstdio>

namespace FarkashedDiscord
{
    inline void SettingsText(const char* label, std::string& value, size_t capacity = 128, const char* hint = "")
    {
        char buffer[ImageUrlMaxBytes + 1] = {};
        const size_t length = (std::min)(value.size(), capacity - 1);
        std::memcpy(buffer, value.data(), length);
        if (ImGui::InputTextWithHint(label, hint, buffer, capacity)) value = buffer;
    }

    // A text setting as a row of a card
    inline void TextRow(const char* label, const char* hint, std::string& value, size_t capacity = 128, const char* placeholder = "")
    {
        SettingsUI::Row(label, hint);
        ImGui::PushID(label);
        SettingsText("##value", value, capacity, placeholder);
        ImGui::PopID();
        SettingsUI::RowEnd();
    }

    inline void DrawImageSettings(const char* title, const char* hint, ImageSource& source, std::string& image, std::string& tooltip)
    {
        ImGui::PushID(title);
        SettingsUI::Row(title, hint);
        int selection = static_cast<int>(source);
        static const char* const kinds[] = { "None", "Asset key", "URL" };
        if (SettingsUI::Segmented("source", &selection, kinds, 3))
        {
            const auto previous = source;
            source = static_cast<ImageSource>(selection);
            if (source != ImageSource::None && previous != source && InferImageSource(image) != source)
                image.clear();
        }
        SettingsUI::RowEnd();
        if (source == ImageSource::AssetKey) TextRow("Asset key", "The name of an image uploaded to the Discord application", image, 513, "logo");
        if (source == ImageSource::ExternalUrl)
            TextRow("Image URL", "A public, direct link; animated GIFs work", image, ImageUrlMaxBytes + 1, "https://example.com/image.gif");
        if (source != ImageSource::None) TextRow("Hover text", "Shown when the image is pointed at", tooltip);
        ImGui::PopID();
    }

    inline void DrawSettings()
    {
        static Settings saved = []() { Settings s; LoadSettings(s); return s; }();
        static Settings draft = saved;
        static std::string message;
        static ULONGLONG nextReload = 0;
        // Changing the master switch must not apply any edits to the custom activity.
        const auto now = GetTickCount64();
        if (now >= nextReload)
        {
            nextReload = now + 1000;
            Settings current;
            if (LoadSettings(current) && Serialize(current) != Serialize(saved))
            {
                if (Serialize(draft) == Serialize(saved)) draft = current;
                saved = current;
                draft.enabled = saved.enabled;
            }
        }
        const float dpi = SettingsUI::Dpi();

        SettingsUI::BeginCard("presence", "Rich Presence", "Chat", XrUIManager::GetDiscordStatus());
        SettingsUI::Row("Show activity in Discord", "Your profile tells what you are editing", SettingsUI::SwitchWidth());
        bool enabled = saved.enabled;
        if (SettingsUI::Switch("##enabled", &enabled))
        {
            Settings updated = saved;
            LoadSettings(updated);
            updated.enabled = enabled;
            if (SaveSettings(updated))
            {
                if (Serialize(draft) == Serialize(saved)) draft = updated;
                saved = updated;
                draft.enabled = enabled;
                message.clear();
            }
            else message = "Could not save the Discord RPC switch.";
        }
        SettingsUI::RowEnd();
        SettingsUI::Row("Custom activity", "Your own text, images and buttons instead of the standard card", SettingsUI::SwitchWidth());
        if (SettingsUI::Switch("##custom", &draft.custom)) message.clear();
        SettingsUI::RowEnd();
        char application[96];
        snprintf(application, sizeof(application), "Application ID: %s", ApplicationId);
        SettingsUI::Note(application);
        SettingsUI::EndCard();

        // ---- what is unsaved, and the buttons for it
        const bool dirty = Serialize(draft) != Serialize(saved);
        SettingsUI::BeginCard("actions", nullptr);
        {
            const float button = 110.f * dpi;
            const float textWidth = SettingsUI::InnerWidth() - button * 3.f - ImGui::GetStyle().ItemSpacing.x * 3.f;
            const ImVec2 start = ImGui::GetCursorScreenPos();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textWidth);
            if (!message.empty()) ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_CheckMark], "%s", message.c_str());
            else if (dirty) ImGui::TextUnformatted("Unsaved changes. Click Apply & Save.");
            else ImGui::TextDisabled("Everything is saved.");
            ImGui::PopTextWrapPos();
            ImGui::SetCursorScreenPos(ImVec2(start.x + textWidth + ImGui::GetStyle().ItemSpacing.x, start.y - ImGui::GetStyle().FramePadding.y));
            ImGui::BeginDisabled(!dirty);
            if (SettingsUI::PrimaryButton("Apply & Save", ImVec2(button, 0)))
            {
                message = Validate(draft);
                if (message.empty())
                {
                    if (SaveSettings(draft)) { saved = draft; message.clear(); }
                    else message = "Could not save Discord settings.";
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Reload", ImVec2(button, 0)))
            {
                if (LoadSettings(saved)) { draft = saved; message.clear(); }
                else message = "No valid saved settings found.";
            }
            ImGui::SameLine();
            if (ImGui::Button("Defaults", ImVec2(button, 0)))
            {
                draft = Settings();
                draft.enabled = saved.enabled;
                message.clear();
            }
        }
        SettingsUI::EndCard();

        ImGui::BeginDisabled(!draft.custom);
        SettingsUI::BeginCard("activity", "Activity", "Log", "{environment} and {document} are replaced; empty fields are hidden");
        TextRow("Name", "The title of the activity", draft.name);
        SettingsUI::Row("Name in Details", "Use the name as the Details line and the short status", SettingsUI::SwitchWidth());
        SettingsUI::Switch("##name_details", &draft.showNameInDetails);
        SettingsUI::RowEnd();
        SettingsUI::Row("Activity type");
        {
            const int types[] = { 0, 2, 3, 5 };
            static const char* const names[] = { "Playing", "Listening", "Watching", "Competing" };
            int selected = 0;
            for (int i = 0; i < 4; ++i) if (types[i] == draft.type) selected = i;
            if (SettingsUI::Segmented("type", &selected, names, 4)) draft.type = types[selected];
        }
        SettingsUI::RowEnd();
        ImGui::BeginDisabled(draft.showNameInDetails);
        TextRow("Details", "The first line under the name", draft.details);
        ImGui::EndDisabled();
        TextRow("State", "The second line", draft.state);
        SettingsUI::EndCard();

        SettingsUI::BeginCard("images", "Images", "Image");
        DrawImageSettings("Large image", "The big picture of the card", draft.largeImageSource, draft.largeImageKey, draft.largeImageText);
        DrawImageSettings("Small image", "The badge in its corner", draft.smallImageSource, draft.smallImageKey, draft.smallImageText);
        SettingsUI::EndCard();

        SettingsUI::BeginCard("timer", "Timer", "Clock");
        SettingsUI::Row("Show", "Time spent in the SDK, or exact moments");
        static const char* const timers[] = { "Hidden", "Session", "Timestamps" };
        SettingsUI::Segmented("timer", &draft.timer, timers, 3);
        SettingsUI::RowEnd();
        if (draft.timer == 2)
        {
            SettingsUI::Row("Start", "Unix time in seconds, 0 for none");
            ImGui::InputScalar("##start", ImGuiDataType_S64, &draft.start);
            SettingsUI::RowEnd();
            SettingsUI::Row("End", "Unix time in seconds, 0 for none");
            ImGui::InputScalar("##end", ImGuiDataType_S64, &draft.end);
            SettingsUI::RowEnd();
        }
        SettingsUI::EndCard();

        SettingsUI::BeginCard("buttons", "Buttons", "Link", "Visible to other Discord users; clear both fields to remove a button");
        for (int i = 0; i < 2; ++i)
        {
            ImGui::PushID(i);
            char label[32], url[32];
            snprintf(label, sizeof(label), "Button %d", i + 1);
            snprintf(url, sizeof(url), "Button %d link", i + 1);
            TextRow(label, "Its caption", draft.buttonLabel[i], 33);
            TextRow(url, "Where it leads", draft.buttonUrl[i], 513, "https://");
            ImGui::PopID();
        }
        SettingsUI::EndCard();

        SettingsUI::BeginCard("advanced", "Advanced", "Settings", "Metadata only: the SDK does not handle game invites or join commands");
        static bool advanced = false;
        SettingsUI::Row("Show party and secrets", nullptr, SettingsUI::SwitchWidth());
        SettingsUI::Switch("##advanced", &advanced);
        SettingsUI::RowEnd();
        if (advanced)
        {
            TextRow("Party ID", nullptr, draft.partyId);
            SettingsUI::Row("Party size");
            ImGui::InputInt("##party_size", &draft.partySize);
            SettingsUI::RowEnd();
            SettingsUI::Row("Party maximum");
            ImGui::InputInt("##party_max", &draft.partyMax);
            SettingsUI::RowEnd();
            TextRow("Match secret", nullptr, draft.matchSecret);
            TextRow("Join secret", nullptr, draft.joinSecret);
            TextRow("Spectate secret", nullptr, draft.spectateSecret);
            SettingsUI::Row("Instance", nullptr, SettingsUI::SwitchWidth());
            SettingsUI::Switch("##instance", &draft.instance);
            SettingsUI::RowEnd();
        }
        SettingsUI::EndCard();
        ImGui::EndDisabled();
    }
}
