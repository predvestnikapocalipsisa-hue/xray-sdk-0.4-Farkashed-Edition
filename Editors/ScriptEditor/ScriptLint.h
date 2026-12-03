#pragma once
// Checks the names a script calls: functions of other scripts (xr_logic.func), of the engine (level.func),
// methods (npc:method) and globals. A name that is not found becomes a warning, with the closest real name.
#include <string>
#include <vector>
#include <set>

namespace ScriptLint
{
struct Issue
{
	int line = 0, col = 0, length = 0; // bytes in the line
	std::string message;
};

// What is known outside of the checked text
class Context
{
public:
	virtual ~Context() {}

	enum EField
	{
		kOk,		   // owner.name exists
		kMissing,	   // the owner is known, the name is not in it
		kUnknownOwner, // nothing is called so
		kSkip		   // can't be known (a table of the game, an object)
	};
	// owner.name(...): where names the owner for the message ("xr_logic.script"), names are the candidates for "did you mean"
	virtual EField Field(const std::string &owner, const std::string &name, std::string &where, std::vector<std::string> &names) const = 0;
	// name(...) without an owner
	virtual bool Global(const std::string &name) const = 0;
	virtual void Globals(std::vector<std::string> &names) const = 0;
	// obj:name(...)
	virtual bool Method(const std::string &name) const = 0;
	virtual void Methods(std::vector<std::string> &names) const = 0;
	virtual void Owners(std::vector<std::string> &names) const = 0;

	bool checkGlobals = true;		  // the globals of the game are all known (_g.script is in the folder)
	bool reportUnknownGlobals = true; // an unknown global without a close name is reported too
	bool checkMethods = true;
	bool checkFields = true;
};

std::vector<Issue> Check(const std::vector<std::string> &lines, const Context &context);

// The closest name, empty when none is close enough
// strict: one mistake for names up to 7 letters (methods: the API may miss some, a guess must be sure)
std::string Closest(const std::string &word, const std::vector<std::string> &names, bool strict = false);
} // namespace ScriptLint
