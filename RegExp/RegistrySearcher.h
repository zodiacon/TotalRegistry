#pragma once

#include "FindOptions.h"
#include <wil\resource.h>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <vector>

using RegistrySearcherCallback = std::function<void(PCWSTR, PCWSTR, PCWSTR)>;

struct RegistrySearcher {
	// a search still running is cancelled, and makes no more callbacks
	~RegistrySearcher();

	void SetStartKey(PCWSTR startKey);
	void SetOptions(FindOptions options);
	void SetText(PCWSTR text);
	// threads reading the Registry besides the one reporting results (-1, the default: as many as help, up to 4)
	void SetThreads(int threads);

	// with pauseOnResult, the search waits for Continue after each result
	bool Find(RegistrySearcherCallback callback, bool pauseOnResult = true);

	bool Cancel();
	bool Continue();

	// true if a search is waiting to continue, and the text and options have not changed since it started
	bool CanContinue() const;
	bool IsRunning() const;
	bool IsCancelled() const;
	bool WaitForCompletion(DWORD timeout = INFINITE);

	// upper case, the same way for the text searched for and the text searched (all letters, not only ASCII)
	static void ToUpper(PCWSTR text, size_t length, std::vector<WCHAR>& result);
	// keys a search with FindOptions::SkipDuplicates leaves out, as they are found elsewhere too
	static std::vector<CString> GetDuplicateKeys();

private:
	struct Result {
		CString Name, Data;
		bool HasData{ false };
	};

	//
	// a key read by the search: its matching values, and its subkeys in order (each with whether its name matches)
	// results are reported in the order a single thread walking the tree would find them, while several threads read keys
	//
	struct KeyHandle {
		KeyHandle(HKEY h, bool owns) : hKey(h), Owns(owns) {}
		~KeyHandle() {
			if (Owns)
				::RegCloseKey(hKey);
		}
		HKEY const hKey;
		bool const Owns;
	};

	struct Node {
		CString Path;
		CString Name;
		// a key is opened when it's read, through its parent's handle, which stays open until all its subkeys are
		std::shared_ptr<KeyHandle> Parent;
		std::shared_ptr<KeyHandle> Key;	// a search's start key is open already
		enum class State { Waiting, Reading, Read };
		// Results and Children are written by the thread that moves it to Reading, and read once it's Read
		std::atomic<State> State{ State::Waiting };
		std::vector<Result> Results;
		struct Child {
			std::shared_ptr<Node> Node;
			bool NameMatches;
		};
		std::vector<Child> Children;
	};

	//
	// the state of a single search, shared with its threads
	// a new search gets a new instance, so a previous thread that is still winding down never sees it
	//
	struct Search {
		CString RawText;
		CString Text;	// upper-cased unless MatchCase
		CString StartKey;
		FindOptions Options{ FindOptions::None };
		RegistrySearcherCallback Callback;
		wil::unique_handle hCancelEvent, hContinueEvent, hDoneEvent;
		std::atomic<bool> Running{ true };
		std::atomic<bool> Cancelled{ false };
		std::atomic<bool> Abandoned{ false };	// replaced by a newer search or the searcher is gone, no more callbacks
		bool PauseOnResult{ true };
		int Threads{ 0 };
		std::vector<CString> Skip;	// full paths of keys not searched

		// keys waiting to be read by the worker threads, the first to report on top (some may be read already, by the reporting thread)
		std::mutex Lock;
		std::condition_variable WorkAvailable;	// for the workers
		std::condition_variable KeyRead;	// for the reporting thread, waiting for a worker to finish the key to report next
		std::vector<std::weak_ptr<Node>> Stack;
		int IdleWorkers{ 0 };
		bool ReporterWaiting{ false };
		std::atomic<bool> Stopping{ false };
		// keys read and not reported yet: workers stop reading ahead at a limit
		std::atomic<size_t> ReadAhead{ 0 };
	};

	static DWORD DoSearch(Search& search);
	static void SearchKey(Search& search, HKEY hKey, CString const& path);
	static void ReadKey(Search& search, Node& node);
	static bool Report(Search& search, std::shared_ptr<Node> const& node);
	static void Worker(Search& search);
	static void Finish(Search& search, Node& node);
	static void Stop(Search& search);
	static bool Notify(Search& search, PCWSTR path, PCWSTR name, PCWSTR data);
	static bool Matches(Search const& search, PCWSTR text, size_t length);
	static bool Matches(Search const& search, PCWSTR text) {
		return Matches(search, text, wcslen(text));
	}

	std::shared_ptr<Search> GetSearch() const;

	mutable std::mutex m_Lock;
	std::shared_ptr<Search> m_Search;
	wil::unique_handle m_hThread;
	FindOptions m_Options{ FindOptions::None };
	CString m_SearchText;
	CString m_StartKey;
	int m_Threads{ -1 };
};
