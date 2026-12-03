#pragma once
// The Lua API of an engine: what its C++ code exports to the scripts through luabind.
// It is read straight from the sources of the engine on GitHub, so every engine has its exact API.
// Plain STL: the parser is tested outside of the SDK.
#include <string>
#include <vector>
#include <map>

namespace ScriptApi
{
struct Param
{
	std::string name;
	std::string type; // in the words of Lua: number, string, game_object...
	std::string cpp;  // as it is in the engine
};

struct Function
{
	std::string name;
	std::vector<Param> params;
	std::string returns, returnsCpp;
	bool known = true; // false: the parameters could not be found in the sources
	bool constructor = false;
	bool isStatic = false;
	std::string file;
	int line = 0;
	std::string note; // a comment next to the export
};

struct Property
{
	std::string name, type, cpp;
	bool readonly = false;
	std::string file;
	int line = 0;
};

struct Constant
{
	std::string group, name, value;
};

struct Class
{
	std::string name, cpp;
	std::vector<std::string> bases; // Lua names
	std::vector<Function> constructors, methods;
	std::vector<Property> properties;
	std::vector<Constant> constants;
	std::string file;
	int line = 0;
};

struct Namespace
{
	std::string name; // empty: the global functions
	std::vector<Function> functions;
};

struct Api
{
	std::string engine, repo, ref, fetched;
	int files = 0;
	std::vector<Class> classes;
	std::vector<Namespace> namespaces;

	const Class *FindClass(const std::string &name) const;
	const Namespace *FindNamespace(const std::string &name) const;
	bool Empty() const { return classes.empty() && namespaces.empty(); }
	size_t CountFunctions() const;
};

struct SourceFile
{
	std::string path; // inside the repository
	std::string text;
};

// Lowercase names of the headers declaring the classes the exports bind (&CActor::f -> actor.h, cactor.h):
// the second round of the download
std::vector<std::string> WantedHeaders(const std::vector<SourceFile> &files);

// Reads the exports of the sources
void Parse(const std::vector<SourceFile> &files, Api &out);

bool Save(const Api &api, const std::wstring &path);
bool Load(Api &api, const std::wstring &path);

// "name(a: number, b: string) -> game_object"
std::string Signature(const Function &f, bool withReturn = true);
// A call to paste into the code: "level.object_by_id(id)"
std::string CallSnippet(const Function &f, const std::string &owner, bool method);

// ---- engines
struct Engine
{
	const char *id;
	const char *title;    // X-Ray Engine 1.6
	const char *subtitle; // Call of Pripyat
	const char *repo;     // owner/name on GitHub
	const char *ref;      // branch or commit
	std::vector<const char *> folders; // of the sources with exports, read with their subfolders
};
const std::vector<Engine> &Engines();
const Engine *FindEngine(const std::string &id);
} // namespace ScriptApi
