#pragma once
// Downloading the sources of an engine from GitHub and reading its API in the background
#include "ScriptApi.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace ScriptApi
{
class Fetcher
{
public:
	~Fetcher();

	// cache: the file the API is saved to; token: GitHub token, may be empty (60 requests an hour without it)
	// configs: what the engine reads from the configs (ConfigApi) instead of the Lua API
	void Start(const Engine &engine, const std::wstring &cache, const std::string &token, bool configs = false);
	void Cancel();
	bool Busy() const { return m_Busy; }
	float Progress() const; // 0..1
	std::string Status() const;
	const std::string &EngineId() const { return m_EngineId; }

	// After the end: true once, with the API or the error
	bool Finished(bool &ok, std::string &error);

private:
	void Run(Engine engine, std::wstring cache, std::string token, bool configs);
	void SetStatus(const std::string &status);

	std::thread m_Thread;
	std::atomic<bool> m_Busy{false}, m_Cancel{false}, m_Done{false};
	std::atomic<int> m_Steps{0}, m_Total{1};
	mutable std::mutex m_Lock;
	std::string m_Status, m_Error, m_EngineId;
	bool m_Ok = false;
};

// UTF-8 as it is, anything else is taken for Windows-1251
std::string ToUtf8(const std::string &text, bool *wasUtf8 = nullptr);
std::string FromUtf8ToAnsi(const std::string &text);
} // namespace ScriptApi
