#include "pch.h"
#include "RegistrySearcher.h"
#include "Registry.h"
#include <sddl.h>

namespace {
	// keys read but not reported yet, at most: while a search waits for Find Next, the threads stop there
	constexpr size_t MaxReadAhead = 10000;
	// more threads than this don't make reading the Registry faster
	constexpr int MaxThreads = 4;

	bool IsString(DWORD type) {
		return type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ;
	}

	bool IsSkipped(std::vector<CString> const& skip, CString const& path) {
		for (auto& s : skip)
			if (s.GetLength() == path.GetLength() && s.CompareNoCase(path) == 0)
				return true;
		return false;
	}
}

void RegistrySearcher::SetStartKey(PCWSTR startKey) {
	std::lock_guard locker(m_Lock);
	m_StartKey = startKey;
}

void RegistrySearcher::SetOptions(FindOptions options) {
	std::lock_guard locker(m_Lock);
	m_Options = options;
}

void RegistrySearcher::SetText(PCWSTR text) {
	std::lock_guard locker(m_Lock);
	m_SearchText = text;
}

void RegistrySearcher::SetThreads(int threads) {
	std::lock_guard locker(m_Lock);
	m_Threads = threads;
}

void RegistrySearcher::Stop(Search& search) {
	search.Cancelled = true;
	::SetEvent(search.hCancelEvent.get());
	{
		std::lock_guard locker(search.Lock);
		search.Stopping = true;
	}
	search.WorkAvailable.notify_all();
	search.KeyRead.notify_all();
}

RegistrySearcher::~RegistrySearcher() {
	std::lock_guard locker(m_Lock);
	if (m_Search) {
		m_Search->Abandoned = true;
		Stop(*m_Search);
	}
}

void RegistrySearcher::ToUpper(PCWSTR text, size_t length, std::vector<WCHAR>& result) {
	if (result.size() < length + 1)
		result.resize(length + 1);
	// most text is ASCII, which is quick to do here
	bool ascii = true;
	for (size_t i = 0; i < length; i++) {
		auto ch = text[i];
		if (ch >= 0x80) {
			ascii = false;
			break;
		}
		result[i] = ch >= L'a' && ch <= L'z' ? WCHAR(ch - (L'a' - L'A')) : ch;
	}
	if (!ascii) {
		// all letters, unlike the C runtime's upper case (only ASCII letters in the default locale)
		auto chars = ::LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, text, (int)length, result.data(), (int)length, nullptr, nullptr, 0);
		if (chars != (int)length)
			std::copy(text, text + length, result.begin());
	}
	result[length] = 0;
}

std::vector<CString> RegistrySearcher::GetDuplicateKeys() {
	// links (and views) are left out, their targets searched; except for CurrentControlSet, the name people know
	std::vector<CString> keys{
		// a merged view of HKLM\SOFTWARE\Classes and HKCU\Software\Classes
		L"HKEY_CLASSES_ROOT",
		// a link to HKLM\SYSTEM\CurrentControlSet\Hardware Profiles\Current, itself a link to Hardware Profiles\0001 (or the current profile)
		L"HKEY_CURRENT_CONFIG",
		L"HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Hardware Profiles\\Current",
		// a link to HKLM\SOFTWARE\Classes\Wow6432Node
		L"HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Classes",
		// a link to HKEY_USERS\.DEFAULT
		L"HKEY_USERS\\S-1-5-18",
	};

	// HKEY_CURRENT_USER and HKEY_CURRENT_USER\Software\Classes
	wil::unique_handle hToken;
	if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, hToken.addressof())) {
		BYTE buffer[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)];
		DWORD len;
		if (::GetTokenInformation(hToken.get(), TokenUser, buffer, sizeof(buffer), &len)) {
			PWSTR sid;
			if (::ConvertSidToStringSid(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &sid)) {
				keys.push_back(CString(L"HKEY_USERS\\") + sid);
				keys.push_back(CString(L"HKEY_USERS\\") + sid + L"_Classes");
				::LocalFree(sid);
			}
		}
	}

	// the control set HKLM\SYSTEM\CurrentControlSet links to
	CRegKey key;
	DWORD current = 0;
	if (ERROR_SUCCESS == key.Open(HKEY_LOCAL_MACHINE, L"SYSTEM\\Select", KEY_QUERY_VALUE) && ERROR_SUCCESS == key.QueryDWORDValue(L"Current", current) && current) {
		CString path;
		path.Format(L"HKEY_LOCAL_MACHINE\\SYSTEM\\ControlSet%03u", current);
		keys.push_back(path);
	}
	return keys;
}

bool RegistrySearcher::Find(RegistrySearcherCallback callback, bool pauseOnResult) {
	ATLASSERT(callback);
	auto search = std::make_shared<Search>();
	search->PauseOnResult = pauseOnResult;
	int threads;
	{
		std::lock_guard locker(m_Lock);
		search->RawText = m_SearchText;
		search->Options = m_Options;
		search->StartKey = m_StartKey;
		threads = m_Threads;
	}
	search->Threads = threads >= 0 ? threads : std::clamp((int)std::thread::hardware_concurrency() - 1, 1, MaxThreads);
	search->Text = search->RawText;
	if ((search->Options & FindOptions::MatchCase) == FindOptions::None) {
		std::vector<WCHAR> upper;
		ToUpper(search->RawText, search->RawText.GetLength(), upper);
		search->Text = upper.data();
	}
	// only when searching the whole Registry: a selected key is searched in full
	if ((search->Options & (FindOptions::SkipDuplicates | FindOptions::SearchSelected)) == FindOptions::SkipDuplicates)
		search->Skip = GetDuplicateKeys();
	search->Callback = callback;
	search->hCancelEvent.reset(::CreateEvent(nullptr, TRUE, FALSE, nullptr));
	search->hContinueEvent.reset(::CreateEvent(nullptr, FALSE, FALSE, nullptr));
	search->hDoneEvent.reset(::CreateEvent(nullptr, TRUE, FALSE, nullptr));
	if (!search->hCancelEvent || !search->hContinueEvent || !search->hDoneEvent)
		return false;

	{
		std::lock_guard locker(m_Lock);
		if (m_Search) {
			// a previous search may still be running or waiting to continue
			m_Search->Abandoned = true;
			Stop(*m_Search);
		}
		m_Search = search;
	}

	// the thread owns a reference to its search
	auto param = new std::shared_ptr<Search>(search);
	auto hThread = ::CreateThread(nullptr, 0, [](auto p) -> DWORD {
		std::unique_ptr<std::shared_ptr<Search>> search(static_cast<std::shared_ptr<Search>*>(p));
		return DoSearch(**search);
		}, param, 0, nullptr);
	if (!hThread) {
		delete param;
		search->Running = false;
		return false;
	}
	m_hThread.reset(hThread);
	::SetThreadPriority(hThread, THREAD_PRIORITY_LOWEST);

	return true;
}

bool RegistrySearcher::Cancel() {
	auto search = GetSearch();
	if (search && search->Running && !search->Cancelled) {
		Stop(*search);
		return true;
	}
	return false;
}

bool RegistrySearcher::Continue() {
	if (IsRunning()) {
		::SetEvent(GetSearch()->hContinueEvent.get());
		return true;
	}
	return false;
}

bool RegistrySearcher::CanContinue() const {
	auto search = GetSearch();
	if (!search || !search->Running || search->Cancelled)
		return false;

	std::lock_guard locker(m_Lock);
	return search->RawText == m_SearchText && search->Options == m_Options;
}

bool RegistrySearcher::IsRunning() const {
	auto search = GetSearch();
	return search && search->Running && !search->Cancelled;
}

bool RegistrySearcher::IsCancelled() const {
	auto search = GetSearch();
	return search && search->Cancelled;
}

bool RegistrySearcher::WaitForCompletion(DWORD timeout) {
	auto search = GetSearch();
	return !search || WAIT_OBJECT_0 == ::WaitForSingleObject(search->hDoneEvent.get(), timeout);
}

std::shared_ptr<RegistrySearcher::Search> RegistrySearcher::GetSearch() const {
	std::lock_guard locker(m_Lock);
	return m_Search;
}

bool RegistrySearcher::Matches(Search const& search, PCWSTR text, size_t length) {
	auto len = (size_t)search.Text.GetLength();
	if (len == 0 || length < len)
		return false;

	std::wstring_view view(text, length);
	if ((search.Options & FindOptions::MatchCase) == FindOptions::None) {
		thread_local std::vector<WCHAR> upper;
		ToUpper(text, length, upper);
		view = std::wstring_view(upper.data(), length);
	}
	std::wstring_view what((PCWSTR)search.Text, len);
	bool wholeWords = (search.Options & FindOptions::MatchWholeWords) == FindOptions::MatchWholeWords;

	auto isWordChar = [](WCHAR ch) {
		return ch == L'_' || ::IsCharAlphaNumeric(ch);
	};

	for (auto n = view.find(what); n != view.npos; n = view.find(what, n + 1)) {
		if (!wholeWords)
			return true;

		auto end = n + len;
		if ((n == 0 || !isWordChar(view[n - 1])) && (end == view.size() || !isWordChar(view[end])))
			return true;
	}
	return false;
}

void RegistrySearcher::ReadKey(Search& search, Node& node) {
	if (!node.Key) {
		HKEY h;
		if (ERROR_SUCCESS == ::RegOpenKeyEx(node.Parent->hKey, node.Name, 0, KEY_READ, &h))
			node.Key = std::make_shared<KeyHandle>(h, true);
		// the parent closes once all its subkeys are open
		node.Parent.reset();
		if (!node.Key)
			// nothing to read in it (its name was matched already)
			return;
	}
	auto hKey = node.Key->hKey;
	bool searchValues = (search.Options & FindOptions::SearchValues) == FindOptions::SearchValues;
	bool searchKeys = (search.Options & FindOptions::SearchKeys) == FindOptions::SearchKeys;
	bool searchData = (search.Options & FindOptions::SearchData) == FindOptions::SearchData;

	// value names can be up to 16383 characters; key names up to 255
	thread_local auto name = std::make_unique<WCHAR[]>(16384);
	if (searchValues || searchData) {
		for (DWORD i = 0; !search.Cancelled; i++) {
			DWORD nameLen = 16384, type, size = 0;
			if (ERROR_SUCCESS != ::RegEnumValue(hKey, i, name.get(), &nameLen, nullptr, &type, nullptr, &size))
				break;

			if (searchValues && Matches(search, name.get(), nameLen))
				node.Results.push_back({ name.get(), L"", false });
			if (searchData && IsString(type)) {
				// extra zeroed characters guarantee NULL termination, even for improperly stored strings
				std::vector<WCHAR> buffer(size / sizeof(WCHAR) + 2);
				DWORD bytes = size;
				if (ERROR_SUCCESS == ::RegQueryValueEx(hKey, name.get(), nullptr, nullptr, (BYTE*)buffer.data(), &bytes)) {
					if (type == REG_MULTI_SZ) {
						for (auto p = buffer.data(); *p; p += wcslen(p) + 1) {
							if (Matches(search, p)) {
								node.Results.push_back({ name.get(), p, true });
								break;
							}
						}
					}
					else if (Matches(search, buffer.data())) {
						node.Results.push_back({ name.get(), buffer.data(), true });
					}
				}
			}
		}
	}

	for (DWORD i = 0; !search.Cancelled; i++) {
		DWORD len = 256;
		if (ERROR_SUCCESS != ::RegEnumKeyEx(hKey, i, name.get(), &len, nullptr, nullptr, nullptr, nullptr))
			break;

		// not make_shared: a node is freed once reported, even while the stack still has a (weak) reference to it
		std::shared_ptr<Node> child(new Node);
		child->Path = node.Path + (node.Path.IsEmpty() ? L"" : L"\\") + name.get();
		if (!search.Skip.empty() && IsSkipped(search.Skip, child->Path))
			continue;
		child->Name = name.get();
		child->Parent = node.Key;
		node.Children.push_back({ std::move(child), searchKeys && Matches(search, name.get(), len) });
	}
	node.Key.reset();
}

void RegistrySearcher::Finish(Search& search, Node& node) {
	search.ReadAhead++;
	if (search.Threads == 0) {
		// publishes Results and Children
		node.State = Node::State::Read;
		return;
	}

	bool wakeWorkers, wakeReporter;
	size_t added = 0;
	{
		std::lock_guard locker(search.Lock);
		// the first subkey on top: the workers read keys about in the order they're reported
		for (auto it = node.Children.rbegin(); it != node.Children.rend(); ++it) {
			if (it->Node->State == Node::State::Waiting) {
				search.Stack.push_back(it->Node);
				added++;
			}
		}
		// last: once Read, the reporting thread takes Children (it may not wait for the lock, if it sees Read first)
		node.State = Node::State::Read;
		wakeWorkers = added > 0 && search.IdleWorkers > 0;
		wakeReporter = search.ReporterWaiting;
	}
	if (wakeWorkers) {
		if (added > 1)
			search.WorkAvailable.notify_all();
		else
			search.WorkAvailable.notify_one();
	}
	if (wakeReporter)
		search.KeyRead.notify_one();
}

void RegistrySearcher::Worker(Search& search) {
	for (;;) {
		std::shared_ptr<Node> node;
		{
			std::unique_lock locker(search.Lock);
			for (;;) {
				if (search.Stopping)
					return;
				if (!search.Stack.empty() && search.ReadAhead < MaxReadAhead) {
					node = search.Stack.back().lock();
					search.Stack.pop_back();
					// gone, read or being read (by the reporting thread) already
					auto waiting = Node::State::Waiting;
					if (node && node->State.compare_exchange_strong(waiting, Node::State::Reading))
						break;
					continue;
				}
				search.IdleWorkers++;
				search.WorkAvailable.wait(locker);
				search.IdleWorkers--;
			}
		}
		ReadKey(search, *node);
		Finish(search, *node);
	}
}

bool RegistrySearcher::Report(Search& search, std::shared_ptr<Node> const& node) {
	auto waiting = Node::State::Waiting;
	if (node->State.compare_exchange_strong(waiting, Node::State::Reading)) {
		// next to report and nobody's reading it: read it here
		ReadKey(search, *node);
		Finish(search, *node);
	}
	else if (node->State != Node::State::Read) {
		// a worker is reading it: that's quick (tens of microseconds), quicker than being woken up when it's done
		for (int i = 0; i < 20000 && node->State != Node::State::Read && !search.Stopping; i++)
			YieldProcessor();
	}
	if (node->State != Node::State::Read) {
		std::unique_lock locker(search.Lock);
		search.ReporterWaiting = true;
		search.KeyRead.wait(locker, [&] { return search.Stopping || node->State == Node::State::Read; });
		search.ReporterWaiting = false;
		if (node->State != Node::State::Read)
			return false;
	}
	if (search.ReadAhead-- == MaxReadAhead && search.Threads > 0) {
		// below the limit again: workers waiting for it can go on
		std::lock_guard locker(search.Lock);
		if (search.IdleWorkers > 0)
			search.WorkAvailable.notify_all();
	}

	for (auto& result : node->Results) {
		if (Notify(search, node->Path, result.Name, result.HasData ? (PCWSTR)result.Data : nullptr))
			return false;
	}
	node->Results.clear();

	auto children = std::move(node->Children);
	for (auto& child : children) {
		if (search.Cancelled)
			return false;
		if (child.NameMatches && Notify(search, child.Node->Path, nullptr, nullptr))
			return false;
		if (!Report(search, child.Node))
			return false;
		// reported: no need to keep it
		child.Node.reset();
	}
	return !search.Cancelled;
}

void RegistrySearcher::SearchKey(Search& search, HKEY hKey, CString const& path) {
	if (!hKey || search.Cancelled)
		return;

	std::shared_ptr<Node> root(new Node);
	root->Path = path;
	// the caller closes it
	root->Key = std::make_shared<KeyHandle>(hKey, false);
	// read here: the workers start with its subkeys
	Report(search, root);
}

bool RegistrySearcher::Notify(Search& search, PCWSTR path, PCWSTR name, PCWSTR data) {
	if (search.Cancelled)
		return true;

	search.Callback(path, name, data);
	if (!search.PauseOnResult)
		return search.Cancelled;

	HANDLE h[]{ search.hCancelEvent.get(), search.hContinueEvent.get() };
	if (WAIT_OBJECT_0 == ::WaitForMultipleObjects(_countof(h), h, FALSE, INFINITE)) {
		search.Cancelled = true;
		return true;
	}
	return false;
}

DWORD RegistrySearcher::DoSearch(Search& search) {
	// open until the workers are done (after a cancel, one may still be opening a subkey through it)
	RegistryKey realKey, startKey;
	// threads reading keys ahead of the one reporting them
	std::vector<std::thread> workers;
	for (int i = 0; i < search.Threads; i++) {
		workers.emplace_back([&search] {
			::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_LOWEST);
			Worker(search);
			});
	}

	if ((search.Options & (FindOptions::SearchStdRegistry | FindOptions::SearchSelected)) == FindOptions::SearchStdRegistry) {
		for (auto key : Registry::Keys) {
			// the performance keys are not stored data, and enumerating them collects performance counters (slow);
			// HKEY_CURRENT_USER_LOCAL_SETTINGS is a view of HKCU\Software\Classes\Local Settings, already searched
			if (key.hKey == HKEY_PERFORMANCE_DATA || key.hKey == HKEY_PERFORMANCE_TEXT || key.hKey == HKEY_PERFORMANCE_NLSTEXT
				|| key.hKey == HKEY_CURRENT_USER_LOCAL_SETTINGS || IsSkipped(search.Skip, key.text))
				continue;
			SearchKey(search, key.hKey, key.text);
			if (search.Cancelled)
				break;
		}
	}
	if (!search.Cancelled && (search.Options & (FindOptions::SearchRealRegistry | FindOptions::SearchSelected)) == FindOptions::SearchRealRegistry) {
		realKey = RegistryKey(Registry::OpenRealRegistryKey());
		SearchKey(search, realKey.Get(), L"\\REGISTRY");
	}
	if (!search.Cancelled && (search.Options & FindOptions::SearchSelected) == FindOptions::SearchSelected) {
		startKey = Registry::OpenKey(search.StartKey, KEY_READ);
		SearchKey(search, startKey.Get(), search.StartKey);
	}

	{
		std::lock_guard locker(search.Lock);
		search.Stopping = true;
	}
	search.WorkAvailable.notify_all();
	for (auto& t : workers)
		t.join();
	{
		// references to keys reported already, or never (a cancelled search), whose handles have been closed
		std::lock_guard locker(search.Lock);
		search.Stack.clear();
	}

	search.Running = false;
	if (!search.Abandoned)
		search.Callback(nullptr, nullptr, nullptr);
	::SetEvent(search.hDoneEvent.get());

	return 0;
}
