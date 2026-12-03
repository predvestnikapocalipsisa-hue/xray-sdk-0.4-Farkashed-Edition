#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "LtxLint.h"
#include "ScriptLint.h"
#include "ScriptProject.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <set>

namespace LtxLint
{
using Ltx::Lower;

std::string Kind::Title() const
{
	std::string cls;
	for (const std::string &c : cpp)
		if (!c.empty())
			cls += (cls.empty() ? "" : " / ") + c;
	if (hud)
		return "a hud section";
	if (fixed)
		return "a section the engine reads by its name";
	if (cls.empty())
		return clsid;
	return cls + " (" + clsid + ")";
}

const ConfigApi::Key *Kind::FindKey(const std::string &name) const
{
	if (!keys)
		return nullptr;
	for (const ConfigApi::Key &k : *keys)
		if (k.name == name)
			return &k;
	return nullptr;
}

// ================================================================ the world

void World::Bind(const Ltx::Document *document)
{
	doc = document;
	m_DocSections.clear();
	m_DocParents.clear();
	if (!doc)
		return;
	for (const Ltx::Section &s : doc->sections)
	{
		m_DocSections.emplace(Lower(s.name), &s);
		for (const std::string &p : s.parents)
			m_DocParents.insert(Lower(p));
	}
}

const Ltx::Section *World::Find(const std::string &name, std::string *file, int *line) const
{
	const std::string low = Lower(name);
	auto own = m_DocSections.find(low);
	if (own != m_DocSections.end())
	{
		if (file)
			file->clear();
		if (line)
			*line = own->second->line;
		return own->second;
	}
	if (project)
	{
		auto it = project->sections.find(low);
		if (it != project->sections.end())
			for (const auto &at : it->second)
			{
				const Ltx::File &f = project->files[at.first];
				if (!docPath.empty() && _wcsicmp(f.path.c_str(), docPath.c_str()) == 0)
					continue; // the old text of the document
				if (file)
					*file = f.relative;
				if (line)
					*line = f.sections[at.second].line;
				return &f.sections[at.second];
			}
	}
	return nullptr;
}

const Ltx::Entry *World::Value(const Ltx::Section &s, const std::string &key, const Ltx::Section **from) const { return Value(s, key, from, 0); }

const Ltx::Entry *World::Value(const Ltx::Section &s, const std::string &key, const Ltx::Section **from, int depth) const
{
	if (const Ltx::Entry *e = s.Find(key))
	{
		if (from)
			*from = &s;
		return e;
	}
	if (depth > 24)
		return nullptr;
	// the later parents win
	for (size_t i = s.parents.size(); i-- > 0;)
		if (const Ltx::Section *p = Find(s.parents[i]))
			if (const Ltx::Entry *e = Value(*p, key, from, depth + 1))
				return e;
	return nullptr;
}

void World::AllKeys(const Ltx::Section &s, std::map<std::string, const Ltx::Section *> &out) const { AllKeys(s, out, 0); }

void World::AllKeys(const Ltx::Section &s, std::map<std::string, const Ltx::Section *> &out, int depth) const
{
	for (const Ltx::Entry &e : s.entries)
		if (!e.modifier)
			out.emplace(e.key, &s);
	if (depth > 24)
		return;
	for (size_t i = s.parents.size(); i-- > 0;)
		if (const Ltx::Section *p = Find(s.parents[i]))
			AllKeys(*p, out, depth + 1);
}

bool World::HasChildren(const std::string &name) const
{
	const std::string low = Lower(name);
	if (m_DocParents.count(low))
		return true;
	return project && project->children.count(low) != 0;
}

bool World::Known(const std::string &key) const
{
	if (api && (api->ReadsOf(key) || api->Mentioned(key)))
		return true;
	return project && project->scriptKeys.count(key) != 0;
}

std::vector<std::string> World::ClassIds() const
{
	std::vector<std::string> out;
	if (api && api->Source())
		for (const ConfigApi::ClassId &c : api->Source()->clsids)
			out.push_back(c.id);
	if (project)
		for (const Ltx::ScriptClass &c : project->scriptClasses)
			out.push_back(c.clsid);
	std::sort(out.begin(), out.end());
	out.erase(std::unique(out.begin(), out.end()), out.end());
	return out;
}

Kind World::KindOf(const Ltx::Section &s) const
{
	Kind kind;
	const Ltx::Section *from = nullptr;
	if (const Ltx::Entry *e = Value(s, "class", &from))
	{
		kind.clsid = e->value;
		kind.clsidFrom = from ? from->name : std::string();
	}
	if (!api || !api->Source())
		return kind;
	if (!kind.clsid.empty())
	{
		if ((kind.engine = api->FindClsid(kind.clsid)) != nullptr)
		{
			kind.cpp = {kind.engine->client, kind.engine->server};
			kind.keys = &api->KeysOf(kind.clsid);
			return kind;
		}
		if (project && (kind.script = project->FindScriptClass(kind.clsid)) != nullptr)
		{
			// the classes of the scripts are made of the classes of the engine
			const auto cppOf = [&](std::string name) -> std::string {
				for (int i = 0; i < 12 && !name.empty(); ++i)
				{
					const size_t dot = name.find_last_of('.');
					const std::string bare = dot == std::string::npos ? name : name.substr(dot + 1);
					const std::string cpp = api->CppOf(bare);
					if (!cpp.empty())
						return cpp;
					if (api->FindClass(bare))
						return bare;
					auto base = project->luaBases.find(bare);
					if (base == project->luaBases.end())
						break;
					name = base->second;
				}
				return std::string();
			};
			kind.cpp = {cppOf(kind.script->client), cppOf(kind.script->server)};
			auto cached = m_ScriptKeys.find(kind.clsid);
			if (cached == m_ScriptKeys.end())
				cached = m_ScriptKeys.emplace(kind.clsid, api->KeysOfClasses(kind.cpp, false)).first;
			kind.keys = &cached->second;
		}
		return kind;
	}
	const std::string low = Lower(s.name);
	if (low.size() > 4 && low.compare(low.size() - 4, 4, "_hud") == 0)
	{
		kind.hud = true;
		kind.keys = &api->HudKeys();
	}
	else if (const std::vector<ConfigApi::Key> *fixed = api->FixedSection(s.name))
	{
		kind.fixed = true;
		kind.keys = fixed;
	}
	return kind;
}

bool NamesSections(const std::string &key)
{
	const auto ends = [&](const char *suffix) {
		const size_t n = strlen(suffix);
		return key.size() > n && key.compare(key.size() - n, n, suffix) == 0;
	};
	return ends("_sect") || ends("_section") || ends("_sections") || key == "ammo_class" || key == "grenade_class" || key == "hud" ||
		   key == "immunities_sect" || key == "condition_sect";
}

// ================================================================ the checks

std::vector<Issue> Check(const std::vector<std::string> &lines, const World &world)
{
	std::vector<Issue> issues;
	if (!world.Doc())
		return issues;
	const Ltx::Document &doc = *world.Doc();
	for (const Ltx::Problem &p : doc.problems)
		issues.push_back(Issue{p.line, p.col, p.length, p.message, true});

	// #include
	for (const Ltx::Include &inc : doc.includes)
	{
		if (world.docFolder.empty())
			break;
		std::wstring path = world.docFolder + L"\\" + ScriptProject::Widen(inc.path);
		for (wchar_t &c : path)
			if (c == L'/')
				c = L'\\';
		bool found;
		if (path.find(L'*') != std::wstring::npos)
		{
			WIN32_FIND_DATAW fd;
			HANDLE h = FindFirstFileW(path.c_str(), &fd);
			found = h != INVALID_HANDLE_VALUE;
			if (found)
				FindClose(h);
			if (!found) // a mask that finds nothing is no mistake
				continue;
		}
		else
			found = ScriptProject::Exists(path);
		if (!found)
			issues.push_back(Issue{inc.line, inc.col, int(inc.path.size()), "The file is not found: " + inc.path, true});
	}

	std::map<std::string, int> declared;
	std::vector<std::string> clsids;
	bool clsidsBuilt = false;
	for (const Ltx::Section &s : doc.sections)
	{
		const std::string low = Lower(s.name);
		// twice in the file
		auto first = declared.find(low);
		if (first != declared.end() && !s.modifier)
			issues.push_back(Issue{s.line, s.nameCol, int(s.name.size()),
				"[" + s.name + "] is declared already on the line " + std::to_string(first->second + 1) + ": the engine stops on it", true});
		else
			declared.emplace(low, s.line);
		// the parents
		for (size_t i = 0; i < s.parents.size(); ++i)
		{
			const std::string &p = s.parents[i];
			if (Lower(p) == low)
				issues.push_back(Issue{s.line, s.parentCols[i], int(p.size()), "A section can't inherit itself", true});
			else if (world.project && !world.Exists(p))
			{
				std::string message = "Unknown section '" + p + "'";
				const std::string close = ScriptLint::Closest(p, world.project->sectionNames);
				if (!close.empty())
					message += ", did you mean '" + close + "'?";
				else
					message += ": the engine stops on it";
				issues.push_back(Issue{s.line, s.parentCols[i], int(p.size()), message, true});
			}
		}
		// the parameters set twice
		std::map<std::string, int> keys;
		for (const Ltx::Entry &e : s.entries)
		{
			if (e.modifier)
				continue;
			auto k = keys.find(e.key);
			if (k != keys.end())
				issues.push_back(Issue{e.line, e.keyCol, int(e.key.size()),
					"'" + e.key + "' is set already on the line " + std::to_string(k->second + 1) + ": the last value wins", false});
			keys[e.key] = e.line;
		}
		if (!world.api || !world.api->Source())
			continue;

		const Kind kind = world.KindOf(s);
		// class = ...
		if (const Ltx::Entry *cls = s.Find("class"))
		{
			if (!kind.engine && !kind.script && !cls->value.empty() && cls->valueCol >= 0)
			{
				if (!clsidsBuilt)
					clsids = world.ClassIds(), clsidsBuilt = true;
				std::string message = "Unknown class '" + cls->value + "'";
				const std::string close = ScriptLint::Closest(cls->value, clsids);
				message += close.empty() ? ": no object can be made of this section" : ", did you mean '" + close + "'?";
				issues.push_back(Issue{cls->line, cls->valueCol, int(cls->value.size()), message, false});
			}
		}
		if (!kind.keys)
			continue;
		std::vector<std::string> names;
		for (const ConfigApi::Key &k : *kind.keys)
			names.push_back(k.name);
		for (const Ltx::Entry &e : s.entries)
		{
			if (e.modifier)
				continue;
			const ConfigApi::Key *key = kind.FindKey(e.key);
			if (!key)
			{
				// a mistake in the name: nobody reads it and a real one is close
				if (world.Known(e.key) || kind.hud)
					continue;
				const std::string close = ScriptLint::Closest(e.key, names, true);
				// particle_bones3 and particle_bones1: a name the engine makes with a number
				const auto noDigits = [](std::string x) {
					x.erase(std::remove_if(x.begin(), x.end(), [](char c) { return std::isdigit((unsigned char)c) != 0; }), x.end());
					return x;
				};
				if (!close.empty() && noDigits(close) != noDigits(e.key))
					issues.push_back(Issue{e.line, e.keyCol, int(e.key.size()),
						"'" + e.key + "' is not read by " + kind.Title() + ", did you mean '" + close + "'?", false});
				continue;
			}
			// the value
			if (!key->type.empty() && e.valueCol >= 0)
			{
				const std::string wrong = ConfigApi::CheckValue(key->type, e.value);
				if (!wrong.empty())
					issues.push_back(Issue{e.line, e.valueCol, int(e.value.size()), "'" + e.key + "': " + wrong, false});
			}
		}
		// what the engine needs and the section does not have
		if (!kind.hud && !kind.fixed && kind.engine && !s.modifier && !world.HasChildren(s.name))
		{
			std::map<std::string, const Ltx::Section *> all;
			world.AllKeys(s, all);
			std::string missing;
			int count = 0;
			for (const ConfigApi::Key &k : *kind.keys)
				if (k.required && !all.count(k.name) && k.name != "class")
				{
					if (count < 6)
						missing += (missing.empty() ? "" : ", ") + k.name;
					++count;
				}
			if (count)
			{
				if (count > 6)
					missing += " and " + std::to_string(count - 6) + " more";
				issues.push_back(Issue{s.line, s.nameCol, int(s.name.size()),
					"Missing for " + kind.Title() + ": " + missing + ". The engine reads " + (count == 1 ? "it" : "them") + " without a check", false});
			}
		}
	}
	// the values naming sections
	if (world.project)
		for (const Ltx::Section &s : doc.sections)
			for (const Ltx::Entry &e : s.entries)
			{
				// only what the engine reads itself: the scripts make sections of their own (item_2, item_3)
				if (e.valueCol < 0 || e.value.empty() || !NamesSections(e.key) || !world.api || !world.api->ReadsOf(e.key))
					continue;
				size_t start = 0;
				for (size_t i = 0; i <= e.value.size(); ++i)
					if (i == e.value.size() || e.value[i] == ',')
					{
						size_t a = start, b = i;
						while (a < b && std::isspace((unsigned char)e.value[a]))
							++a;
						while (b > a && std::isspace((unsigned char)e.value[b - 1]))
							--b;
						const std::string name = e.value.substr(a, b - a);
						bool plain = !name.empty() && !std::isdigit((unsigned char)name[0]);
						for (char c : name)
							plain &= std::isalnum((unsigned char)c) || c == '_' || c == '.' || c == '-';
						if (plain && !world.Exists(name))
						{
							std::string message = "Unknown section '" + name + "'";
							const std::string close = ScriptLint::Closest(name, world.project->sectionNames);
							if (!close.empty())
								message += ", did you mean '" + close + "'?";
							issues.push_back(Issue{e.line, e.valueCol + int(a), int(name.size()), message, false});
						}
						start = i + 1;
					}
			}
	(void)lines;
	std::sort(issues.begin(), issues.end(), [](const Issue &a, const Issue &b) { return a.line < b.line || (a.line == b.line && a.col < b.col); });
	return issues;
}
} // namespace LtxLint
