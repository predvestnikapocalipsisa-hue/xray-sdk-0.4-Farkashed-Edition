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
u32 UILogForm::ErrorCount() { return nErrors; }
u32 UILogForm::WarningCount() { return nWarnings; }
LPCSTR UILogForm::LastError() { return LastErrorText.c_str(); }
xr_vector<xr_string> *UILogForm::List = nullptr;
int UILogForm::selectedLine = -1;
extern bool bAllowLogCommands;

namespace
{
	int LogSeverity(LPCSTR text)
	{
		if (!strncmp(text, "###", 3)) return 3;
		if (!strncmp(text, "##@", 3)) return 2;
		if (!strncmp(text, "[DEBUG]", 7)) return 0;
		if (!strncmp(text, "[INFO]", 6)) return 1;
		if (!strncmp(text, "[WARNING]", 9)) return 2;
		if (!strncmp(text, "[ERROR]", 7)) return 3;
		if (!strncmp(text, "[FATAL]", 7)) return 4;
		return 1;
	}

	xr_string LogField(LPCSTR text, int field)
	{
		if (strncmp(text, "[DEBUG]", 7) && strncmp(text, "[INFO]", 6) &&
			strncmp(text, "[WARNING]", 9) && strncmp(text, "[ERROR]", 7) && strncmp(text, "[FATAL]", 7))
			return field == 1 ? xr_string("General") : field == 2 ? xr_string("Core") : xr_string();
		const char* start = text;
		for (int i = 0; i <= field; ++i)
		{
			start = strchr(start, '[');
			if (!start) return xr_string();
			const char* end = strchr(start + 1, ']');
			if (!end) return xr_string();
			if (i == field)
			{
				xr_string value;
				value.assign(start + 1, size_t(end - start - 1));
				return value;
			}
			start = end + 1;
		}
		return field == 1 ? xr_string("General") : field == 2 ? xr_string("Core") : xr_string();
	}

	bool HasValue(const xr_vector<xr_string>& values, const xr_string& value)
	{
		for (const xr_string& existing : values)
			if (existing == value) return true;
		return false;
	}

	void ToggleValue(xr_vector<xr_string>& values, const xr_string& value)
	{
		for (xr_vector<xr_string>::iterator it = values.begin(); it != values.end(); ++it)
			if (*it == value) { values.erase(it); return; }
		values.push_back(value);
	}
}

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
		static bool severityEnabled[] = { false, true, true, true, true };
		static xr_vector<xr_string> categorySelection, subsystemSelection;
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
		const char* severityNames[] = { "Debug", "Info", "Warning", "Error", "Fatal" };
		for (int i = 0; i < 5; ++i)
		{
			if (i) ImGui::SameLine(0, 5.f * dpi);
			ImGui::Checkbox(severityNames[i], &severityEnabled[i]);
		}
		xr_vector<xr_string> categories, subsystems;
		for (const xr_string& line : *GetList())
		{
			const xr_string category = LogField(line.c_str(), 1), subsystem = LogField(line.c_str(), 2);
			if (!category.empty() && !HasValue(categories, category)) categories.push_back(category);
			if (!subsystem.empty() && !HasValue(subsystems, subsystem)) subsystems.push_back(subsystem);
		}
		auto drawFacet = [&](const char* title, xr_vector<xr_string>& available, xr_vector<xr_string>& selected)
		{
			if (ImGui::BeginCombo(title, selected.empty() ? "All" : "Selected"))
			{
				if (ImGui::Selectable("All", selected.empty())) selected.clear();
				for (const xr_string& value : available)
				{
					bool active = HasValue(selected, value);
					if (ImGui::Selectable(value.c_str(), active)) ToggleValue(selected, value);
				}
				ImGui::EndCombo();
			}
		};
		drawFacet("Category", categories, categorySelection);
		ImGui::SameLine();
		drawFacet("Subsystem", subsystems, subsystemSelection);
		ImGui::Spacing();
		if (ImGui::BeginChild("Log", ImVec2(0, 0), true))
		{
			const bool followTail = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.f;
			// Rows passing the filters, rebuilt only when something changes
			static xr_vector<int> rows;
			static u32 builtSize = 0;
			static bool builtSeverity[5] = { false, false, false, false, false };
			static xr_string builtFilter;
			const u32 size = u32(GetList()->size());
			bool filtersChanged = builtFilter != search;
			for (int i = 0; i < 5; ++i)
				if (builtSeverity[i] != severityEnabled[i]) filtersChanged = true;
			static xr_vector<xr_string> builtCategories, builtSubsystems;
			if (builtCategories.size() != categorySelection.size() || builtSubsystems.size() != subsystemSelection.size()) filtersChanged = true;
			for (const xr_string& value : categorySelection) if (!HasValue(builtCategories, value)) filtersChanged = true;
			for (const xr_string& value : subsystemSelection) if (!HasValue(builtSubsystems, value)) filtersChanged = true;
			if (size < builtSize || filtersChanged)
			{
				rows.clear();
				builtSize = 0;
				builtFilter = search;
				builtCategories = categorySelection;
				builtSubsystems = subsystemSelection;
				for (int i = 0; i < 5; ++i) builtSeverity[i] = severityEnabled[i];
			}
			for (; builtSize < size; ++builtSize)
			{
				LPCSTR text = GetList()->at(builtSize).c_str();
				const int severity = LogSeverity(text);
				const xr_string category = LogField(text, 1), subsystem = LogField(text, 2);
				const bool categoryPass = categorySelection.empty() || HasValue(categorySelection, category);
				const bool subsystemPass = subsystemSelection.empty() || HasValue(subsystemSelection, subsystem);
				const LPCSTR searchable = !strncmp(text, "###", 3) || !strncmp(text, "##@", 3) ? text + 3 : text;
				if (severityEnabled[severity] && categoryPass && subsystemPass && filter.PassFilter(searchable))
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
					const int severity = LogSeverity(text);
					if (!strncmp(text, "###", 3) || !strncmp(text, "##@", 3))
						text += 3;
					const float textWidth = ImGui::CalcTextSize(text).x + 12.f * dpi;
					widestNow = _max(widestNow, textWidth);
					ImGui::PushID(i);
					if (ImGui::Selectable("##line", selectedLine == i, 0, ImVec2(_max(width, widest), ImGui::GetTextLineHeight())))
						selectedLine = selectedLine == i ? -1 : i;
					const ImVec2 p = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
					ImVec4 color = style.Colors[ImGuiCol_Text];
					if (severity >= 2)
					{
						color = severity >= 3 ? red : yellow;
						ImGui::GetWindowDrawList()->AddRectFilled(p, end, ImGui::GetColorU32(ModernUI::Alpha(color, 0.07f)), 3.f * dpi);
						ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 2.f * dpi), ImVec2(p.x + 2.f * dpi, end.y - 2.f * dpi), ImGui::GetColorU32(color), 1.f * dpi);
					}
					ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 7.f * dpi, p.y), ImGui::GetColorU32(severity >= 2 ? ModernUI::Mix(color, style.Colors[ImGuiCol_Text], 0.25f) : color), text);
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
					copy.append(!strncmp(text, "###", 3) || !strncmp(text, "##@", 3) ? text + 3 : text).append("\r\n");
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
