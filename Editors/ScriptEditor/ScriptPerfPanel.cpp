// The Performance panel of the Script Editor: the cost of the open script and of every script of the game,
// marks in the code and a local language model (Ollama) that suggests how to make a function faster
#include "stdafx.h"
#include "ScriptIde.h"
#include "../XrEUI/ModernUI.h"
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <set>

namespace
{
const ImU32 kDim = IM_COL32(140, 144, 154, 255);
const ImU32 kPerfInk = IM_COL32(190, 130, 250, 255);

ImVec4 Col(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

ImU32 VerdictColor(float score)
{
	return score < 15.f ? IM_COL32(110, 200, 130, 255) : score < 100.f ? IM_COL32(230, 190, 70, 255) : score < 400.f ? IM_COL32(240, 140, 70, 255)
																										  : IM_COL32(240, 90, 90, 255);
}

ImU32 SeverityColor(ScriptPerf::ESeverity s)
{
	return s == ScriptPerf::kHigh ? IM_COL32(240, 90, 90, 255) : s == ScriptPerf::kMedium ? IM_COL32(235, 160, 70, 255) : kDim;
}

ImU32 FrequencyColor(ScriptPerf::EFrequency f)
{
	switch (f)
	{
	case ScriptPerf::kEvent: return IM_COL32(130, 178, 255, 255);
	case ScriptPerf::kFrequent: return IM_COL32(86, 201, 176, 255);
	case ScriptPerf::kFrame: return IM_COL32(240, 140, 70, 255);
	case ScriptPerf::kPerObject: return IM_COL32(240, 90, 130, 255);
	default: return kDim;
	}
}

// A small colored label
void Chip(const char *text, ImU32 color, float width = 0.f)
{
	const ImVec2 size = ImGui::CalcTextSize(text);
	const float w = std::max(width, size.x + 10.f), h = ImGui::GetTextLineHeight();
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	ImVec4 bg = Col(color);
	bg.w = 0.18f;
	draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), ImGui::GetColorU32(bg), 4.f);
	draw->AddText(ImVec2(pos.x + (w - size.x) * 0.5f, pos.y), color, text);
	ImGui::Dummy(ImVec2(w, h));
}

void Heading(const char *text)
{
	ImGui::Spacing();
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextColored(Col(IM_COL32(200, 204, 214, 255)), "%s", text);
	ImGui::PopFont();
}

bool SmallIconButton(const char *id, const char *icon, const char *tip, bool enabled = true)
{
	const float size = ImGui::GetTextLineHeight() + 2.f;
	ImGui::PushID(id);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const bool clicked = ImGui::InvisibleButton("##b", ImVec2(size, size)) && enabled;
	const bool hovered = ImGui::IsItemHovered();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	if (hovered && enabled)
		draw->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), ImGui::GetColorU32(ImGuiCol_ButtonHovered), 4.f);
	const float s = size * 0.7f;
	ModernUI::DrawPath(ModernUI::IconPath(icon), ImVec2(pos.x + (size - s) * 0.5f, pos.y + (size - s) * 0.5f), s,
		enabled ? kPerfInk : ImGui::GetColorU32(ImGuiCol_TextDisabled), draw);
	if (hovered && tip)
		ImGui::SetTooltip("%s", tip);
	ImGui::PopID();
	return clicked;
}

std::string Trim(const std::string &s)
{
	const size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return std::string();
	const size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

std::string ShortName(const std::string &name)
{
	const size_t at = name.find_last_of(".:");
	return at == std::string::npos ? name : name.substr(at + 1);
}

// The model may copy the numbers of the lines it was shown ("12: code"): they go away
std::string StripNumbers(const std::string &code)
{
	std::vector<std::string> lines;
	size_t at = 0;
	bool numbered = true, any = false;
	while (at <= code.size())
	{
		size_t nl = code.find('\n', at);
		if (nl == std::string::npos)
			nl = code.size();
		lines.push_back(code.substr(at, nl - at));
		at = nl + 1;
		const std::string &l = lines.back();
		if (l.find_first_not_of(" \t\r") == std::string::npos)
			continue;
		any = true;
		size_t k = 0;
		while (k < l.size() && l[k] == ' ')
			++k;
		const size_t digits = k;
		while (k < l.size() && std::isdigit((unsigned char)l[k]))
			++k;
		if (k == digits || k + 1 > l.size() || l[k] != ':')
			numbered = false;
	}
	if (!numbered || !any)
		return code;
	std::string out;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		std::string l = lines[i];
		const size_t colon = l.find(':');
		if (colon != std::string::npos && l.find_first_not_of(" \t\r") != std::string::npos)
		{
			l.erase(0, colon + 1);
			if (!l.empty() && l[0] == ' ')
				l.erase(0, 1);
		}
		out += l;
		if (i + 1 < lines.size())
			out += "\n";
	}
	return out;
}

bool IsWordChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }

struct ModelInfo
{
	const char *name, *size, *note;
};
const ModelInfo kModels[] = {
	{"qwen2.5-coder:7b", "~4.7 GB", "the best balance: a GPU with 6+ GB or 16 GB of RAM"},
	{"qwen2.5-coder:3b", "~1.9 GB", "for a weak PC: faster, simpler answers"},
	{"qwen2.5-coder:14b", "~9 GB", "smarter, needs a strong GPU (12+ GB)"},
};

const char *const kLanguages[] = {"Russian", "English", "Ukrainian"};

// What X-Ray scripts are known to pay for: the model is told this instead of the whole documentation
std::string SystemPrompt(const std::string &language)
{
	return "You are an expert in Lua 5.1 (LuaJIT) scripting for the X-Ray engine (S.T.A.L.K.E.R.: Shadow of Chernobyl, Clear Sky, "
		   "Call of Pripyat, Anomaly). You help a modder make a script function faster without changing what it does.\n\n"
		   "Performance facts of X-Ray scripts:\n"
		   "- actor_on_update, npc_on_update, monster_on_update, object binders' update() and scheme evaluators run every frame or "
		   "for every object every frame: they must be cheap. Throttle work with time_global(): keep a 'next check' time and return "
		   "early (typical periods 100-1000 ms).\n"
		   "- ini_file(\"...\") parses a file: create it once at load and keep it in a local upvalue. system_ini()/ini:r_string_ex/"
		   "r_float_ex/line_exist are string lookups: read values once and cache them in a table.\n"
		   "- Iterating every object (for id = 1, 65534 do alife():object(id) or level.object_by_id(id)) is very expensive: keep your "
		   "own lists filled in on spawn/destroy callbacks, or iterate a smart/squad's members only.\n"
		   "- level.object_by_id, alife():object, db.storage lookups, game.translate_string, utils/string functions are not free: "
		   "call them once per run and keep the result in a local.\n"
		   "- Use obj:position():distance_to_sqr(pos) and compare with the squared radius instead of distance_to.\n"
		   "- printf/log/get_console():execute in hot code cost a lot: remove them or guard them with a debug flag.\n"
		   "- Do not create tables ({}) or closures (function() end) every frame; reuse them. Do not build strings with .. in loops; "
		   "collect parts in a table and table.concat them.\n"
		   "- Make hot globals local (local math_floor = math.floor) at the top of the file when used in loops.\n"
		   "- collectgarbage, loadstring, string.format and string.find with patterns in hot code are slow.\n\n"
		   "Rules for the answer:\n"
		   "- Only use engine functions and methods that appear in the given code or in the given API list. Never invent engine "
		   "functions, callbacks or fields. If you are unsure that a function exists, keep the original call.\n"
		   "- Keep the behaviour, the function's name, its parameters and its declaration form (local function, module function, "
		   "class method) the same. New upvalues (caches, timers) may be declared right before the function.\n"
		   "- Answer in " +
		   language +
		   ". First a short list of the real problems (what costs and why, at most 6 points, refer to line numbers). "
		   "Then exactly one ```lua code block with the complete rewritten function (and the upvalues it needs right before it), "
		   "ready to replace the original. If the function is already fine, say so and give no code.\n"
		   "- Be brief. No general advice that does not apply to this code.";
}
} // namespace

// ================================================================ the report of a document

void ScriptIde::UpdatePerf(Document &doc, bool now)
{
	const unsigned version = doc.editor.Version();
	if (doc.perfVersion == version || (!now && ImGui::GetTime() - doc.changedAt < 0.8))
		return;
	doc.perfVersion = version;
	std::vector<std::string> lines;
	lines.reserve(doc.editor.LineCount());
	for (int i = 0; i < doc.editor.LineCount(); ++i)
		lines.push_back(doc.editor.Line(i));
	std::string module = doc.title;
	const size_t dot = module.find_last_of('.');
	if (dot != std::string::npos)
		module.resize(dot);
	doc.perf = ScriptPerf::Analyze(lines, module);

	doc.perfMarkers.clear();
	for (const ScriptPerf::Finding &f : doc.perf.findings)
	{
		if (f.score < 4.f || doc.perfMarkers.size() >= 80)
			continue;
		CodeEditor::Marker m{f.line, "Performance: " + f.title};
		if (!f.fix.empty())
			m.message += "\n" + f.fix;
		m.col = f.length > 0 ? f.col : -1;
		m.length = f.length;
		m.perf = true;
		doc.perfMarkers.push_back(m);
	}
	ApplyMarkers(doc);
}

void ScriptIde::ApplyMarkers(Document &doc)
{
	if (!m_PerfMarks || doc.perfMarkers.empty())
	{
		doc.editor.SetMarkers(doc.errors);
		return;
	}
	std::vector<CodeEditor::Marker> all = doc.errors;
	all.insert(all.end(), doc.perfMarkers.begin(), doc.perfMarkers.end());
	doc.editor.SetMarkers(all);
}

// ================================================================ the panel

void ScriptIde::DrawPerformance()
{
	if (!ImGui::Begin("Performance###ScriptPerf"))
	{
		ImGui::End();
		return;
	}
	Document *doc = Active();
	if (doc)
		UpdatePerf(*doc);

	// the bar: what is shown
	const char *modes[] = {"This script", "All scripts"};
	for (int i = 0; i < 2; ++i)
	{
		if (i)
			ImGui::SameLine(0, 2);
		const bool on = m_PerfMode == i;
		ImGui::PushStyleColor(ImGuiCol_Button, on ? ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive) : ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
		if (ImGui::SmallButton(modes[i]))
			m_PerfMode = i;
		ImGui::PopStyleColor();
	}
	ImGui::SameLine(0, 16);
	if (ImGui::Checkbox("Marks in code", &m_PerfMarks))
	{
		for (auto &d : m_Docs)
			ApplyMarkers(*d);
		SaveSettings();
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Violet wavy lines under the code that is likely slow");
	ImGui::SameLine(0, 16);
	ImGui::TextColored(Col(kDim), "(?)");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("An estimate from the text, not a measurement: how often every function runs (every frame,\n"
						  "for every object, on an event, once) times what in it is known to be slow in X-Ray.\n"
						  "Use it to find where to look; check the real cost in the game with the profiler.");

	if (ImGui::BeginTable("##perf", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV, ImGui::GetContentRegionAvail()))
	{
		ImGui::TableSetupColumn("report", ImGuiTableColumnFlags_WidthStretch, 0.55f);
		ImGui::TableSetupColumn("ai", ImGuiTableColumnFlags_WidthStretch, 0.45f);
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		ImGui::BeginChild("##report", ImVec2(0, 0), false);
		if (m_PerfMode == 0)
			DrawPerfFile(doc);
		else
			DrawPerfProject();
		ImGui::EndChild();
		ImGui::TableSetColumnIndex(1);
		ImGui::BeginChild("##ai", ImVec2(0, 0), false);
		DrawAi(doc);
		ImGui::EndChild();
		ImGui::EndTable();
	}
	ImGui::End();
}

void ScriptIde::DrawPerfFile(Document *doc)
{
	if (!doc)
	{
		ImGui::TextColored(Col(kDim), "Open a script to see what in it may be slow");
		return;
	}
	const ScriptPerf::Report &r = doc->perf;
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextUnformatted(doc->title.c_str());
	ImGui::PopFont();
	ImGui::SameLine(0, 10);
	Chip(r.verdict.c_str(), VerdictColor(r.score));
	ImGui::SameLine(0, 10);
	ImGui::TextColored(Col(kDim), "score %.0f", r.score);

	// the functions, the costliest first
	std::vector<int> order;
	for (int i = 0; i < int(r.functions.size()); ++i)
		if (r.functions[i].score >= 0.5f || r.functions[i].frequency >= ScriptPerf::kFrame)
			order.push_back(i);
	std::sort(order.begin(), order.end(), [&](int a, int b) { return r.functions[a].score > r.functions[b].score; });
	if (order.size() > 40)
		order.resize(40);

	Heading("Functions");
	if (order.empty())
		ImGui::TextColored(Col(kDim), "Nothing costly: the functions run rarely or do little");
	const float badge = ImGui::CalcTextSize("every frame").x + 10.f;
	for (int i : order)
	{
		const ScriptPerf::Function &f = r.functions[i];
		ImGui::PushID(i);
		if (SmallIconButton("ai", "Wand", "Ask the model how to make this function faster", !m_Ai.Busy() && m_Ai.State() == AiAssist::Client::kReady))
			AskAi(*doc, i);
		ImGui::SameLine(0, 4);
		Chip(ScriptPerf::FrequencyShort(f.frequency), FrequencyColor(f.frequency), badge);
		ImGui::SameLine(0, 8);
		const std::string label = f.name + "##f";
		if (ImGui::Selectable(label.c_str(), m_PerfSelected == i, ImGuiSelectableFlags_AllowItemOverlap,
				ImVec2(std::max(10.f, ImGui::GetContentRegionAvail().x - 130.f), 0)))
		{
			m_PerfSelected = i;
			doc->editor.GoToLine(f.line);
			doc->editor.Focus();
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			ImGui::Text("Runs %s", ScriptPerf::FrequencyName(f.frequency));
			if (!f.reason.empty())
				ImGui::TextColored(Col(kDim), "%s", f.reason.c_str());
			ImGui::TextColored(Col(kDim), "Lines %d-%d, %d calls, %d loops%s", f.line + 1, f.endLine + 1, f.calls, f.loops,
				f.throttled ? ", checks the time before working" : "");
			ImGui::EndTooltip();
		}
		ImGui::SameLine();
		ImGui::TextColored(Col(VerdictColor(f.score * 2.f)), "%7.1f", f.score);
		if (f.findings)
		{
			ImGui::SameLine();
			ImGui::TextColored(Col(kDim), "%d!", f.findings);
		}
		ImGui::PopID();
	}

	Heading("What may be slow");
	if (r.findings.empty())
		ImGui::TextColored(Col(kDim), "Nothing found");
	int shown = 0;
	for (size_t k = 0; k < r.findings.size() && shown < 100; ++k, ++shown)
	{
		const ScriptPerf::Finding &f = r.findings[k];
		ImGui::PushID(int(k) + 10000);
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float h = ImGui::GetTextLineHeight();
		if (ImGui::Selectable("##fd", false, 0, ImVec2(0, h)))
		{
			doc->editor.GoToLine(f.line, f.col);
			if (f.length > 0)
				doc->editor.Select(CodeEditor::Coord{f.line, f.col}, CodeEditor::Coord{f.line, f.col + f.length});
			doc->editor.Focus();
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.f);
			ImGui::PushFont(ModernUI::BoldFont());
			ImGui::TextUnformatted(f.title.c_str());
			ImGui::PopFont();
			if (!f.why.empty())
				ImGui::TextUnformatted(f.why.c_str());
			if (!f.fix.empty())
			{
				ImGui::Spacing();
				ImGui::TextColored(Col(IM_COL32(110, 200, 130, 255)), "%s", f.fix.c_str());
			}
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
		}
		ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(pos.x + h * 0.5f, pos.y + h * 0.5f), 3.5f, SeverityColor(f.severity));
		ImGui::SameLine(0, 0);
		ImGui::SetCursorScreenPos(ImVec2(pos.x + h + 4, pos.y));
		ImGui::TextColored(Col(kDim), "%5d", f.line + 1);
		ImGui::SameLine(0, 10);
		ImGui::TextUnformatted(f.title.c_str());
		ImGui::PopID();
	}
}

void ScriptIde::StartPerfScan()
{
	if (!m_Project)
		return;
	std::vector<std::pair<std::wstring, std::string>> files;
	for (const ScriptProject::File &f : m_Project->files)
		files.emplace_back(f.path, f.module);
	m_PerfScanner.Start(std::move(files), [](const std::wstring &path, std::string &text) { return ScriptProject::ReadBytes(path, text); });
}

void ScriptIde::DrawPerfProject()
{
	m_PerfScanner.Take(m_PerfRows);
	if (!m_Project || m_Project->files.empty())
	{
		ImGui::TextColored(Col(kDim), "Choose the scripts folder to rank its scripts");
		return;
	}
	if (m_PerfScanner.Busy())
	{
		const float fraction = m_PerfScanner.Total() ? float(m_PerfScanner.Done()) / float(m_PerfScanner.Total()) : 0.f;
		const std::string text = std::to_string(m_PerfScanner.Done()) + " / " + std::to_string(m_PerfScanner.Total());
		ImGui::ProgressBar(fraction, ImVec2(std::min(260.f, ImGui::GetContentRegionAvail().x), 0), text.c_str());
	}
	else if (ImGui::Button(m_PerfRows.empty() ? "Rank all the scripts" : "Rank again"))
		StartPerfScan();
	if (!m_PerfScanner.Busy() && !m_PerfRows.empty())
	{
		ImGui::SameLine();
		int heavy = 0;
		for (const auto &row : m_PerfRows)
			heavy += row.score >= 100.f;
		ImGui::TextColored(Col(kDim), "%d scripts, %d heavy or worse", int(m_PerfRows.size()), heavy);
	}
	ImGui::Spacing();
	const float verdictWidth = ImGui::CalcTextSize("very heavy").x + 10.f;
	for (size_t i = 0; i < m_PerfRows.size() && i < 300; ++i)
	{
		const ScriptPerf::FileResult &row = m_PerfRows[i];
		ImGui::PushID(int(i));
		Chip(row.verdict.c_str(), VerdictColor(row.score), verdictWidth);
		ImGui::SameLine(0, 8);
		const std::string label = row.name + "##r";
		if (ImGui::Selectable(label.c_str(), false, 0, ImVec2(ImGui::GetFontSize() * 13.f, 0)))
		{
			const int line = row.functionLine >= 0 ? row.functionLine : row.topLine;
			Open(row.path, line);
			m_PerfMode = 0;
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::BeginTooltip();
			ImGui::Text("Score %.0f, %d findings", row.score, row.findings);
			if (!row.topFunction.empty())
				ImGui::Text("The costliest function: %s (line %d)", row.topFunction.c_str(), row.functionLine + 1);
			ImGui::TextColored(Col(kDim), "Click to open it");
			ImGui::EndTooltip();
		}
		ImGui::SameLine();
		ImGui::TextColored(Col(kDim), "%6.0f", row.score);
		if (!row.top.empty())
		{
			ImGui::SameLine(0, 10);
			ImGui::TextColored(Col(kDim), "%s", row.top.c_str());
		}
		ImGui::PopID();
	}
}

// ================================================================ the model

void ScriptIde::AskAi(Document &doc, int index, const std::string &question)
{
	UpdatePerf(doc, true);
	if (index < 0 || index >= int(doc.perf.functions.size()))
		return;
	const ScriptPerf::Function &f = doc.perf.functions[index];
	std::vector<std::string> lines;
	lines.reserve(doc.editor.LineCount());
	for (int i = 0; i < doc.editor.LineCount(); ++i)
		lines.push_back(doc.editor.Line(i));

	std::string user = "Script: " + doc.title + "\n";
	user += "Function: " + f.name + " (lines " + std::to_string(f.line + 1) + "-" + std::to_string(f.endLine + 1) + ")\n";
	user += std::string("It runs: ") + ScriptPerf::FrequencyName(f.frequency);
	if (!f.reason.empty())
		user += " (" + f.reason + ")";
	user += "\n";

	// what the analyzer found in it
	std::string found;
	int count = 0;
	for (const ScriptPerf::Finding &x : doc.perf.findings)
		if (x.line >= f.line && x.line <= f.endLine && count < 12)
		{
			found += "- line " + std::to_string(x.line + 1) + ": " + x.title;
			if (!x.why.empty())
				found += ". " + x.why;
			found += "\n";
			++count;
		}
	if (!found.empty())
		user += "\nA static analyzer suspects:\n" + found;

	// the engine functions it calls, with their real signatures, and the functions of this file it calls
	std::set<std::string> seen;
	std::string api, local;
	const int last = std::min(f.endLine, int(lines.size()) - 1);
	for (int l = f.line; l <= last; ++l)
	{
		const std::string &s = lines[l];
		const size_t comment = s.find("--");
		const size_t end = comment == std::string::npos ? s.size() : comment;
		for (size_t i = 0; i < end;)
		{
			if (!IsWordChar(s[i]) || std::isdigit((unsigned char)s[i]))
			{
				++i;
				continue;
			}
			size_t j = i;
			while (j < end && IsWordChar(s[j]))
				++j;
			const std::string word = s.substr(i, j - i);
			const char sep = i > 0 ? s[i - 1] : ' ';
			std::string owner;
			if ((sep == '.' || sep == ':') && i > 1)
			{
				size_t k = i - 1;
				while (k > 0 && IsWordChar(s[k - 1]))
					--k;
				owner = s.substr(k, i - 1 - k);
			}
			size_t n = j;
			while (n < end && s[n] == ' ')
				++n;
			const bool call = n < end && (s[n] == '(' || s[n] == '"' || s[n] == '{');
			i = j;
			if (!call || !seen.insert(std::string(1, sep) + owner + word).second)
				continue;
			if (m_Api && api.size() < 6000)
			{
				if (sep == ':')
				{
					auto it = m_Api->methods.find(word);
					if (it != m_Api->methods.end())
						for (size_t m = 0; m < it->second.size() && m < 2; ++m)
							api += "- " + it->second[m].first->name + ":" + ScriptApi::Signature(*it->second[m].second) + "\n";
				}
				else if (sep == '.' && !owner.empty())
				{
					auto ns = m_Api->namespaces.find(owner);
					if (ns != m_Api->namespaces.end() && ns->second)
						for (const ScriptApi::Function &fn : ns->second->functions)
							if (fn.name == word)
							{
								api += "- " + owner + "." + ScriptApi::Signature(fn) + "\n";
								break;
							}
				}
				else
				{
					auto g = m_Api->globals.find(word);
					if (g != m_Api->globals.end() && !g->second.empty())
						api += "- " + ScriptApi::Signature(*g->second.front()) + "\n";
				}
			}
			if (sep != ':' && local.size() < 3000)
				for (int g = 0; g < int(doc.perf.functions.size()); ++g)
				{
					const ScriptPerf::Function &other = doc.perf.functions[g];
					if (g != index && ShortName(other.name) == word && other.line < int(lines.size()))
					{
						local += "- line " + std::to_string(other.line + 1) + ": " + Trim(lines[other.line]) + "  (runs " +
								 ScriptPerf::FrequencyName(other.frequency) + ")\n";
						break;
					}
				}
		}
	}
	if (!api.empty())
		user += "\nEngine functions it calls (the real API of this engine):\n" + api;
	if (!local.empty())
		user += "\nFunctions of this script it calls:\n" + local;
	user += "\nThe function (line numbers on the left are not part of the code):\n```lua\n" + ScriptPerf::FunctionSource(lines, f, 220) + "```\n";
	if (!question.empty())
		user += "\nThe modder asks: " + question + "\n";

	m_AiDoc = doc.id;
	m_AiFunction = f.name;
	m_Ai.Ask(m_AiModel, SystemPrompt(m_AiLanguage), user);
}

bool ScriptIde::ReplaceFunction(Document &doc, const std::string &name, const std::string &code)
{
	UpdatePerf(doc, true);
	for (const ScriptPerf::Function &f : doc.perf.functions)
		if (f.name == name)
		{
			const int last = std::min(f.endLine, doc.editor.LineCount() - 1);
			doc.editor.Select(CodeEditor::Coord{f.line, 0}, CodeEditor::Coord{last, int(doc.editor.Line(last).size())});
			doc.editor.Insert(code);
			doc.editor.GoToLine(f.line);
			doc.editor.Focus();
			return true;
		}
	return false;
}

void ScriptIde::DrawAi(Document *doc)
{
	using AiAssist::Client;
	if (!m_AiProbed)
	{
		m_AiProbed = true;
		m_Ai.Probe();
	}
	ImGui::PushFont(ModernUI::BoldFont());
	ImGui::TextUnformatted("AI assistant");
	ImGui::PopFont();
	ImGui::SameLine();
	ImGui::TextColored(Col(kDim), "(local, Ollama)");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("A free language model that runs on this computer: the code is not sent anywhere.\n"
						  "It gets only the function, what the analyzer found and the signatures of the engine functions it calls.");

	const Client::EState state = m_Ai.State();
	if (state == Client::kUnknown || (state == Client::kProbing))
	{
		ImGui::TextColored(Col(kDim), "Looking for Ollama...");
		return;
	}
	if (state == Client::kNoServer)
	{
		ImGui::PushTextWrapPos(0.f);
		ImGui::TextColored(Col(IM_COL32(230, 190, 70, 255)), "Ollama is not running.");
		ImGui::TextColored(Col(kDim), "Ollama is a free program that runs language models on this computer. Install it, start it "
									  "(it lives in the tray), then download a model here with one click.");
		ImGui::PopTextWrapPos();
		if (ImGui::Button("Get Ollama"))
			ShellExecuteW(nullptr, L"open", L"https://ollama.com/download", nullptr, nullptr, SW_SHOWNORMAL);
		ImGui::SameLine();
		if (ImGui::Button("Check again"))
			m_Ai.Probe();
		return;
	}

	// the model
	const std::vector<std::string> models = m_Ai.Models();
	const bool installed = m_Ai.HasModel(m_AiModel);
	ImGui::SetNextItemWidth(std::max(120.f, ImGui::GetContentRegionAvail().x * 0.5f));
	if (ImGui::BeginCombo("##model", m_AiModel.c_str()))
	{
		for (const std::string &m : models)
			if (ImGui::Selectable(m.c_str(), m == m_AiModel))
			{
				m_AiModel = m;
				SaveSettings();
			}
		bool header = false;
		for (const ModelInfo &info : kModels)
		{
			if (m_Ai.HasModel(info.name))
				continue;
			if (!header)
			{
				ImGui::Separator();
				ImGui::TextColored(Col(kDim), "Not downloaded yet:");
				header = true;
			}
			const std::string label = std::string(info.name) + "  " + info.size;
			if (ImGui::Selectable(label.c_str(), m_AiModel == info.name))
			{
				m_AiModel = info.name;
				SaveSettings();
			}
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s", info.note);
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImGui::CalcTextSize("Ukrainian").x + ImGui::GetFrameHeight() + 12.f);
	if (ImGui::BeginCombo("##lang", m_AiLanguage.c_str()))
	{
		for (const char *l : kLanguages)
			if (ImGui::Selectable(l, m_AiLanguage == l))
			{
				m_AiLanguage = l;
				SaveSettings();
			}
		ImGui::EndCombo();
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("The language of the answers");
	ImGui::SameLine();
	if (SmallIconButton("refresh", "Refresh", "Look for the models again", !m_Ai.Busy()))
		m_Ai.Probe();

	if (m_Ai.Busy() && m_Ai.Job() == Client::kPull)
	{
		float fraction = 0.f;
		const std::string status = m_Ai.Progress(fraction);
		ImGui::ProgressBar(fraction, ImVec2(-1, 0), status.c_str());
		if (ImGui::Button("Stop the download"))
			m_Ai.Cancel();
		return;
	}
	if (!installed)
	{
		const ModelInfo *info = nullptr;
		for (const ModelInfo &m : kModels)
			if (m_AiModel == m.name)
				info = &m;
		ImGui::PushTextWrapPos(0.f);
		ImGui::TextColored(Col(kDim), "The model %s is not downloaded%s%s%s", m_AiModel.c_str(), info ? " (" : "", info ? info->size : "",
			info ? ")." : ".");
		if (info)
			ImGui::TextColored(Col(kDim), "%s", info->note);
		ImGui::PopTextWrapPos();
		const std::string label = "Download " + m_AiModel;
		if (ImGui::Button(label.c_str()))
			m_Ai.Pull(m_AiModel);
		const std::string error = m_Ai.Error();
		if (!error.empty())
			ImGui::TextColored(Col(IM_COL32(240, 90, 90, 255)), "%s", error.c_str());
		return;
	}

	// a question about the selected function
	const bool busy = m_Ai.Busy();
	ImGui::Spacing();
	if (doc && !doc->perf.functions.empty())
	{
		int target = m_PerfSelected;
		if (target < 0 || target >= int(doc->perf.functions.size()))
		{
			// the function under the cursor
			const int line = doc->editor.Cursor().line;
			for (int i = 0; i < int(doc->perf.functions.size()); ++i)
			{
				const ScriptPerf::Function &f = doc->perf.functions[i];
				if (line >= f.line && line <= f.endLine && (target < 0 || f.line >= doc->perf.functions[target].line))
					target = i;
			}
		}
		const std::string about = target >= 0 ? doc->perf.functions[target].name : std::string("put the cursor into a function");
		ImGui::TextColored(Col(kDim), "About: %s", about.c_str());
		ImGui::SetNextItemWidth(std::max(80.f, ImGui::GetContentRegionAvail().x - 80.f));
		const bool enter = ImGui::InputTextWithHint("##q", "A question (optional): why is it slow? can I cache it?", m_AiQuestion,
			sizeof(m_AiQuestion), ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::SameLine();
		if (busy)
		{
			if (ImGui::Button("Stop", ImVec2(-1, 0)))
				m_Ai.Cancel();
		}
		else if ((ImGui::Button("Ask", ImVec2(-1, 0)) || enter) && target >= 0)
			AskAi(*doc, target, m_AiQuestion);
	}
	else
		ImGui::TextColored(Col(kDim), "Open a script and press the wand next to a function");

	// the answer
	const std::string error = m_Ai.Error();
	if (!error.empty())
		ImGui::TextColored(Col(IM_COL32(240, 90, 90, 255)), "%s", error.c_str());
	const std::string text = m_Ai.Text();
	if (text.empty())
	{
		if (busy)
			ImGui::TextColored(Col(kDim), "Thinking... (the first answer takes longer: the model is loaded)");
		return;
	}
	Document *target = nullptr;
	for (auto &d : m_Docs)
		if (d->id == m_AiDoc)
			target = d.get();
	const std::string code = StripNumbers(AiAssist::FirstCodeBlock(text));
	if (!code.empty())
	{
		if (ImGui::Button("Copy the code"))
			ImGui::SetClipboardText(code.c_str());
		ImGui::SameLine();
		// a function longer than what the model was shown can't be replaced whole
		bool whole = false;
		if (target)
			for (const ScriptPerf::Function &f : target->perf.functions)
				if (f.name == m_AiFunction)
					whole = f.endLine - f.line < 220;
		const bool can = !busy && target && whole;
		if (!can)
			ImGui::BeginDisabled();
		const std::string label = "Replace " + ShortName(m_AiFunction);
		if (ImGui::Button(label.c_str()) && target)
		{
			int index = -1;
			for (size_t i = 0; i < m_Docs.size(); ++i)
				if (m_Docs[i].get() == target)
					index = int(i);
			Activate(index);
			ReplaceFunction(*target, m_AiFunction, code);
		}
		if (!can)
			ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Puts the code of the answer in place of %s: Ctrl+Z brings the old one back.\nRead it first: the model can be wrong.",
				m_AiFunction.c_str());
	}

	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.06f, 0.065f, 0.08f, 1.f));
	ImGui::BeginChild("##answer", ImVec2(0, 0), true);
	static unsigned shownVersion = 0;
	const bool grew = shownVersion != m_Ai.Version();
	shownVersion = m_Ai.Version();
	ImGui::PushTextWrapPos(0.f);
	size_t at = 0;
	int block = 0;
	while (at < text.size())
	{
		const size_t open = text.find("```", at);
		std::string prose = text.substr(at, open == std::string::npos ? std::string::npos : open - at);
		// the prose: **bold** marks away, headings bold
		size_t p;
		while ((p = prose.find("**")) != std::string::npos)
			prose.erase(p, 2);
		size_t lineStart = 0;
		while (lineStart < prose.size())
		{
			size_t nl = prose.find('\n', lineStart);
			if (nl == std::string::npos)
				nl = prose.size();
			std::string line = prose.substr(lineStart, nl - lineStart);
			lineStart = nl + 1;
			if (Trim(line).empty())
			{
				ImGui::Dummy(ImVec2(1, 3));
				continue;
			}
			if (line.compare(0, 1, "#") == 0)
			{
				line.erase(0, line.find_first_not_of("# "));
				ImGui::PushFont(ModernUI::BoldFont());
				ImGui::TextUnformatted(line.c_str());
				ImGui::PopFont();
			}
			else
				ImGui::TextUnformatted(line.c_str());
		}
		if (open == std::string::npos)
			break;
		const size_t start = text.find('\n', open);
		if (start == std::string::npos)
			break;
		size_t close = text.find("```", start + 1);
		const std::string body = text.substr(start + 1, close == std::string::npos ? std::string::npos : close - start - 1);
		int count = 1;
		for (const char c : body)
			count += c == '\n';
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.11f, 0.115f, 0.135f, 1.f));
		ImGui::PushFont(ModernUI::MonoFont());
		const std::string id = "##code" + std::to_string(block++);
		const float h = std::min(count, 40) * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y * 2 + 14.f;
		ImGui::BeginChild(id.c_str(), ImVec2(0, h), false, ImGuiWindowFlags_HorizontalScrollbar);
		ImGui::PushTextWrapPos(-1.f);
		ImGui::TextUnformatted(body.c_str());
		ImGui::PopTextWrapPos();
		ImGui::EndChild();
		ImGui::PopFont();
		ImGui::PopStyleColor();
		if (close == std::string::npos)
			break;
		at = close + 3;
		const size_t eol = text.find('\n', at);
		at = eol == std::string::npos ? text.size() : eol + 1;
	}
	ImGui::PopTextWrapPos();
	if (busy && grew && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 40.f)
		ImGui::SetScrollHereY(1.f);
	ImGui::EndChild();
	ImGui::PopStyleColor();
}
