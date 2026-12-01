#include "stdafx.h"
#include "ELog.h"
#include "UILogForm.h"
#include "../XrEUI/SDKMessageBox.h"
#include "../XrEUI/ModernUI.h"
#include "..\XrCore\os_clipboard.h"
#define MSG_ERROR 0x00C4C4FF
#define MSG_INFO 0x00E6FFE7
#define MSG_CONF 0x00FFE6E7
#define MSG_DEF 0x00E8E8E8
bool UILogForm::bAutoScroll = true;
u32 UILogForm::nErrors = 0;
u32 UILogForm::nWarnings = 0;
xr_string UILogForm::LastErrorText;
int UILogForm::Level = 0;
u32 UILogForm::ErrorCount() { return nErrors; }
u32 UILogForm::WarningCount() { return nWarnings; }
LPCSTR UILogForm::LastError() { return LastErrorText.c_str(); }
xr_vector<xr_string> *UILogForm::List = nullptr;
int UILogForm::selectedLine = -1;
extern bool bAllowLogCommands;
void UILogForm::AddMessage(TMsgDlgType mt, const xr_string &msg)
{
	xr_string M;
	for (int i = 0; i < msg.size(); i++)
	{
		if (msg[i] == '\r')
			continue;
		if (msg[i] == '\n')
			M += " ";
		else
			M += msg[i];
	}
	xr_string M_utf8 = XrUIManager::ConvertCP1251ToUTF8(M.c_str());
	switch (mt)
	{
	case mtError:
		++nErrors;
		LastErrorText = M_utf8;
		M_utf8.insert(0, "###");
		break;
	case mtConfirmation:
		++nWarnings;
		M_utf8.insert(0, "##@");
		break;
	}
	GetList()->push_back(M_utf8);
}

void UILogForm::AddDlgMessage(TMsgDlgType mt, const xr_string &msg)
{
	AddMessage(mt, msg);
    SDKDialogs::Notify(msg.c_str(), mt == mtError ? "Error" : mt == mtConfirmation ? "Warning" : "Information",
        MB_OK | (mt == mtError ? MB_ICONERROR : mt == mtConfirmation ? MB_ICONWARNING : MB_ICONINFORMATION));
}

void UILogForm::Show()
{
	bAllowLogCommands = true;
}

void UILogForm::Hide()
{
	bAllowLogCommands = false;
}

void UILogForm::Update()
{
	if (bAllowLogCommands)
	{
		bool NeedCopy = false;
		if (!ImGui::Begin("Log", &bAllowLogCommands))
		{
			ImGui::End();
			return;
		}
		const float dpi = XrUIManager::GetUIScale();
		const ImGuiStyle &style = ImGui::GetStyle();
		const float button = ImGui::GetFrameHeight() + 2.f * dpi;
		static char search[128] = {};
		static ImGuiTextFilter filter;
		if (ModernUI::SearchField("##Search log", "Filter, -word to exclude", search, sizeof(search), _max(60.f * dpi, ImGui::GetContentRegionAvail().x - (button + 2.f * dpi) * 4.f)))
		{
			strcpy_s(filter.InputBuf, search);
			filter.Build();
		}
		ImGui::SameLine(0, 4.f * dpi);
		if (ModernUI::IconButton("autoscroll", "Download", button, bAutoScroll ? "Auto scroll is on" : "Auto scroll is off", bAutoScroll))
			bAutoScroll = !bAutoScroll;
		ImGui::SameLine(0, 2.f * dpi);
		if (ModernUI::IconButton("copy", "Copy", button, "Copy shown messages"))
			NeedCopy = true;
		ImGui::SameLine(0, 2.f * dpi);
		if (ModernUI::IconButton("flush", "Save", button, "Flush the log file"))
			FlushLog();
		ImGui::SameLine(0, 2.f * dpi);
		if (ModernUI::IconButton("clear", "Delete", button, "Clear"))
		{
			GetList()->clear();
			selectedLine = -1;
			nErrors = nWarnings = 0;
			LastErrorText.clear();
		}

		const ImVec4 red(0.96f, 0.36f, 0.36f, 1.f), yellow(0.97f, 0.74f, 0.28f, 1.f);
		// Severity, the highlight slides between the segments
		{
			const char *names[] = {"All", "Warnings", "Errors"};
			const u32 counts[] = {u32(GetList()->size()), nWarnings, nErrors};
			const ImVec4 tints[] = {style.Colors[ImGuiCol_CheckMark], yellow, red};
			const float width = ImGui::GetContentRegionAvail().x, height = ImGui::GetFrameHeight() + 2.f * dpi, part = width / 3.f;
			const ImVec2 p = ImGui::GetCursorScreenPos();
			ImDrawList *draw = ImGui::GetWindowDrawList();
			draw->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::GetColorU32(ImGuiCol_FrameBg), style.FrameRounding);
			static float slide = 0.f;
			slide = ModernUI::Step(slide, float(Level), 16.f);
			draw->AddRectFilled(ImVec2(p.x + slide * part + 2.f * dpi, p.y + 2.f * dpi), ImVec2(p.x + (slide + 1.f) * part - 2.f * dpi, p.y + height - 2.f * dpi),
				ImGui::GetColorU32(ModernUI::Alpha(tints[Level], 0.22f)), style.FrameRounding * 0.8f);
			for (int i = 0; i < 3; ++i)
			{
				ImGui::SetCursorScreenPos(ImVec2(p.x + i * part, p.y));
				if (ImGui::InvisibleButton(names[i], ImVec2(part, height)))
					Level = i;
				const float over = ModernUI::AnimateState(ImGui::GetStateStorage(), ImGui::GetID(names[i]), ImGui::IsItemHovered() || Level == i);
				string64 text;
				if (i)
					xr_sprintf(text, "%s %u", names[i], counts[i]);
				else
					xr_strcpy(text, names[i]);
				const ImVec2 size = ImGui::CalcTextSize(text);
				const ImVec4 ink = ModernUI::Mix(style.Colors[ImGuiCol_TextDisabled], Level == i ? tints[i] : style.Colors[ImGuiCol_Text], over);
				draw->PushClipRect(ImVec2(p.x + i * part, p.y), ImVec2(p.x + (i + 1) * part, p.y + height), true);
				draw->AddText(ImVec2(floorf(p.x + i * part + _max(2.f, (part - size.x) * 0.5f)), floorf(p.y + (height - size.y) * 0.5f)), ImGui::GetColorU32(ink), text);
				draw->PopClipRect();
			}
		}
		ImGui::Spacing();
		if (ImGui::BeginChild("Log", ImVec2(0, 0), true))
		{
			const bool followTail = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.f;
			// Rows passing the filters, rebuilt only when something changes
			static xr_vector<int> rows;
			static u32 builtSize = 0;
			static int builtLevel = -1;
			static xr_string builtFilter;
			const u32 size = u32(GetList()->size());
			const auto level = [](LPCSTR text) { return !strncmp(text, "###", 3) ? 2 : !strncmp(text, "##@", 3) ? 1 : 0; };
			if (size < builtSize || builtLevel != Level || builtFilter != search)
			{
				rows.clear();
				builtSize = 0;
				builtLevel = Level;
				builtFilter = search;
			}
			for (; builtSize < size; ++builtSize)
			{
				LPCSTR text = GetList()->at(builtSize).c_str();
				const int severity = level(text);
				if (severity >= Level && filter.PassFilter(severity ? text + 3 : text))
					rows.push_back(int(builtSize));
			}
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, 1.f * dpi));
			ImGuiListClipper clipper;
			clipper.Begin(int(rows.size()), ImGui::GetTextLineHeightWithSpacing());
			float width = ImGui::GetContentRegionAvail().x;
			static float widest = 0.f;
			float widestNow = 0.f;
			while (clipper.Step())
			{
				for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
				{
					const int i = rows[row];
					LPCSTR text = GetList()->at(i).c_str();
					const int severity = level(text);
					if (severity)
						text += 3;
					const float textWidth = ImGui::CalcTextSize(text).x + 12.f * dpi;
					widestNow = _max(widestNow, textWidth);
					ImGui::PushID(i);
					if (ImGui::Selectable("##line", selectedLine == i, 0, ImVec2(_max(width, widest), ImGui::GetTextLineHeight())))
						selectedLine = selectedLine == i ? -1 : i;
					const ImVec2 p = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
					ImVec4 color = style.Colors[ImGuiCol_Text];
					if (severity)
					{
						color = severity == 2 ? red : yellow;
						ImGui::GetWindowDrawList()->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(color, 0.07f)), 3.f * dpi);
						ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 2.f * dpi), ImVec2(p.x + 2.f * dpi, end.y - 2.f * dpi), ImGui::GetColorU32(color), 1.f * dpi);
					}
					ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 7.f * dpi, p.y), ImGui::GetColorU32(severity ? ModernUI::Mix(color, style.Colors[ImGuiCol_Text], 0.25f) : color), text);
					if (ImGui::BeginPopupContextItem("line"))
					{
						if (ImGui::MenuItem("Copy line"))
							os_clipboard::copy_to_clipboard(text);
						if (ImGui::MenuItem("Copy filtered messages"))
							NeedCopy = true;
						ImGui::EndPopup();
					}
					ImGui::PopID();
				}
			}
			clipper.End();
			widest = widestNow;
			ImGui::PopStyleVar();
			if (NeedCopy)
			{
				xr_string copy;
				for (int i : rows)
				{
					LPCSTR text = GetList()->at(i).c_str();
					copy.append(level(text) ? text + 3 : text).append("\r\n");
				}
				os_clipboard::copy_to_clipboard(copy.c_str());
			}
			if (bAutoScroll && followTail)
				ImGui::SetScrollHereY(1.f);
		}
		ImGui::EndChild();
		ImGui::End();
	}
}

void UILogForm::Destroy()
{
	xr_delete(List);
}

xr_vector<xr_string> *UILogForm::GetList()
{
	if (!List)
		List = xr_new<xr_vector<xr_string>>();
	return List;
}
