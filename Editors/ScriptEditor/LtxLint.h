#pragma once
// The checks of a config: the sections, their parents and classes, the parameters the engine reads
// and the values it expects. Plain STL: tested outside of the SDK.
#include "ConfigApi.h"
#include "LtxProject.h"
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

namespace LtxLint
{
struct Issue
{
	int line = 0, col = -1, length = 0;
	std::string message;
	bool error = false;
};

// What reads a section
struct Kind
{
	std::string clsid;			  // class = ..., maybe of a parent
	std::string clsidFrom;		  // the section that sets it
	const ConfigApi::ClassId *engine = nullptr;
	const Ltx::ScriptClass *script = nullptr;
	std::vector<std::string> cpp; // the C++ classes reading the section
	const std::vector<ConfigApi::Key> *keys = nullptr; // null: nothing is known
	bool hud = false, fixed = false;
	std::string Title() const; // "CWeaponAK74 (WP_AK74)"
	const ConfigApi::Key *FindKey(const std::string &name) const;
};

// Everything known: the API of the engine, the configs folder and the document being edited
class World
{
public:
	const ConfigApi::Index *api = nullptr;
	const Ltx::Index *project = nullptr;
	std::wstring docPath;	 // its file: its sections in the folder are old
	std::wstring docFolder;	 // for #include

	// The document being edited: its sections are found first
	void Bind(const Ltx::Document *document);
	const Ltx::Document *Doc() const { return doc; }

	// A section by name, the document first. file gets the file it is in (empty: the document)
	const Ltx::Section *Find(const std::string &name, std::string *file = nullptr, int *line = nullptr) const;
	bool Exists(const std::string &name) const { return Find(name) != nullptr; }
	// The parameter in the section or its parents; from: the section that sets it
	const Ltx::Entry *Value(const Ltx::Section &s, const std::string &key, const Ltx::Section **from = nullptr) const;
	// Every parameter with its parents: key -> the section that sets it
	void AllKeys(const Ltx::Section &s, std::map<std::string, const Ltx::Section *> &out) const;
	Kind KindOf(const Ltx::Section &s) const;
	bool HasChildren(const std::string &name) const;
	// Read by the engine or by a script
	bool Known(const std::string &key) const;
	std::vector<std::string> ClassIds() const; // of the engine and of the scripts

private:
	const Ltx::Document *doc = nullptr;
	std::unordered_map<std::string, const Ltx::Section *> m_DocSections;
	std::unordered_set<std::string> m_DocParents;
	const Ltx::Entry *Value(const Ltx::Section &s, const std::string &key, const Ltx::Section **from, int depth) const;
	void AllKeys(const Ltx::Section &s, std::map<std::string, const Ltx::Section *> &out, int depth) const;
	mutable std::map<std::string, std::vector<ConfigApi::Key>> m_ScriptKeys;
};

std::vector<Issue> Check(const std::vector<std::string> &lines, const World &world);

// A parameter whose value names other sections
bool NamesSections(const std::string &key);
} // namespace LtxLint
