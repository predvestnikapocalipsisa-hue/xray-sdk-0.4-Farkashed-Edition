#pragma once
// A local language model (Ollama, http://127.0.0.1:11434) that suggests how to make a script faster.
// Free, offline, nothing leaves the computer. All the work is on a thread: the UI reads the state every frame.
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace AiAssist
{
class Client
{
public:
	enum EState
	{
		kUnknown,  // not asked yet
		kProbing,  // asking the server
		kNoServer, // Ollama is not running or not installed
		kReady	   // the server answers: Models() is the list
	};
	enum EJob
	{
		kNone,
		kAsk,
		kPull
	};

	~Client();

	// Asks the server what models it has
	void Probe();
	EState State() const { return m_State; }
	std::vector<std::string> Models() const;
	bool HasModel(const std::string &model) const;

	// A question: the answer comes in parts, Text() grows
	void Ask(const std::string &model, const std::string &system, const std::string &user);
	// Downloads a model; Progress() says how far
	void Pull(const std::string &model);
	void Cancel();

	bool Busy() const { return m_Busy; }
	EJob Job() const { return m_Job; }
	std::string Text() const;
	std::string Error() const;
	std::string Progress(float &fraction) const;
	// Grows with every change of the text
	unsigned Version() const { return m_Version; }
	void Clear();

private:
	void Start(EJob job, std::string body);
	void Run(EJob job, std::string body);
	void RunProbe();
	void Append(const std::string &text);
	void SetError(const std::string &error);

	std::thread m_Thread, m_ProbeThread;
	std::atomic<bool> m_Busy{false}, m_Cancel{false}, m_Probing{false};
	std::atomic<EState> m_State{kUnknown};
	std::atomic<EJob> m_Job{kNone};
	std::atomic<unsigned> m_Version{0};
	mutable std::mutex m_Lock;
	std::vector<std::string> m_Models;
	std::string m_Text, m_Error, m_Status;
	float m_Fraction = 0.f;
	void *m_Request = nullptr; // closed by Cancel to break a long read
};

// "a\"b" for a JSON string
std::string JsonEscape(const std::string &text);
// The first ```code``` block of an answer, empty when there is none
std::string FirstCodeBlock(const std::string &answer);
} // namespace AiAssist
