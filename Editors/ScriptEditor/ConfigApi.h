#pragma once
// What the engine reads from the configs (.ltx): the classes of the objects (class = WP_AK74) and the parameters
// every C++ class reads from its section (pSettings->r_float(section, "inv_weight")).
// It is read straight from the sources of the engine on GitHub, as the Lua API is. Plain STL: tested outside of the SDK.
#include "ScriptApi.h"
#include <string>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace ConfigApi
{
// One reading of a parameter in the code of the engine
struct Read
{
	std::string key;
	std::string type;	  // float, int, bool, string, vector3, vector2, color, clsid, token, exists
	std::string owner;	  // the C++ class of the function: CWeapon. Empty: a function of no class
	std::string function; // Load
	std::string section;  // a literal section: pSettings->r_float("actor_condition", ...). Empty: the section of the object
	std::string from;	  // the section as the code names it: section, imm_sect, hud_sect
	std::string def;	  // the default of READ_IF_EXISTS
	std::string target;	  // what it is read into: m_fWeight
	std::string file;
	int line = 0;
	bool optional = false; // read only when it exists
	bool required = false; // read by a Load without any condition: the engine stops without it
	bool hud = false;	   // read from the hud section of the object
};

struct Class
{
	std::string name;
	std::vector<std::string> bases;
	std::string file;
	int line = 0;
};

// A value of "class =": the C++ objects it makes
struct ClassId
{
	std::string id;		// WP_AK74, spaces cut
	std::string client; // CWeaponAK74
	std::string server; // CSE_ALifeItemWeaponMagazinedWGL
	std::string script; // wpn_ak74 (clsid.wpn_ak74 in the scripts)
	std::string file;
	int line = 0;
};

struct Api
{
	std::string engine, repo, ref, fetched;
	int files = 0;
	std::vector<Read> reads;
	std::vector<Class> classes;
	std::vector<ClassId> clsids;
	std::map<std::string, std::string> exports; // the Lua name of a class -> C++: cse_alife_smart_zone -> CSE_ALifeSmartZone
	std::vector<std::string> literals;			// every "name" of the code: parameters passed to helpers are among them
	bool Empty() const { return clsids.empty() && reads.empty(); }
};

void Parse(const std::vector<ScriptApi::SourceFile> &files, Api &out);
bool Save(const Api &api, const std::wstring &path);
bool Load(Api &api, const std::wstring &path);

// "float", "int"... as it is shown
const char *TypeLabel(const std::string &type);
// The value fits the type: empty when it does, else what is wrong
std::string CheckValue(const std::string &type, const std::string &value);

// A parameter as one class of objects sees it: every reading of it
struct Key
{
	std::string name;
	std::vector<const Read *> reads;
	bool required = false, optional = true;
	std::string type; // empty when the readings disagree
	std::string def;
	int depth = 0; // 0: read by the class itself, more: by a base further away
};

// The questions to the API: built once after loading
class Index
{
public:
	void Build(const Api *api);
	const Api *Source() const { return m_Api; }

	const ClassId *FindClsid(const std::string &id) const;
	const Class *FindClass(const std::string &name) const;
	// The class with its bases, the nearest first
	std::vector<std::string> Ancestors(const std::string &cls) const;
	// The parameters of the objects of a class id: what its client and server classes and their bases read
	const std::vector<Key> &KeysOf(const std::string &clsid, bool hud = false) const;
	// The same for C++ classes given by name (the classes of the scripts are found this way)
	std::vector<Key> KeysOfClasses(const std::vector<std::string> &classes, bool hud) const;
	// Every reading of a parameter anywhere in the engine
	const std::vector<const Read *> *ReadsOf(const std::string &key) const;
	// Parameters read from a literal section: [actor_condition]
	const std::vector<Key> *FixedSection(const std::string &section) const;
	bool HasFixedSection(const std::string &section) const { return m_Fixed.count(section) != 0; }
	const std::vector<std::string> &AllKeys() const { return m_AllKeys; }
	// What every hud section may have: the readings of every class from its hud section
	const std::vector<Key> &HudKeys() const;
	std::string CppOf(const std::string &luaName) const;
	// The name is a string somewhere in the code of the engine
	bool Mentioned(const std::string &name) const { return m_Literals.count(name) != 0; }

private:
	const Api *m_Api = nullptr;
	std::unordered_map<std::string, const ClassId *> m_Clsids;
	std::unordered_map<std::string, const Class *> m_Classes;
	std::unordered_map<std::string, std::vector<const Read *>> m_ByOwner; // class -> its readings of the object section
	std::unordered_map<std::string, std::vector<const Read *>> m_ByKey;
	std::unordered_map<std::string, std::vector<Key>> m_Fixed;
	std::vector<std::string> m_AllKeys;
	std::unordered_set<std::string> m_Literals;
	mutable std::unordered_map<std::string, std::vector<Key>> m_Cache;
};
} // namespace ConfigApi
