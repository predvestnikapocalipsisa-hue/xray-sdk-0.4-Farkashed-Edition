#include "ScriptPerf.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <sstream>

namespace ScriptPerf
{
const char *FrequencyName(EFrequency f)
{
	switch (f)
	{
	case kPerObject:
		return "every update of every object";
	case kFrame:
		return "every frame";
	case kFrequent:
		return "on a frequent event";
	case kEvent:
		return "on an event";
	default:
		return "when called";
	}
}

const char *FrequencyShort(EFrequency f)
{
	switch (f)
	{
	case kPerObject:
		return "per object";
	case kFrame:
		return "every frame";
	case kFrequent:
		return "frequent";
	case kEvent:
		return "event";
	default:
		return "on call";
	}
}

const char *Verdict(float score)
{
	if (score < 15.f)
		return "light";
	if (score < 100.f)
		return "moderate";
	if (score < 400.f)
		return "heavy";
	return "very heavy";
}

namespace
{
// ================================================================ the words of the text

struct Token
{
	enum EType
	{
		kName,
		kNumber,
		kString,
		kSym
	} type = kSym;
	std::string text;
	int line = 0, col = 0;
};

bool NameStart(unsigned char c) { return std::isalpha(c) || c == '_' || c >= 128; }
bool NameChar(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 128; }

// [[ or [==[ at i: the level, -1 when it is not a long bracket
int LongOpen(const std::string &s, size_t i)
{
	if (i >= s.size() || s[i] != '[')
		return -1;
	size_t j = i + 1;
	int level = 0;
	while (j < s.size() && s[j] == '=')
		++level, ++j;
	return j < s.size() && s[j] == '[' ? level : -1;
}

std::vector<Token> Lex(const std::vector<std::string> &lines)
{
	std::vector<Token> out;
	// one text with the starts of the lines, so the long strings and comments may span lines
	std::string s;
	std::vector<size_t> starts;
	for (const std::string &l : lines)
	{
		starts.push_back(s.size());
		s += l;
		s += '\n';
	}
	int line = 0;
	const auto where = [&](size_t at, Token &t) {
		while (line + 1 < int(starts.size()) && starts[line + 1] <= at)
			++line;
		t.line = line;
		t.col = int(at - starts[line]);
	};
	const auto skipLong = [&](size_t &i, int level) {
		// i at the first [ of [==[
		const std::string close = "]" + std::string(level, '=') + "]";
		const size_t end = s.find(close, i + 2 + level);
		i = end == std::string::npos ? s.size() : end + close.size();
	};
	size_t i = 0;
	while (i < s.size())
	{
		const unsigned char c = s[i];
		if (std::isspace(c))
		{
			++i;
			continue;
		}
		if (c == '-' && i + 1 < s.size() && s[i + 1] == '-')
		{
			const int level = LongOpen(s, i + 2);
			if (level >= 0)
			{
				i += 2;
				skipLong(i, level);
			}
			else
				i = s.find('\n', i) == std::string::npos ? s.size() : s.find('\n', i);
			continue;
		}
		Token t;
		where(i, t);
		if (NameStart(c))
		{
			size_t j = i;
			while (j < s.size() && NameChar(s[j]))
				++j;
			t.type = Token::kName;
			t.text = s.substr(i, j - i);
			i = j;
		}
		else if (std::isdigit(c) || (c == '.' && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1])))
		{
			size_t j = i;
			while (j < s.size() && (std::isalnum((unsigned char)s[j]) || s[j] == '.' ||
									   ((s[j] == '-' || s[j] == '+') && (s[j - 1] == 'e' || s[j - 1] == 'E' || s[j - 1] == 'p' || s[j - 1] == 'P'))))
				++j;
			t.type = Token::kNumber;
			t.text = s.substr(i, j - i);
			i = j;
		}
		else if (c == '"' || c == '\'')
		{
			size_t j = i + 1;
			std::string value;
			while (j < s.size() && s[j] != c && s[j] != '\n')
			{
				if (s[j] == '\\' && j + 1 < s.size())
				{
					value += s[j + 1];
					j += 2;
					continue;
				}
				value += s[j++];
			}
			t.type = Token::kString;
			t.text = value;
			i = j + 1;
		}
		else if (c == '[' && LongOpen(s, i) >= 0)
		{
			const int level = LongOpen(s, i);
			const size_t from = i + 2 + level;
			skipLong(i, level);
			t.type = Token::kString;
			t.text = s.substr(from, std::min(i, s.size()) - from);
		}
		else
		{
			t.type = Token::kSym;
			static const char *longSyms[] = {"...", "..", "==", "~=", "<=", ">=", "::"};
			t.text = std::string(1, char(c));
			for (const char *ls : longSyms)
				if (s.compare(i, strlen(ls), ls) == 0)
				{
					t.text = ls;
					break;
				}
			i += t.text.size();
		}
		out.push_back(t);
	}
	return out;
}

bool IsKeyword(const std::string &w)
{
	static const std::set<std::string> words = {"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in",
		"local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"};
	return words.count(w) > 0;
}

std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

bool EndsWith(const std::string &s, const std::string &end) { return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0; }

bool Contains(const std::string &s, const char *part) { return s.find(part) != std::string::npos; }

// The last part of a name: "a.b:c" -> "c"
std::string LastPart(const std::string &s)
{
	const size_t at = s.find_last_of(".:");
	return at == std::string::npos ? s : s.substr(at + 1);
}

// ================================================================ what the events cost

EFrequency EventFrequency(const std::string &event)
{
	static const std::map<std::string, EFrequency> events = {
		{"actor_on_update", kFrame},
		{"on_key_hold", kFrame},
		{"on_before_key_hold", kFrame},
		{"actor_on_hud_animation_play", kFrequent},
		{"npc_on_update", kPerObject},
		{"monster_on_update", kPerObject},
		{"squad_on_update", kPerObject},
		{"smart_terrain_on_update", kPerObject},
		{"physic_object_on_update", kPerObject},
		{"npc_on_hear_callback", kFrequent},
		{"monster_on_hear_callback", kFrequent},
		{"npc_on_hit_callback", kFrequent},
		{"monster_on_hit_callback", kFrequent},
		{"npc_on_before_hit", kFrequent},
		{"monster_on_before_hit", kFrequent},
		{"actor_on_before_hit", kFrequent},
		{"actor_on_hit_callback", kFrequent},
		{"npc_on_eval_danger", kFrequent},
		{"on_enemy_eval", kFrequent},
		{"npc_shot_dispersion", kFrequent},
		{"actor_on_footstep", kFrequent},
		{"actor_on_weapon_fired", kFrequent},
		{"npc_on_weapon_fired", kFrequent},
		{"on_key_press", kFrequent},
		{"on_key_release", kFrequent},
		{"on_before_key_press", kFrequent},
		{"on_before_key_release", kFrequent},
		{"on_get_item_cost", kFrequent},
		{"actor_on_feeling_anomaly", kFrequent},
		{"server_entity_on_register", kFrequent},
		{"server_entity_on_unregister", kFrequent},
		{"actor_on_interaction", kFrequent},
		{"npc_on_choose_weapon", kFrequent},
		{"on_game_load", kOnce},
		{"actor_on_first_update", kOnce},
		{"load_state", kOnce},
		{"save_state", kOnce},
		{"on_before_save_input", kOnce},
		{"on_before_load_input", kOnce},
		{"on_localization_change", kOnce},
		{"on_option_change", kOnce},
		{"on_screen_resolution_changed", kOnce},
		{"on_level_changing", kOnce},
		{"on_before_level_changing", kOnce},
		{"actor_on_net_destroy", kOnce},
		{"on_pstor_save_all", kOnce},
		{"on_pstor_load_all", kOnce},
	};
	auto it = events.find(event);
	return it == events.end() ? kEvent : it->second;
}

const float kFreqMult[kFrequencyCount] = {0.3f, 1.f, 3.f, 10.f, 20.f};
const float kSevWeight[4] = {0.f, 1.f, 4.f, 12.f};

// ================================================================ the analysis

struct Loop
{
	float iterations = 20.f;
	bool fullScan = false;
};

struct Paren
{
	std::string callee; // empty: not a call; "{" / "[": a table or an index
	int arg = 0;
	std::vector<std::string> args; // a simple argument: a string or a name
	std::vector<bool> isString;
	int open = 0; // the token
};

class Analyzer
{
public:
	Analyzer(const std::vector<std::string> &lines, const std::string &module) : m_Lines(lines), m_Module(module) {}

	Report Run()
	{
		m_Tokens = Lex(m_Lines);
		Structure();
		Propagate();
		Rules();
		return Finish();
	}

private:
	const std::vector<std::string> &m_Lines;
	std::string m_Module;
	std::vector<Token> m_Tokens;
	std::vector<Function> m_Funcs;
	std::vector<int> m_TokFunc;			  // the function of every token
	std::vector<std::vector<Loop>> m_TokLoops; // the loops around every token, inside its function
	std::vector<Finding> m_Findings;
	std::vector<bool> m_TokDebug;  // inside if debug then ... end
	std::vector<bool> m_TokOnce;   // inside if not done then done = true ... end: runs once
	std::vector<bool> m_FuncDebug; // the function returns at once unless debugging
	std::vector<int> m_Hops;	   // calls from the function that is registered

	struct Registration
	{
		std::string name; // the name the function is given by
		EFrequency frequency;
		std::string reason;
	};
	std::vector<Registration> m_Registrations;
	std::vector<std::pair<int, std::string>> m_Calls; // function, callee chain (for the propagation)

	const Token *At(int i) const { return i >= 0 && i < int(m_Tokens.size()) ? &m_Tokens[i] : nullptr; }
	bool Is(int i, const char *text) const
	{
		const Token *t = At(i);
		return t && t->text == text && t->type != Token::kString;
	}

	// The name being called before the ( at p: "alife():object", "db.actor:position", "printf"
	std::string Chain(int p, int *first = nullptr) const
	{
		std::string chain;
		int j = p - 1;
		bool wantName = true;
		while (j >= 0)
		{
			const Token &t = m_Tokens[j];
			if (wantName)
			{
				if (t.type == Token::kName && !IsKeyword(t.text))
				{
					chain = t.text + chain;
					--j;
					wantName = false;
					continue;
				}
				if (t.type == Token::kSym && t.text == ")" && !chain.empty())
				{
					// a call before: alife():object
					int depth = 0, k = j;
					for (; k >= 0; --k)
					{
						if (Is(k, ")"))
							++depth;
						else if (Is(k, "(") && --depth == 0)
							break;
					}
					if (k < 0)
						break;
					chain = "()" + chain;
					j = k - 1;
					// the name of that call
					continue;
				}
				break;
			}
			if (t.type == Token::kSym && (t.text == "." || t.text == ":"))
			{
				chain = t.text + chain;
				--j;
				wantName = true;
				continue;
			}
			break;
		}
		if (first)
			*first = j + 1;
		if (!chain.empty() && (chain[0] == '.' || chain[0] == ':'))
			chain.erase(0, 1);
		return chain;
	}

	int NewFunction(const std::string &name, int line, int parent)
	{
		Function f;
		f.name = name;
		f.line = line;
		f.parent = parent;
		if (parent >= 0)
			f.frequency = kOnce;
		m_Funcs.push_back(f);
		m_FuncDebug.push_back(false);
		return int(m_Funcs.size()) - 1;
	}

	// A name that tells a debug switch: debug, dbg, verbose, DEV_DEBUG, logging
	static bool DebugName(const std::string &name)
	{
		const std::string low = Lower(name);
		return Contains(low, "debug") || Contains(low, "dbg") || Contains(low, "verbose") || Contains(low, "logging") || low == "log_enabled" ||
			   low == "trace" || low == "dev_mode";
	}

	// The condition of the if at i (up to its then) mentions a debug switch
	bool DebugCondition(int i, int *thenToken) const
	{
		bool debug = false;
		int k = i + 1;
		for (; k < int(m_Tokens.size()) && k < i + 40; ++k)
		{
			if (m_Tokens[k].type == Token::kName && m_Tokens[k].text == "then")
				break;
			if (m_Tokens[k].type == Token::kName && DebugName(m_Tokens[k].text))
				debug = true;
		}
		if (thenToken)
			*thenToken = k;
		return debug;
	}

	// if not X then ... X = true: the block runs once (X: a name or a field, self.first_update)
	bool OnceGuard(int i, int thenToken) const
	{
		if (!Is(i + 1, "not") || thenToken <= i + 2)
			return false;
		std::string guard;
		for (int k = i + 2; k < thenToken; ++k)
		{
			if (Is(k, "(") || Is(k, ")"))
				continue;
			if (!(m_Tokens[k].type == Token::kName || Is(k, ".") || Is(k, ":")) || (m_Tokens[k].type == Token::kName && IsKeyword(m_Tokens[k].text)))
				return false;
			guard += m_Tokens[k].text;
		}
		// the guard is set inside the block
		for (int k = thenToken + 1; k < int(m_Tokens.size()) && k < thenToken + 400; ++k)
		{
			if (m_Tokens[k].type == Token::kName && (m_Tokens[k].text == "end" || m_Tokens[k].text == "function"))
				break;
			if (Is(k, "=") && At(k + 1) && (m_Tokens[k + 1].text == "true" || m_Tokens[k + 1].type == Token::kNumber || m_Tokens[k + 1].type == Token::kString))
			{
				std::string target;
				int j = k - 1;
				while (j > thenToken && (m_Tokens[j].type == Token::kName || Is(j, ".") || Is(j, ":")))
					target = m_Tokens[j--].text + target;
				if (target == guard)
					return true;
			}
		}
		return false;
	}

	// The cost of a run of a function: how often it runs, less for what is only reached through calls
	float FuncMult(int f) const
	{
		if (f < 0)
			return kFreqMult[kOnce];
		return kFreqMult[m_Funcs[f].frequency] * std::pow(0.5f, float(std::min(m_Hops[f], 6)));
	}

	void Register(const std::string &name, EFrequency frequency, const std::string &reason)
	{
		if (!name.empty())
			m_Registrations.push_back(Registration{name, frequency, reason});
	}

	void Raise(int f, EFrequency frequency, const std::string &reason)
	{
		if (f >= 0 && frequency > m_Funcs[f].frequency)
		{
			m_Funcs[f].frequency = frequency;
			m_Funcs[f].reason = reason;
		}
	}

	// ---- functions, blocks and loops
	void Structure()
	{
		struct Block
		{
			enum EKind
			{
				kFunc,
				kIf,
				kDo,
				kRepeat
			} kind;
			int func;
			bool loop;
			Loop info;
			bool debug = false; // if debug then ... end: runs only while debugging
			bool once = false;	// if not self.done then self.done = true ... end
		};
		std::vector<Block> blocks;
		std::vector<Paren> parens;
		int pendingLoop = 0; // a for or a while waits for its do
		Loop pendingInfo;
		const int n = int(m_Tokens.size());
		m_TokFunc.assign(n, -1);
		m_TokLoops.assign(n, std::vector<Loop>());
		m_TokDebug.assign(n, false);
		m_TokOnce.assign(n, false);
		const auto current = [&]() {
			for (auto it = blocks.rbegin(); it != blocks.rend(); ++it)
				if (it->kind == Block::kFunc)
					return it->func;
			return -1;
		};
		const auto loops = [&]() {
			std::vector<Loop> out;
			for (auto it = blocks.rbegin(); it != blocks.rend() && it->kind != Block::kFunc; ++it)
				if (it->loop)
					out.push_back(it->info);
			return out;
		};
		for (int i = 0; i < n; ++i)
		{
			const Token &t = m_Tokens[i];
			m_TokFunc[i] = current();
			m_TokLoops[i] = loops();
			for (auto it = blocks.rbegin(); it != blocks.rend() && it->kind != Block::kFunc; ++it)
			{
				if (it->debug)
					m_TokDebug[i] = true;
				if (it->once)
					m_TokOnce[i] = true;
			}
			if (m_TokFunc[i] >= 0 && m_FuncDebug[m_TokFunc[i]])
				m_TokDebug[i] = true;
			if (t.type == Token::kName)
			{
				if (t.text == "function")
				{
					std::string name;
					int k = i + 1;
					if (At(k) && At(k)->type == Token::kName)
					{
						// function a.b:c(
						while (At(k) && (At(k)->type == Token::kName || Is(k, ".") || Is(k, ":")))
							name += m_Tokens[k++].text;
					}
					else
					{
						// a function as a value
						int first = -1;
						if (Is(i - 1, "="))
						{
							std::string target = Is(i - 2, "]") && At(i - 3) && At(i - 3)->type == Token::kString ? m_Tokens[i - 3].text : Chain(i - 1 + 0, &first);
							if (target.empty() && At(i - 2) && At(i - 2)->type == Token::kName)
								target = m_Tokens[i - 2].text;
							name = target;
						}
						if (name.empty())
							name = "<function at " + std::to_string(t.line + 1) + ">";
					}
					const int f = NewFunction(name, t.line, current());
					// given right away to a call: RegisterScriptCallback("actor_on_update", function() ... end)
					if (!parens.empty() && !parens.back().callee.empty() && parens.back().callee != "{" && parens.back().callee != "[")
						Registered(parens.back(), parens.back().arg, f, -1);
					// the update of a class: a binder or a scheme
					const size_t colon = name.find(':');
					if (colon != std::string::npos)
					{
						const std::string method = name.substr(colon + 1);
						if (method == "update")
							Raise(f, kPerObject, "the update method of a class (a binder or a logic scheme)");
						else if (method == "hit_callback" || method == "hear_callback" || method == "evaluate")
							Raise(f, kFrequent, "the " + method + " method of a class");
					}
					blocks.push_back(Block{Block::kFunc, f, false, Loop()});
					// skip to the ( of the parameters: the name is not a call
					while (At(i + 1) && !Is(i + 1, "("))
					{
						++i;
						m_TokFunc[i] = f;
					}
					// the parameters
					if (Is(i + 1, "("))
					{
						++i;
						m_TokFunc[i] = f;
						while (At(i + 1) && !Is(i, ")"))
						{
							++i;
							m_TokFunc[i] = f;
						}
					}
					continue;
				}
				if (t.text == "for" || t.text == "while")
				{
					pendingLoop = 1;
					pendingInfo = Loop();
					if (t.text == "for")
					{
						// for i = a, b: the number of steps when both are numbers
						if (At(i + 1) && At(i + 1)->type == Token::kName && Is(i + 2, "="))
						{
							double a = 0, b = 0;
							bool known = false;
							if (At(i + 3) && At(i + 3)->type == Token::kNumber && Is(i + 4, ",") && At(i + 5))
							{
								a = atof(m_Tokens[i + 3].text.c_str());
								if (m_Tokens[i + 5].type == Token::kNumber)
								{
									b = atof(m_Tokens[i + 5].text.c_str());
									known = true;
								}
							}
							pendingInfo.iterations = known ? float(std::max(1.0, std::fabs(b - a) + 1)) : 20.f;
							pendingInfo.fullScan = known && b >= 10000;
						}
						else
							pendingInfo.iterations = 30.f; // pairs
					}
					else
						pendingInfo.iterations = 20.f;
				}
				else if (t.text == "do")
				{
					blocks.push_back(Block{Block::kDo, current(), pendingLoop != 0, pendingInfo});
					if (pendingLoop)
					{
						Loop &l = blocks.back().info;
						if (l.fullScan)
							m_FullScans.push_back(i);
					}
					pendingLoop = 0;
				}
				else if (t.text == "if")
				{
					int thenToken = -1;
					Block b{Block::kIf, current(), false, Loop()};
					b.debug = DebugCondition(i, &thenToken);
					b.once = OnceGuard(i, thenToken);
					// if not debug then return end: the rest of the function only runs while debugging
					if (b.debug && Is(i + 1, "not") && At(thenToken + 1) && m_Tokens[thenToken + 1].text == "return" && current() >= 0)
					{
						bool simple = true;
						for (int k = i + 2; k < thenToken; ++k)
							simple &= m_Tokens[k].type == Token::kName || Is(k, ".");
						if (simple)
						{
							m_FuncDebug[current()] = true;
							b.debug = false;
						}
					}
					blocks.push_back(b);
				}
				else if (t.text == "repeat")
				{
					Loop l;
					l.iterations = 20.f;
					blocks.push_back(Block{Block::kRepeat, current(), true, l});
				}
				else if (t.text == "end" || t.text == "until")
				{
					if (!blocks.empty())
					{
						const Block b = blocks.back();
						blocks.pop_back();
						if (b.kind == Block::kFunc && b.func >= 0)
							m_Funcs[b.func].endLine = t.line;
						if (b.loop && b.func >= 0)
							m_Funcs[b.func].loops++;
					}
				}
				continue;
			}
			if (t.type != Token::kSym)
				continue;
			if (t.text == "(" || t.text == "{" || t.text == "[")
			{
				Paren p;
				p.open = i;
				if (t.text == "(")
				{
					int first = -1;
					p.callee = Chain(i, &first);
					// function name( is a declaration, not a call
					if (!p.callee.empty() && Is(first - 1, "function"))
						p.callee.clear();
					if (!p.callee.empty())
					{
						const int f = current();
						if (f >= 0)
							m_Funcs[f].calls++;
						m_Calls.push_back(std::make_pair(f, p.callee));
						m_CallTokens.push_back(i);
					}
				}
				else
					p.callee = t.text;
				p.args.push_back(std::string());
				p.isString.push_back(false);
				parens.push_back(p);
				continue;
			}
			if (t.text == "," && !parens.empty())
			{
				Paren &p = parens.back();
				p.arg++;
				p.args.push_back(std::string());
				p.isString.push_back(false);
				continue;
			}
			if ((t.text == ")" || t.text == "}" || t.text == "]") && !parens.empty())
			{
				Paren p = parens.back();
				parens.pop_back();
				if (!p.callee.empty() && p.callee != "{" && p.callee != "[")
					for (int a = 0; a < int(p.args.size()); ++a)
						Registered(p, a, -1, a);
				continue;
			}
		}
		// the simple arguments: a second pass is easier than tracking them above
		for (Function &f : m_Funcs)
			if (f.endLine < f.line)
				f.endLine = int(m_Lines.size()) - 1;
	}

	std::vector<int> m_FullScans;  // the "do" of the loops over every id
	std::vector<int> m_CallTokens; // the ( of every call

	// The argument a of a call, as written: a string or a name
	bool Argument(const Paren &p, int a, std::string &text, bool &isString) const
	{
		// find the tokens of the argument a between the ( and its )
		int depth = 0, arg = 0;
		std::string out;
		int count = 0;
		bool str = false;
		for (int i = p.open + 1; i < int(m_Tokens.size()); ++i)
		{
			const Token &t = m_Tokens[i];
			if (t.type == Token::kSym && (t.text == "(" || t.text == "{" || t.text == "["))
				++depth;
			else if (t.type == Token::kSym && (t.text == ")" || t.text == "}" || t.text == "]"))
			{
				if (depth == 0)
					break;
				--depth;
			}
			else if (depth == 0 && t.type == Token::kSym && t.text == ",")
			{
				if (++arg > a)
					break;
				continue;
			}
			if (arg == a)
			{
				out += t.text;
				str = t.type == Token::kString;
				++count;
			}
		}
		text = out;
		isString = str && count == 1;
		return count > 0;
	}

	// A call that makes a function run often: f is a function given right away, or the argument a names one
	void Registered(const Paren &p, int argIndex, int f, int nameArg)
	{
		const std::string callee = p.callee;
		const std::string last = LastPart(callee);
		std::string event;
		bool eventIsString = false;
		EFrequency frequency = kOnce;
		std::string reason;
		int wanted = -1;
		if (last == "RegisterScriptCallback")
		{
			Argument(p, 0, event, eventIsString);
			if (!eventIsString)
				return;
			wanted = 1;
			frequency = EventFrequency(event);
			reason = "RegisterScriptCallback(\"" + event + "\")";
		}
		else if (last == "AddUniqueCall")
		{
			wanted = 0;
			frequency = kFrame;
			reason = "AddUniqueCall: called every frame until it returns true";
		}
		else if (callee == "level.add_call")
		{
			wanted = 0;
			frequency = kFrame;
			reason = "level.add_call: the condition is checked every frame";
		}
		else if (last == "CreateTimeEvent")
		{
			wanted = 3;
			frequency = kEvent;
			reason = "CreateTimeEvent: runs by a timer";
		}
		else if (last == "sort" && (callee == "table.sort"))
		{
			// the comparison of a sort: runs n*log(n) times where the sort is
			return;
		}
		else
			return;
		if (f >= 0)
		{
			if (argIndex == wanted)
				Raise(f, frequency, reason);
			return;
		}
		if (nameArg != wanted)
			return;
		std::string name;
		bool isString = false;
		if (Argument(p, wanted, name, isString) && !isString && !name.empty() && name.find('(') == std::string::npos)
			Register(name, frequency, reason);
	}

	// A function of this file by the name it is called by
	int FindFunction(const std::string &called, int from) const
	{
		std::string name = called;
		// self:method -> class:method of the caller
		if (name.compare(0, 5, "self:") == 0 || name.compare(0, 5, "self.") == 0)
		{
			if (from < 0)
				return -1;
			const std::string &caller = m_Funcs[from].name;
			const size_t colon = caller.find(':');
			if (colon == std::string::npos)
				return -1;
			name = caller.substr(0, colon) + ":" + name.substr(5);
		}
		// module.func -> func, when the module is this one
		if (name.compare(0, m_Module.size() + 1, m_Module + ".") == 0)
			name = name.substr(m_Module.size() + 1);
		for (int i = 0; i < int(m_Funcs.size()); ++i)
			if (m_Funcs[i].name == name)
				return i;
		return -1;
	}

	// ---- how often: the registrations, then what the frequent functions call
	void Propagate()
	{
		m_Hops.assign(m_Funcs.size(), 0);
		for (const Registration &r : m_Registrations)
		{
			const int f = FindFunction(r.name, -1);
			if (f >= 0)
				Raise(f, r.frequency, r.reason);
		}
		for (int round = 0; round < 12; ++round)
		{
			bool changed = false;
			for (size_t k = 0; k < m_Calls.size(); ++k)
			{
				const auto &c = m_Calls[k];
				// a call made only while debugging does not make its function frequent
				if (c.first < 0 || m_TokDebug[m_CallTokens[k]] || m_TokOnce[m_CallTokens[k]])
					continue;
				const int g = FindFunction(c.second, c.first);
				if (g < 0 || g == c.first)
					continue;
				const EFrequency from = m_Funcs[c.first].frequency;
				const int hops = m_Hops[c.first] + 1;
				if (from > m_Funcs[g].frequency || (from == m_Funcs[g].frequency && from > kOnce && hops < m_Hops[g] && m_Hops[g] > 0))
				{
					m_Funcs[g].frequency = from;
					m_Hops[g] = hops;
					m_Funcs[g].reason = "called from " + m_Funcs[c.first].name + " (" + FrequencyName(from) + ")";
					changed = true;
				}
			}
			// a function made inside another one runs while that one runs (a callback of a sort, an iterator)
			for (int i = 0; i < int(m_Funcs.size()); ++i)
			{
				Function &f = m_Funcs[i];
				if (f.parent >= 0 && f.name.compare(0, 9, "<function") == 0 && m_Funcs[f.parent].frequency > f.frequency)
				{
					f.frequency = m_Funcs[f.parent].frequency;
					m_Hops[i] = m_Hops[f.parent];
					f.reason = "made inside " + m_Funcs[f.parent].name;
					changed = true;
				}
			}
			if (!changed)
				break;
		}
	}

	// ---- the rules
	float LoopMult(const std::vector<Loop> &loops) const
	{
		float m = 1.f;
		for (const Loop &l : loops)
			m *= 1.f + std::log10(std::max(1.f, l.iterations)) * 2.f;
		return std::min(m, 400.f);
	}

	void Add(int token, int length, ESeverity severity, const char *rule, const std::string &title, const std::string &why, const std::string &fix)
	{
		const Token &t = m_Tokens[token];
		Finding f;
		f.line = t.line;
		f.col = t.col;
		f.length = length > 0 ? length : int(t.text.size());
		f.severity = severity;
		f.rule = rule;
		f.title = title;
		f.why = why;
		f.fix = fix;
		f.function = m_TokFunc[token];
		const EFrequency freq = f.function >= 0 ? m_Funcs[f.function].frequency : kOnce;
		f.score = kSevWeight[severity] * FuncMult(f.function) * LoopMult(m_TokLoops[token]);
		(void)freq;
		if (m_TokOnce[token])
			f.score = kSevWeight[severity] * kFreqMult[kOnce] * LoopMult(m_TokLoops[token]);
		m_Findings.push_back(f);
	}

	EFrequency FreqAt(int token) const { return m_TokFunc[token] >= 0 ? m_Funcs[m_TokFunc[token]].frequency : kOnce; }

	std::string Where(int token) const
	{
		const int f = m_TokFunc[token];
		std::string s = f >= 0 ? std::string(FrequencyName(m_Funcs[f].frequency)) : std::string("when the script is loaded");
		if (!m_TokLoops[token].empty())
		{
			s += ", inside a loop";
			if (m_TokLoops[token].size() > 1)
				s += " in a loop";
		}
		return s;
	}

	void Rules()
	{
		const int n = int(m_Tokens.size());
		// throttling: the function looks at the time before working
		for (int i = 0; i < n; ++i)
			if (m_Tokens[i].type == Token::kName && (m_Tokens[i].text == "time_global" || m_Tokens[i].text == "time_continual") && m_TokFunc[i] >= 0)
				m_Funcs[m_TokFunc[i]].throttled = true;

		// ---- the loops over every id
		for (int doToken : m_FullScans)
		{
			const EFrequency freq = FreqAt(doToken);
			// the "for" of this "do"
			int forToken = doToken;
			while (forToken > 0 && !(m_Tokens[forToken].type == Token::kName && m_Tokens[forToken].text == "for"))
				--forToken;
			Add(forToken, 3, freq >= kFrequent ? kHigh : kMedium, "full-scan", "A loop over every id of the game (65534 steps)",
				"It looks at every possible object id one by one, " + Where(forToken) +
					". Even an empty step costs, and alife():object / level.object_by_id in it multiply it.",
				"Keep a table of only the objects you need: fill it from server_entity_on_register or npc_on_net_spawn "
				"and clear it on unregister / net_destroy. For the online NPCs there is db.OnlineStalkers, for the objects with logic db.storage.");
		}

		// ---- the calls
		std::map<std::pair<int, std::string>, std::vector<int>> sameCalls; // function, call with its arguments
		std::map<int, int> libCalls;										// function -> math./string./table. calls in loops
		for (int open : m_CallTokens)
		{
			int first = -1;
			const std::string chain = Chain(open, &first);
			const std::string low = Lower(chain);
			const std::string last = LastPart(low);
			const EFrequency freq = FreqAt(open);
			const bool inLoop = !m_TokLoops[open].empty();
			const bool hot = freq >= kFrame;
			const bool warm = freq >= kFrequent;
			const int length = m_Tokens[open].col - m_Tokens[first].col;
			const int at = first;
			const bool sameLine = m_Tokens[open].line == m_Tokens[first].line;
			const int len = sameLine ? length : 0;

			// the arguments as written, for the repeated calls
			{
				std::string args;
				int depth = 0;
				for (int k = open + 1; k < n && args.size() < 80; ++k)
				{
					if (Is(k, "("))
						++depth;
					else if (Is(k, ")") && depth-- == 0)
						break;
					args += m_Tokens[k].text;
				}
				if (warm && m_TokFunc[open] >= 0)
					sameCalls[std::make_pair(m_TokFunc[open], chain + "(" + args + ")")].push_back(at);
			}
			if (inLoop && hot && (low.compare(0, 5, "math.") == 0 || low.compare(0, 7, "string.") == 0 || low.compare(0, 6, "table.") == 0) &&
				m_TokFunc[open] >= 0)
				libCalls[m_TokFunc[open]]++;

			if (last == "ini_file" || last == "ini_file_ex")
			{
				if (warm || inLoop)
					Add(at, len, kHigh, "ini-new", "A config file is opened and parsed here every time",
						"ini_file() reads the file and parses all of its sections, " + Where(at) + ".",
						"Open it once at the top of the script and keep it:\nlocal my_ini = ini_file(\"plugins\\\\my_mod.ltx\")\n"
						"then only read from my_ini where it is needed (or read the values once into a table).");
				continue;
			}
			const bool iniRead = Contains(low, ":r_") || last == "line_exist" || last == "section_exist" || last == "line_count" ||
								 last == "read_value" || last == "sys_getparam" || last == "r_float_ex" || last == "r_string_ex" ||
								 last == "r_bool_ex" || last == "r_list";
			if (iniRead)
			{
				if (hot || (warm && inLoop) || (inLoop && LoopMult(m_TokLoops[open]) > 8.f))
					Add(at, len, hot && inLoop ? kHigh : kMedium, "ini-read", "A config value is read " + Where(at),
						"Every read finds the section and the line by name and converts the text to a number or a string again.",
						"Read the values once (at the top of the script, in on_game_load or on the first call) into locals or a table:\n"
						"local cache = {}\nlocal function get_cost(sec)\n\tif not cache[sec] then cache[sec] = ini_sys:r_float_ex(sec, \"cost\") or 0 end\n"
						"\treturn cache[sec]\nend");
				continue;
			}
			if (last == "printf" || last == "print" || last == "log" || last == "log1" || last == "printe" || low == "get_console():execute")
			{
				if (m_TokDebug[open])
					continue; // only while debugging
				if (low == "get_console():execute" && warm)
					Add(at, len, kHigh, "console", "A console command " + Where(at),
						"A console command is parsed and run as if typed: some save the config to the disk.",
						"Run it once when the value changes, not on every call. Keep the last value in a local and compare.");
				else if (warm || (inLoop && LoopMult(m_TokLoops[open]) > 8.f))
					Add(at, len, warm && hot ? kHigh : kMedium, "log", "Writing to the log " + Where(at),
						"Every line of the log is formatted and written to the disk: many lines per second stall the game and make the log huge.",
						"Remove it, or write only while debugging:\nlocal DEBUG = false\nif DEBUG then printf(\"...\") end");
				continue;
			}
			if (last == "collectgarbage")
			{
				if (warm)
					Add(at, len, kHigh, "gc", "The garbage collector is run " + Where(at),
						"collectgarbage() walks all the memory of Lua: a full collection takes milliseconds.",
						"Remove it: Lua collects by itself. If memory grows, find what keeps creating tables.");
				continue;
			}
			if (last == "loadstring" || last == "dofile" || last == "loadfile" || (chain == "load"))
			{
				if (warm || inLoop)
					Add(at, len, kHigh, "compile", "Lua code is compiled " + Where(at),
						"Compiling text into a function is one of the slowest things Lua can do.",
						"Compile once and keep the function, or write the code as a plain function.");
				continue;
			}
			if (last == "parse_condlist" || last == "parse_names" || last == "parse_list" || last == "str_explode" || last == "parse_key_value" ||
				Contains(low, "utils_data.parse"))
			{
				if (warm || inLoop)
					Add(at, len, hot ? kHigh : kMedium, "parse", "Text is parsed " + Where(at),
						"Splitting and parsing strings creates many new strings and tables every time.",
						"Parse once and keep the result in a table:\nlocal parsed = {}\nif not parsed[key] then parsed[key] = parse_list(ini, sec, key) end");
				continue;
			}
			if (last == "gsub" || last == "gmatch" || last == "find" || last == "match" || last == "format" || last == "rep")
			{
				if ((hot && inLoop) || (freq == kPerObject))
					Add(at, len, kLow, "string", "String work " + Where(at),
						"Every string operation creates new strings for the garbage collector.",
						"Do it once and keep the result, or compare plain values (numbers, ids) instead of strings.");
				continue;
			}
			if (low == "alife():create" || last == "alife_create" || last == "alife_create_item" || low == "alife():release" || last == "alife_release" ||
				low == "alife():create_ammo")
			{
				if (hot || (warm && inLoop))
					Add(at, len, hot ? kHigh : kMedium, "spawn", "Objects are spawned or released " + Where(at),
						"Creating a server object builds the entity, registers it in the simulation and sends it to the level.",
						"Make sure it happens once (keep a flag or the id of what was spawned), not on every call.");
				continue;
			}
			if (last == "iterate_inventory" || last == "iterate_nearest" || last == "iterate_online_objects" || last == "iterate_objects" ||
				last == "inventory_for_each" || last == "iterate_ruck" || last == "iterate_belt")
			{
				if (hot || (warm && inLoop))
					Add(at, len, kMedium, "iterate", "A walk over many objects " + Where(at),
						"It calls a function for every item or object: the cost grows with the inventory or the level.",
						"Do it only when something changed (actor_on_item_take / actor_on_item_drop), or once in a while with time_global().");
				continue;
			}
			if (low == "level.object_by_id" || low == "alife():object" || last == "alife_object" || last == "get_story_object" ||
				low == "alife():story_object" || last == "get_object_by_name")
			{
				if (inLoop && (warm || LoopMult(m_TokLoops[open]) > 8.f))
					Add(at, len, warm ? kMedium : kLow, "lookup", "An object is looked up by id " + Where(at),
						"Every lookup searches the tables of the engine, and the result is a new userdata for Lua.",
						"Look the objects up once and keep them (or their ids) in a table; check them with if obj then.");
				continue;
			}
			if (last == "distance_to")
			{
				if (inLoop && warm)
					Add(at, len, kLow, "distance", "distance_to in a loop " + Where(at),
						"distance_to takes a square root on every call.",
						"Compare squared distances: pos:distance_to_sqr(other) < r * r.");
				continue;
			}
			if (chain == "table.insert")
			{
				if (inLoop && hot)
					Add(at, len, kLow, "insert", "table.insert in a loop " + Where(at),
						"table.insert is a call to a function of a library, looked up through the global table.",
						"Write t[#t + 1] = value, or keep the count in a local: n = n + 1; t[n] = value.");
				continue;
			}
			if (low == "game.translate_string")
			{
				if (hot)
					Add(at, len, kLow, "translate", "game.translate_string " + Where(at),
						"The text is looked up in the string table by its id every time.",
						"Translate once and keep the text in a local (translate again on on_localization_change).");
				continue;
			}
			if (chain == "sound_object" || chain == "particles_object" || chain == "CUIStatic" || chain == "CScriptXmlInit")
			{
				if (warm)
					Add(at, len, kMedium, "create", chain + " is created " + Where(at),
						"A new engine object is built every time and left for the garbage collector.",
						"Create it once (at the top or on the first use) and reuse it.");
				continue;
			}
		}
		// the same call many times in one frequent function
		for (const auto &c : sameCalls)
			if (c.second.size() >= 3)
			{
				const std::string call = c.first.second;
				if (call.size() > 60 || Contains(call, "printf") || Contains(call, "math."))
					continue;
				const int at = c.second[1];
				Add(at, 0, kLow, "repeat", "The same call " + std::to_string(c.second.size()) + " times: " + call,
					"Every call goes into the engine again and may create a new object (a vector, a game_object).",
					"Call it once and keep the result in a local:\nlocal value = " + call);
			}
		for (const auto &l : libCalls)
			if (l.second >= 3)
			{
				const Function &f = m_Funcs[l.first];
				int token = 0;
				for (int i = 0; i < n; ++i)
					if (m_TokFunc[i] == l.first)
					{
						token = i;
						break;
					}
				Add(token, 0, kLow, "globals", std::to_string(l.second) + " calls of math / string / table in loops of " + f.name,
					"math.floor and the like are looked up in two global tables on every call.",
					"Keep them in locals at the top of the script:\nlocal floor, sqrt, insert = math.floor, math.sqrt, table.insert");
			}

		// ---- per function: allocations, closures, concatenation, nested loops, no throttling
		std::map<int, int> tables, closures, concat;
		std::map<int, int> firstTable, firstClosure, firstConcat;
		std::map<int, int> deepest;
		for (int i = 0; i < n; ++i)
		{
			const int f = m_TokFunc[i];
			if (f < 0)
				continue;
			const int depth = int(m_TokLoops[i].size());
			if (depth > deepest[f])
				deepest[f] = depth;
			const Token &t = m_Tokens[i];
			if (t.type == Token::kSym && t.text == "{" && (m_Funcs[f].frequency >= kFrame || (depth > 0 && m_Funcs[f].frequency >= kFrequent)))
			{
				if (!tables[f]++)
					firstTable[f] = i;
			}
			if (t.type == Token::kName && t.text == "function" && i > 0 && m_Funcs[f].frequency >= kFrame)
			{
				if (!closures[f]++)
					firstClosure[f] = i;
			}
			// x = x .. something in a loop
			if (depth > 0 && t.type == Token::kName && Is(i + 1, "=") && At(i + 2) && At(i + 2)->text == t.text && Is(i + 3, ".."))
			{
				if (!concat[f]++)
					firstConcat[f] = i;
			}
		}
		for (const auto &x : tables)
			Add(firstTable[x.first], 1, x.second > 2 ? kMedium : kLow, "alloc",
				std::to_string(x.second) + " new table(s) in " + m_Funcs[x.first].name + ", " + FrequencyName(m_Funcs[x.first].frequency),
				"Every { } is a new table: many of them per second keep the garbage collector busy and the frame time uneven.",
				"Make the table once outside of the function and clear or reuse it:\nlocal tmp = {}\nlocal function f()\n\tfor k in pairs(tmp) do tmp[k] = nil end\n\t...\nend");
		for (const auto &x : closures)
			Add(firstClosure[x.first], 8, kLow, "closure",
				std::to_string(x.second) + " function(s) created in " + m_Funcs[x.first].name + ", " + FrequencyName(m_Funcs[x.first].frequency),
				"A function written inside another one is created anew on every call, with its upvalues.",
				"Move it out to the top of the script as a local function and pass what it needs as parameters.");
		for (const auto &x : concat)
			Add(firstConcat[x.first], 0, m_Funcs[x.first].frequency >= kFrequent ? kMedium : kLow, "concat", "A string is built with .. in a loop",
				"Every .. makes a new string with a copy of all the text before: the loop is quadratic in the length.",
				"Collect the parts in a table and join them once:\nlocal parts = {}\nfor ... do parts[#parts + 1] = piece end\nlocal s = table.concat(parts)");
		for (const auto &x : deepest)
		{
			Function &f = m_Funcs[x.first];
			f.maxDepth = x.second;
			if (x.second >= 2 && f.frequency >= kFrequent)
			{
				int token = -1;
				for (int i = 0; i < n; ++i)
					if (m_TokFunc[i] == x.first && int(m_TokLoops[i].size()) >= 2)
					{
						token = i;
						break;
					}
				if (token >= 0)
					Add(token, 0, kMedium, "nested", "Loops inside loops in " + f.name + ", " + FrequencyName(f.frequency),
						"The inner loop runs completely for every step of the outer one: the work multiplies.",
						"Build a lookup table once (keyed by id or section) so the inner search becomes t[key].");
			}
		}
		for (int i = 0; i < int(m_Funcs.size()); ++i)
		{
			Function &f = m_Funcs[i];
			if (f.frequency >= kFrame && !f.throttled && f.calls >= 6 && f.reason.compare(0, 6, "called") != 0 && f.reason.compare(0, 4, "made") != 0)
			{
				int token = -1;
				for (int k = 0; k < n; ++k)
					if (m_TokFunc[k] == i)
					{
						token = k;
						break;
					}
				if (token >= 0)
					Add(token, 8, kMedium, "throttle", f.name + " does all its work " + FrequencyName(f.frequency),
						"Most of what scripts do does not have to be done 60 times per second.",
						"Run the work once in a while:\nlocal next_check = 0\nfunction " + LastPart(f.name) +
							"()\n\tlocal tg = time_global()\n\tif tg < next_check then return end\n\tnext_check = tg + 500 -- every half a second\n\t...\nend");
			}
		}
	}

	Report Finish()
	{
		Report r;
		// the work itself: the calls, weighted by the frequency
		for (int i = 0; i < int(m_Funcs.size()); ++i)
			m_Funcs[i].score = m_Funcs[i].calls * FuncMult(i) * 0.02f * (1.f + m_Funcs[i].maxDepth);
		for (Finding &f : m_Findings)
			if (f.function >= 0)
			{
				m_Funcs[f.function].score += f.score;
				m_Funcs[f.function].findings++;
			}
			else
				r.score += f.score;
		std::stable_sort(m_Findings.begin(), m_Findings.end(), [](const Finding &a, const Finding &b) { return a.score > b.score; });
		for (const Function &f : m_Funcs)
			r.score += f.score;
		r.functions = m_Funcs;
		r.findings = m_Findings;
		r.verdict = Verdict(r.score);
		return r;
	}
};
} // namespace

Report Analyze(const std::vector<std::string> &lines, const std::string &module)
{
	Analyzer a(lines, module);
	return a.Run();
}

Report Analyze(const std::string &text, const std::string &module)
{
	std::vector<std::string> lines;
	std::istringstream in(text);
	std::string line;
	while (std::getline(in, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		lines.push_back(line);
	}
	return Analyze(lines, module);
}

std::string FunctionSource(const std::vector<std::string> &lines, const Function &f, int maxLines)
{
	std::string out;
	const int last = std::min(int(lines.size()) - 1, std::min(f.endLine, f.line + maxLines - 1));
	for (int i = f.line; i <= last; ++i)
		out += std::to_string(i + 1) + ": " + lines[i] + "\n";
	if (last < f.endLine)
		out += "... (" + std::to_string(f.endLine - last) + " more lines)\n";
	return out;
}
// ================================================================ the whole folder

Scanner::~Scanner()
{
	Cancel();
}

void Scanner::Cancel()
{
	m_Cancel = true;
	if (m_Thread.joinable())
		m_Thread.join();
	m_Busy = false;
}

void Scanner::Start(std::vector<std::pair<std::wstring, std::string>> files, Reader read)
{
	Cancel();
	m_Cancel = false;
	m_Ready = false;
	m_Done = 0;
	m_Total = int(files.size());
	m_Busy = true;
	m_Thread = std::thread([this, files, read] {
		std::vector<FileResult> results;
		results.reserve(files.size());
		for (const auto &file : files)
		{
			if (m_Cancel)
				break;
			std::string text;
			if (read(file.first, text))
			{
				const Report report = Analyze(text, file.second);
				FileResult r;
				r.path = file.first;
				r.name = file.second;
				r.score = report.score;
				r.verdict = report.verdict;
				r.findings = int(report.findings.size());
				if (!report.findings.empty())
				{
					r.top = report.findings.front().title;
					r.topLine = report.findings.front().line;
				}
				const Function *costliest = nullptr;
				for (const Function &f : report.functions)
					if (!costliest || f.score > costliest->score)
						costliest = &f;
				if (costliest && costliest->score > 0.f)
				{
					r.topFunction = costliest->name;
					r.functionLine = costliest->line;
				}
				results.push_back(std::move(r));
			}
			++m_Done;
		}
		std::sort(results.begin(), results.end(), [](const FileResult &a, const FileResult &b) { return a.score > b.score; });
		{
			std::lock_guard<std::mutex> guard(m_Lock);
			m_Results = std::move(results);
		}
		m_Ready = !m_Cancel;
		m_Busy = false;
	});
}

bool Scanner::Take(std::vector<FileResult> &results)
{
	if (!m_Ready)
		return false;
	std::lock_guard<std::mutex> guard(m_Lock);
	results = std::move(m_Results);
	m_Results.clear();
	m_Ready = false;
	return true;
}
} // namespace ScriptPerf
