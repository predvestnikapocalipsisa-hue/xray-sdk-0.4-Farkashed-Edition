#define NOMINMAX
#include "ScriptApiFetch.h"
#include "ConfigApi.h"
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <cctype>
#include <ctime>
#include <set>
#include <unordered_map>

#pragma comment(lib, "winhttp.lib")

namespace ScriptApi
{
// ================================================================ encodings

namespace
{
bool ValidUtf8(const std::string &s)
{
	for (size_t i = 0; i < s.size();)
	{
		const unsigned char c = s[i];
		int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
		if (n < 0 || i + n >= s.size() + (n ? 0 : 1))
			return false;
		for (int k = 1; k <= n; ++k)
			if ((s[i + k] & 0xC0) != 0x80)
				return false;
		i += n + 1;
	}
	return true;
}

std::wstring Widen(const std::string &s, UINT page)
{
	if (s.empty())
		return std::wstring();
	const int n = MultiByteToWideChar(page, 0, s.data(), int(s.size()), nullptr, 0);
	std::wstring w(n, 0);
	MultiByteToWideChar(page, 0, s.data(), int(s.size()), &w[0], n);
	return w;
}

std::string Narrow(const std::wstring &w, UINT page)
{
	if (w.empty())
		return std::string();
	const int n = WideCharToMultiByte(page, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
	std::string s(n, 0);
	WideCharToMultiByte(page, 0, w.data(), int(w.size()), &s[0], n, nullptr, nullptr);
	return s;
}
} // namespace

std::string ToUtf8(const std::string &text, bool *wasUtf8)
{
	const bool utf8 = ValidUtf8(text);
	if (wasUtf8)
		*wasUtf8 = utf8;
	return utf8 ? text : Narrow(Widen(text, 1251), CP_UTF8);
}

std::string FromUtf8ToAnsi(const std::string &text) { return Narrow(Widen(text, CP_UTF8), 1251); }

// ================================================================ http

namespace
{
struct Http
{
	HINTERNET session = nullptr;

	Http()
	{
		session = WinHttpOpen(L"XRay-SDK-ScriptEditor/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (!session)
			session = WinHttpOpen(L"XRay-SDK-ScriptEditor/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (session)
			WinHttpSetTimeouts(session, 10000, 10000, 20000, 30000);
	}
	~Http()
	{
		if (session)
			WinHttpCloseHandle(session);
	}

	// status: the HTTP code, 0 when there is no connection
	bool Get(const wchar_t *host, const std::string &path, const std::string &token, std::string &body, int &status) const
	{
		body.clear();
		status = 0;
		if (!session)
			return false;
		HINTERNET connect = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
		if (!connect)
			return false;
		const std::wstring wpath = Widen(path, CP_UTF8);
		HINTERNET request = WinHttpOpenRequest(connect, L"GET", wpath.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
		bool ok = false;
		if (request)
		{
			std::wstring headers = L"Accept: application/vnd.github+json\r\n";
			if (!token.empty() && wcscmp(host, L"api.github.com") == 0)
				headers += L"Authorization: Bearer " + Widen(token, CP_UTF8) + L"\r\n";
			if (WinHttpSendRequest(request, headers.c_str(), DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr))
			{
				DWORD code = 0, size = sizeof(code);
				WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
				status = int(code);
				for (;;)
				{
					DWORD available = 0;
					if (!WinHttpQueryDataAvailable(request, &available) || !available)
						break;
					const size_t at = body.size();
					body.resize(at + available);
					DWORD read = 0;
					if (!WinHttpReadData(request, &body[at], available, &read))
						break;
					body.resize(at + read);
				}
				ok = true;
			}
			WinHttpCloseHandle(request);
		}
		WinHttpCloseHandle(connect);
		return ok;
	}
};

std::string Encode(const std::string &path)
{
	std::string out;
	for (unsigned char c : path)
	{
		if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':')
			out += char(c);
		else
		{
			char hex[4];
			sprintf_s(hex, "%%%02X", c);
			out += hex;
		}
	}
	return out;
}

// "path" and "type" of the entries of a git tree
std::string JsonString(const std::string &json, size_t &at)
{
	std::string out;
	if (at >= json.size() || json[at] != '"')
		return out;
	for (++at; at < json.size() && json[at] != '"'; ++at)
	{
		if (json[at] == '\\' && at + 1 < json.size())
		{
			const char e = json[++at];
			out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
			if (e == 'u')
				at += 4, out.pop_back(), out += '?';
			continue;
		}
		out += json[at];
	}
	++at;
	return out;
}

std::string JsonField(const std::string &json, size_t from, size_t to, const char *name)
{
	const std::string key = std::string("\"") + name + "\"";
	size_t at = json.find(key, from);
	if (at == std::string::npos || at >= to)
		return std::string();
	at = json.find(':', at + key.size());
	if (at == std::string::npos)
		return std::string();
	++at;
	while (at < json.size() && json[at] == ' ')
		++at;
	return JsonString(json, at);
}

std::string Lower(std::string s)
{
	for (char &c : s)
		c = char(std::tolower((unsigned char)c));
	return s;
}

std::string BaseName(const std::string &path)
{
	const size_t slash = path.find_last_of('/');
	return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool Source(const std::string &name)
{
	const std::string l = Lower(name);
	const size_t dot = l.find_last_of('.');
	if (dot == std::string::npos)
		return false;
	const std::string ext = l.substr(dot);
	return ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".inl" || ext == ".cxx";
}
} // namespace

// ================================================================ fetcher

Fetcher::~Fetcher()
{
	Cancel();
	if (m_Thread.joinable())
		m_Thread.join();
}

void Fetcher::Start(const Engine &engine, const std::wstring &cache, const std::string &token, bool configs)
{
	if (m_Busy)
		return;
	if (m_Thread.joinable())
		m_Thread.join();
	m_Cancel = false;
	m_Done = false;
	m_Busy = true;
	m_Steps = 0;
	m_Total = 1;
	{
		std::lock_guard<std::mutex> lock(m_Lock);
		m_Error.clear();
		m_EngineId = engine.id;
		m_Status = "Connecting to GitHub...";
		m_Ok = false;
	}
	m_Thread = std::thread(&Fetcher::Run, this, engine, cache, token, configs);
}

void Fetcher::Cancel() { m_Cancel = true; }

float Fetcher::Progress() const
{
	const int total = m_Total;
	return total > 0 ? (std::min)(1.f, float(m_Steps) / float(total)) : 0.f;
}

std::string Fetcher::Status() const
{
	std::lock_guard<std::mutex> lock(m_Lock);
	return m_Status;
}

void Fetcher::SetStatus(const std::string &status)
{
	std::lock_guard<std::mutex> lock(m_Lock);
	m_Status = status;
}

bool Fetcher::Finished(bool &ok, std::string &error)
{
	if (!m_Done)
		return false;
	m_Done = false;
	std::lock_guard<std::mutex> lock(m_Lock);
	ok = m_Ok;
	error = m_Error;
	return true;
}

void Fetcher::Run(Engine engine, std::wstring cache, std::string token, bool configs)
{
	const auto fail = [&](const std::string &error) {
		{
			std::lock_guard<std::mutex> lock(m_Lock);
			m_Error = error;
			m_Ok = false;
		}
		m_Busy = false;
		m_Done = true;
	};
	const auto refused = [](int status, const std::string &body) {
		if (status == 403 || status == 429)
			return std::string("GitHub refused: the limit of requests without a token is reached (60 an hour). Wait or set a GitHub token.");
		if (status == 404)
			return std::string("The repository or its branch is not found on GitHub.");
		if (status == 401)
			return std::string("The GitHub token is not accepted.");
		return "GitHub answered " + std::to_string(status) + ": " + body.substr(0, 200);
	};

	Http http;
	const std::string repo = engine.repo, ref = engine.ref;
	// ---- 1. the files of the folders
	struct Entry
	{
		std::string path;
		bool wanted = false;
	};
	std::vector<std::string> all; // every source file of the folders
	m_Total = int(engine.folders.size()) + 1;
	for (const char *folder : engine.folders)
	{
		if (m_Cancel)
			return fail("Canceled");
		SetStatus(std::string("Reading the list of ") + folder + "...");
		std::string body;
		int status = 0;
		const std::string path = "/repos/" + repo + "/git/trees/" + Encode(ref + ":" + folder) + "?recursive=1";
		if (!http.Get(L"api.github.com", path, token, body, status))
			return fail("No connection to GitHub. Check the internet connection.");
		if (status == 404)
			continue; // a folder of another version of the engine
		if (status != 200)
			return fail(refused(status, body));
		for (size_t at = body.find("\"path\""); at != std::string::npos; at = body.find("\"path\"", at + 6))
		{
			const size_t end = body.find('}', at);
			const std::string p = JsonField(body, at, end, "path");
			const std::string type = JsonField(body, at, end, "type");
			if (type == "blob" && Source(p))
				all.push_back(std::string(folder) + "/" + p);
		}
		++m_Steps;
	}
	if (all.empty())
		return fail("No sources were found in the repository.");

	// ---- 2. the files with exports and their headers
	std::unordered_map<std::string, std::vector<size_t>> byName; // lowercase base name -> files
	std::set<std::string> pathSet;
	for (size_t i = 0; i < all.size(); ++i)
	{
		byName[Lower(BaseName(all[i]))].push_back(i);
		pathSet.insert(Lower(all[i]));
	}
	std::vector<std::string> wanted;
	std::set<std::string> taken;
	const auto take = [&](const std::string &p) {
		if (taken.insert(Lower(p)).second)
			wanted.push_back(p);
	};
	if (configs)
		wanted = all; // the parameters are read anywhere in the code
	for (const std::string &p : configs ? std::vector<std::string>() : all)
	{
		const std::string name = Lower(BaseName(p));
		if (name.find("script") == std::string::npos && name.find("luabind") == std::string::npos)
			continue;
		take(p);
		// level_script.cpp -> level.h beside it
		const size_t dot = name.find_last_of('.');
		std::string stem = p.substr(0, p.size() - (name.size() - dot));
		for (const char *suffix : {"_script", "script", "_Script"})
		{
			const size_t n = strlen(suffix);
			if (stem.size() > n && Lower(stem.substr(stem.size() - n)) == Lower(suffix))
			{
				const std::string header = stem.substr(0, stem.size() - n) + ".h";
				if (pathSet.count(Lower(header)))
				{
					for (size_t index : byName[Lower(BaseName(header))])
						if (Lower(all[index]) == Lower(header))
							take(all[index]);
				}
				break;
			}
		}
	}

	std::vector<SourceFile> files;
	std::mutex filesLock;
	const auto download = [&](const std::vector<std::string> &list) -> bool {
		std::atomic<size_t> next{0};
		std::atomic<bool> broken{false};
		const auto worker = [&]() {
			Http local;
			for (;;)
			{
				const size_t i = next++;
				if (i >= list.size() || m_Cancel || broken)
					return;
				std::string body;
				int status = 0;
				bool got = false;
				for (int attempt = 0; attempt < 3 && !got; ++attempt)
					got = local.Get(L"raw.githubusercontent.com", "/" + repo + "/" + Encode(ref) + "/" + Encode(list[i]), std::string(), body, status) && status == 200;
				if (!got)
				{
					if (status == 0)
						broken = true;
					++m_Steps;
					continue;
				}
				{
					std::lock_guard<std::mutex> lock(filesLock);
					files.push_back({list[i], ToUtf8(body)});
				}
				++m_Steps;
				if ((m_Steps & 7) == 0)
					SetStatus("Downloading the sources: " + std::to_string(int(m_Steps)) + " of " + std::to_string(int(m_Total)) + " files");
			}
		};
		std::vector<std::thread> threads;
		for (int k = 0; k < (configs ? 16 : 8); ++k)
			threads.emplace_back(worker);
		for (std::thread &t : threads)
			t.join();
		return !broken;
	};

	m_Steps = 0;
	m_Total = int(wanted.size()) + 1;
	SetStatus("Downloading the sources...");
	if (!download(wanted))
		return fail("The connection to GitHub was lost.");
	if (m_Cancel)
		return fail("Canceled");
	if (configs)
	{
		SetStatus("Reading what the engine takes from the configs...");
		std::sort(files.begin(), files.end(), [](const SourceFile &a, const SourceFile &b) { return a.path < b.path; });
		ConfigApi::Api api;
		ConfigApi::Parse(files, api);
		api.engine = engine.id;
		api.repo = repo;
		api.ref = ref;
		char date[32];
		const time_t now = time(nullptr);
		tm local;
		localtime_s(&local, &now);
		strftime(date, sizeof(date), "%Y-%m-%d %H:%M", &local);
		api.fetched = date;
		if (api.Empty())
			return fail("No classes of objects were found in the sources.");
		if (!ConfigApi::Save(api, cache))
			return fail("The classes can't be saved to the cache.");
		{
			std::lock_guard<std::mutex> lock(m_Lock);
			m_Ok = true;
			m_Status = "Done";
		}
		m_Steps = m_Total.load();
		m_Busy = false;
		m_Done = true;
		return;
	}

	// ---- 3. headers of the classes the exports bind
	std::vector<std::string> more;
	for (const std::string &header : WantedHeaders(files))
	{
		auto found = byName.find(header);
		if (found == byName.end())
			continue;
		for (size_t index : found->second)
			if (taken.insert(Lower(all[index])).second)
				more.push_back(all[index]);
	}
	if (more.size() > 600)
		more.resize(600);
	if (!more.empty())
	{
		m_Steps = 0;
		m_Total = int(more.size()) + 1;
		SetStatus("Downloading the declarations of the classes...");
		if (!download(more))
			return fail("The connection to GitHub was lost.");
	}
	if (m_Cancel)
		return fail("Canceled");

	// ---- 4. the API
	SetStatus("Reading the API...");
	std::sort(files.begin(), files.end(), [](const SourceFile &a, const SourceFile &b) { return a.path < b.path; });
	Api api;
	Parse(files, api);
	api.engine = engine.id;
	api.repo = repo;
	api.ref = ref;
	char date[32];
	const time_t now = time(nullptr);
	tm local;
	localtime_s(&local, &now);
	strftime(date, sizeof(date), "%Y-%m-%d %H:%M", &local);
	api.fetched = date;
	if (api.Empty())
		return fail("No Lua exports were found in the sources.");
	if (!Save(api, cache))
		return fail("The API can't be saved to the cache.");
	{
		std::lock_guard<std::mutex> lock(m_Lock);
		m_Ok = true;
		m_Status = "Done";
	}
	m_Steps = m_Total.load();
	m_Busy = false;
	m_Done = true;
}
} // namespace ScriptApi
