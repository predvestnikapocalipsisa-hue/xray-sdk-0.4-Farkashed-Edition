#define NOMINMAX
#include "AiAssist.h"
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <cstdlib>
#include <functional>

#pragma comment(lib, "winhttp.lib")

namespace AiAssist
{
namespace
{
const wchar_t *const kHost = L"127.0.0.1";
const INTERNET_PORT kPort = 11434;

void AppendUtf8(std::string &out, unsigned cp)
{
	if (cp < 0x80)
		out += char(cp);
	else if (cp < 0x800)
	{
		out += char(0xC0 | (cp >> 6));
		out += char(0x80 | (cp & 0x3F));
	}
	else if (cp < 0x10000)
	{
		out += char(0xE0 | (cp >> 12));
		out += char(0x80 | ((cp >> 6) & 0x3F));
		out += char(0x80 | (cp & 0x3F));
	}
	else
	{
		out += char(0xF0 | (cp >> 18));
		out += char(0x80 | ((cp >> 12) & 0x3F));
		out += char(0x80 | ((cp >> 6) & 0x3F));
		out += char(0x80 | (cp & 0x3F));
	}
}

unsigned Hex4(const std::string &s, size_t i)
{
	unsigned v = 0;
	for (size_t k = i; k < i + 4 && k < s.size(); ++k)
	{
		const char c = s[k];
		v <<= 4;
		if (c >= '0' && c <= '9')
			v |= unsigned(c - '0');
		else if (c >= 'a' && c <= 'f')
			v |= unsigned(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			v |= unsigned(c - 'A' + 10);
	}
	return v;
}

// The value of "key": "..." after from; i: where the search goes on
bool JsonString(const std::string &json, const char *key, std::string &out, size_t &i)
{
	const std::string quoted = std::string("\"") + key + "\"";
	for (;;)
	{
		const size_t at = json.find(quoted, i);
		if (at == std::string::npos)
			return false;
		size_t k = at + quoted.size();
		while (k < json.size() && (json[k] == ' ' || json[k] == '\t'))
			++k;
		if (k >= json.size() || json[k] != ':')
		{
			i = at + 1;
			continue;
		}
		++k;
		while (k < json.size() && (json[k] == ' ' || json[k] == '\t'))
			++k;
		if (k >= json.size() || json[k] != '"')
		{
			i = at + 1;
			continue;
		}
		++k;
		out.clear();
		while (k < json.size() && json[k] != '"')
		{
			char c = json[k++];
			if (c != '\\' || k >= json.size())
			{
				out += c;
				continue;
			}
			c = json[k++];
			switch (c)
			{
			case 'n': out += '\n'; break;
			case 't': out += '\t'; break;
			case 'r': out += '\r'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'u':
			{
				unsigned cp = Hex4(json, k);
				k += 4;
				if (cp >= 0xD800 && cp < 0xDC00 && k + 6 <= json.size() && json[k] == '\\' && json[k + 1] == 'u')
				{
					const unsigned low = Hex4(json, k + 2);
					if (low >= 0xDC00 && low < 0xE000)
					{
						cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
						k += 6;
					}
				}
				AppendUtf8(out, cp);
				break;
			}
			default: out += c; break;
			}
		}
		i = k + 1;
		return true;
	}
}

bool JsonString(const std::string &json, const char *key, std::string &out)
{
	size_t i = 0;
	return JsonString(json, key, out, i);
}

double JsonNumber(const std::string &json, const char *key, double fallback)
{
	const std::string quoted = std::string("\"") + key + "\"";
	const size_t at = json.find(quoted);
	if (at == std::string::npos)
		return fallback;
	size_t k = at + quoted.size();
	while (k < json.size() && (json[k] == ' ' || json[k] == ':'))
		++k;
	if (k >= json.size() || !(json[k] == '-' || (json[k] >= '0' && json[k] <= '9')))
		return fallback;
	return atof(json.c_str() + k);
}

std::wstring Wide(const std::string &s)
{
	if (s.empty())
		return std::wstring();
	const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
	std::wstring w(size_t(n), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
	return w;
}

struct Http
{
	HINTERNET session = nullptr, connect = nullptr, request = nullptr;
	~Http()
	{
		if (request)
			WinHttpCloseHandle(request);
		if (connect)
			WinHttpCloseHandle(connect);
		if (session)
			WinHttpCloseHandle(session);
	}
};

// A request to the server; onLine gets every line of the answer (the server streams JSON lines).
// request: where the handle is kept for Cancel. False with the error when the server can't be reached.
bool Request(const wchar_t *method, const std::string &path, const std::string &body, int receiveTimeout,
	const std::function<bool(const std::string &)> &onLine, std::string &error, std::mutex *lock = nullptr, void **request = nullptr)
{
	Http h;
	h.session = WinHttpOpen(L"XRaySDK-ScriptEditor/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!h.session)
	{
		error = "WinHTTP is not available";
		return false;
	}
	WinHttpSetTimeouts(h.session, 2000, 2000, 30000, receiveTimeout);
	h.connect = WinHttpConnect(h.session, kHost, kPort, 0);
	if (!h.connect)
	{
		error = "Can't connect to Ollama";
		return false;
	}
	h.request = WinHttpOpenRequest(h.connect, method, Wide(path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
	if (!h.request)
	{
		error = "Can't connect to Ollama";
		return false;
	}
	if (lock && request)
	{
		std::lock_guard<std::mutex> guard(*lock);
		*request = h.request;
	}
	// Cancel closes the handle itself: then it is not closed twice
	struct Forget
	{
		std::mutex *lock;
		void **request;
		Http *http;
		~Forget()
		{
			if (lock && request)
			{
				std::lock_guard<std::mutex> guard(*lock);
				if (!*request)
					http->request = nullptr;
				*request = nullptr;
			}
		}
	} forget{lock, request, &h};

	const wchar_t *headers = L"Content-Type: application/json\r\n";
	if (!WinHttpSendRequest(h.request, body.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers, body.empty() ? 0 : DWORD(-1L),
			body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(), DWORD(body.size()), DWORD(body.size()), 0) ||
		!WinHttpReceiveResponse(h.request, nullptr))
	{
		const DWORD code = GetLastError();
		error = code == ERROR_WINHTTP_OPERATION_CANCELLED ? "Canceled" : code == ERROR_WINHTTP_TIMEOUT ? "Ollama does not answer" : "Ollama is not running";
		return false;
	}
	DWORD status = 0, size = sizeof(status);
	WinHttpQueryHeaders(h.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);

	std::string pending, all;
	for (;;)
	{
		DWORD available = 0;
		if (!WinHttpQueryDataAvailable(h.request, &available))
		{
			const DWORD code = GetLastError();
			error = code == ERROR_WINHTTP_OPERATION_CANCELLED || code == ERROR_INVALID_HANDLE ? "Canceled" : "The answer broke off";
			return false;
		}
		if (!available)
			break;
		std::string chunk(available, '\0');
		DWORD read = 0;
		if (!WinHttpReadData(h.request, &chunk[0], available, &read))
		{
			error = "Canceled";
			return false;
		}
		chunk.resize(read);
		pending += chunk;
		size_t nl;
		while ((nl = pending.find('\n')) != std::string::npos)
		{
			std::string line = pending.substr(0, nl);
			pending.erase(0, nl + 1);
			if (status >= 400)
				all += line;
			else if (!line.empty() && !onLine(line))
				return true;
		}
	}
	if (!pending.empty())
	{
		if (status >= 400)
			all += pending;
		else
			onLine(pending);
	}
	if (status >= 400)
	{
		std::string message;
		error = JsonString(all, "error", message) ? message : "Ollama answered " + std::to_string(status);
		return false;
	}
	return true;
}
} // namespace

std::string JsonEscape(const std::string &text)
{
	std::string out;
	out.reserve(text.size() + 16);
	for (const char ch : text)
	{
		const unsigned char c = (unsigned char)ch;
		switch (c)
		{
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20)
			{
				char buffer[8];
				sprintf_s(buffer, "\\u%04x", c);
				out += buffer;
			}
			else
				out += ch;
		}
	}
	return out;
}

std::string FirstCodeBlock(const std::string &answer)
{
	const size_t open = answer.find("```");
	if (open == std::string::npos)
		return std::string();
	const size_t start = answer.find('\n', open);
	if (start == std::string::npos)
		return std::string();
	const size_t close = answer.find("```", start + 1);
	if (close == std::string::npos)
		return std::string();
	std::string code = answer.substr(start + 1, close - start - 1);
	while (!code.empty() && (code.back() == '\n' || code.back() == '\r' || code.back() == ' '))
		code.pop_back();
	return code;
}

Client::~Client()
{
	Cancel();
	if (m_Thread.joinable())
		m_Thread.join();
	if (m_ProbeThread.joinable())
		m_ProbeThread.join();
}

void Client::Probe()
{
	if (m_Probing)
		return;
	if (m_ProbeThread.joinable())
		m_ProbeThread.join();
	m_Probing = true;
	if (m_State != kReady)
		m_State = kProbing;
	m_ProbeThread = std::thread([this] { RunProbe(); });
}

void Client::RunProbe()
{
	std::vector<std::string> models;
	std::string error, all;
	const bool ok = Request(L"GET", "/api/tags", std::string(), 5000, [&](const std::string &line) {
		all += line;
		return true;
	}, error);
	if (ok)
	{
		size_t i = 0;
		std::string name;
		while (JsonString(all, "name", name, i))
			models.push_back(name);
		std::sort(models.begin(), models.end());
		models.erase(std::unique(models.begin(), models.end()), models.end());
	}
	{
		std::lock_guard<std::mutex> guard(m_Lock);
		m_Models = models;
	}
	m_State = ok ? kReady : kNoServer;
	++m_Version;
	m_Probing = false;
}

std::vector<std::string> Client::Models() const
{
	std::lock_guard<std::mutex> guard(m_Lock);
	return m_Models;
}

bool Client::HasModel(const std::string &model) const
{
	std::lock_guard<std::mutex> guard(m_Lock);
	for (const std::string &m : m_Models)
		if (m == model || (model.find(':') == std::string::npos && m == model + ":latest"))
			return true;
	return false;
}

void Client::Ask(const std::string &model, const std::string &system, const std::string &user)
{
	std::string body = "{\"model\":\"" + JsonEscape(model) + "\",\"stream\":true,\"options\":{\"temperature\":0.2,\"num_ctx\":8192},";
	body += "\"messages\":[{\"role\":\"system\",\"content\":\"" + JsonEscape(system) + "\"},";
	body += "{\"role\":\"user\",\"content\":\"" + JsonEscape(user) + "\"}]}";
	Start(kAsk, std::move(body));
}

void Client::Pull(const std::string &model)
{
	Start(kPull, "{\"model\":\"" + JsonEscape(model) + "\",\"stream\":true}");
}

void Client::Start(EJob job, std::string body)
{
	Cancel();
	if (m_Thread.joinable())
		m_Thread.join();
	{
		std::lock_guard<std::mutex> guard(m_Lock);
		m_Text.clear();
		m_Error.clear();
		m_Status.clear();
		m_Fraction = 0.f;
	}
	m_Cancel = false;
	m_Busy = true;
	m_Job = job;
	++m_Version;
	m_Thread = std::thread([this, job, body] { Run(job, body); });
}

void Client::Run(EJob job, std::string body)
{
	std::string error;
	bool failed = false;
	const bool ok = Request(L"POST", job == kAsk ? "/api/chat" : "/api/pull", body, 600000,
		[&](const std::string &line) {
			if (m_Cancel)
				return false;
			std::string value;
			if (JsonString(line, "error", value))
			{
				error = value;
				failed = true;
				return false;
			}
			if (job == kAsk)
			{
				if (JsonString(line, "content", value) && !value.empty())
					Append(value);
			}
			else
			{
				std::string status;
				JsonString(line, "status", status);
				const double total = JsonNumber(line, "total", 0), done = JsonNumber(line, "completed", 0);
				std::lock_guard<std::mutex> guard(m_Lock);
				m_Status = status;
				if (total > 0)
					m_Fraction = float(done / total);
				++m_Version;
			}
			return true;
		},
		error, &m_Lock, &m_Request);
	if ((!ok || failed) && !m_Cancel)
		SetError(error.empty() ? "Ollama did not answer" : error);
	m_Busy = false;
	++m_Version;
	if (job == kPull && ok && !failed)
		Probe();
}

void Client::Cancel()
{
	m_Cancel = true;
	std::lock_guard<std::mutex> guard(m_Lock);
	if (m_Request)
	{
		WinHttpCloseHandle(HINTERNET(m_Request));
		m_Request = nullptr;
	}
}

void Client::Clear()
{
	if (m_Busy)
		return;
	std::lock_guard<std::mutex> guard(m_Lock);
	m_Text.clear();
	m_Error.clear();
	m_Job = kNone;
	++m_Version;
}

void Client::Append(const std::string &text)
{
	std::lock_guard<std::mutex> guard(m_Lock);
	m_Text += text;
	++m_Version;
}

void Client::SetError(const std::string &error)
{
	std::lock_guard<std::mutex> guard(m_Lock);
	m_Error = error;
}

std::string Client::Text() const
{
	std::lock_guard<std::mutex> guard(m_Lock);
	return m_Text;
}

std::string Client::Error() const
{
	std::lock_guard<std::mutex> guard(m_Lock);
	return m_Error;
}

std::string Client::Progress(float &fraction) const
{
	std::lock_guard<std::mutex> guard(m_Lock);
	fraction = m_Fraction;
	return m_Status;
}
} // namespace AiAssist
