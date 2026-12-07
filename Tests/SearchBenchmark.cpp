#include "pch.h"
#include <catch2/catch_test_macros.hpp>
#include "TestHelpers.h"
#include "RegistrySearcher.h"
#include <mutex>
#include <atomic>

using namespace TestHelpers;

namespace {
	// a full search (the text is nowhere), timed; returns milliseconds
	ULONGLONG TimeSearch(FindOptions options, PCWSTR startKey = nullptr, int threads = -1) {
		RegistrySearcher searcher;
		searcher.SetThreads(threads);
		CString text;
		text.Format(L"NoSuchText-%u-%llu", ::GetCurrentProcessId(), ::GetTickCount64());
		searcher.SetText(text);
		searcher.SetOptions(options);
		if (startKey)
			searcher.SetStartKey(startKey);
		auto start = ::GetTickCount64();
		searcher.Find([](auto, auto, auto) {}, false);
		REQUIRE(searcher.WaitForCompletion(1800000));
		return ::GetTickCount64() - start;
	}

	struct Counts {
		ULONGLONG Keys{}, Values{}, Strings{};
	};
	void Count(HKEY hKey, Counts& counts) {
		counts.Keys++;
		WCHAR name[16384];
		for (DWORD i = 0; ; i++) {
			DWORD len = _countof(name), type;
			if (ERROR_SUCCESS != ::RegEnumValue(hKey, i, name, &len, nullptr, &type, nullptr, nullptr))
				break;
			counts.Values++;
			if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ)
				counts.Strings++;
		}
		for (DWORD i = 0; ; i++) {
			DWORD len = _countof(name);
			if (ERROR_SUCCESS != ::RegEnumKeyEx(hKey, i, name, &len, nullptr, nullptr, nullptr, nullptr))
				break;
			CRegKey sub;
			if (ERROR_SUCCESS == sub.Open(hKey, name, KEY_READ))
				Count(sub, counts);
		}
	}
}

namespace {
	bool HasE(PCWSTR text, size_t length) {
		std::wstring upper(length, 0);
		if (length)
			::LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, text, (int)length, upper.data(), (int)length, nullptr, nullptr, 0);
		return upper.find(L'E') != upper.npos;
	}

	// what a search for "e" should find, counted with a plain walk (no key information shortcuts)
	void Walk(HKEY hKey, Counts& counts) {
		static WCHAR name[16384];
		for (DWORD i = 0; ; i++) {
			DWORD len = _countof(name), type, size = 0;
			if (ERROR_SUCCESS != ::RegEnumValue(hKey, i, name, &len, nullptr, &type, nullptr, &size))
				break;
			if (HasE(name, len))
				counts.Values++;
			if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ) {
				std::vector<WCHAR> data(size / sizeof(WCHAR) + 2);
				DWORD bytes = size;
				if (ERROR_SUCCESS == ::RegQueryValueEx(hKey, name, nullptr, nullptr, (BYTE*)data.data(), &bytes)) {
					if (type == REG_MULTI_SZ) {
						for (auto p = data.data(); *p; p += wcslen(p) + 1)
							if (HasE(p, wcslen(p))) {
								counts.Strings++;
								break;
							}
					}
					else if (HasE(data.data(), wcslen(data.data())))
						counts.Strings++;
				}
			}
		}
		std::vector<CString> subKeys;
		for (DWORD i = 0; ; i++) {
			DWORD len = _countof(name);
			if (ERROR_SUCCESS != ::RegEnumKeyEx(hKey, i, name, &len, nullptr, nullptr, nullptr, nullptr))
				break;
			subKeys.push_back(name);
		}
		for (auto& sub : subKeys) {
			if (HasE(sub, sub.GetLength()))
				counts.Keys++;
			CRegKey key;
			if (ERROR_SUCCESS == key.Open(hKey, sub, KEY_READ))
				Walk(key, counts);
		}
	}
}

// the search finds the same as a plain walk, also in HKEY_CLASSES_ROOT (a merged view); run with: Tests.exe "[benchmark]"
TEST_CASE("Search finds what a plain walk finds", "[.][benchmark]") {
	for (auto [name, hKey] : { std::pair{ L"HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT }, std::pair{ L"HKEY_CURRENT_USER", HKEY_CURRENT_USER } }) {
		Counts expected;
		Walk(hKey, expected);

		RegistrySearcher searcher;
		std::mutex lock;
		Counts found;
		searcher.SetText(L"e");
		searcher.SetOptions(FindOptions::SearchKeys | FindOptions::SearchValues | FindOptions::SearchData | FindOptions::SearchSelected);
		searcher.SetStartKey(name);
		searcher.Find([&](auto path, auto value, auto data) {
			if (!path)
				return;
			std::lock_guard locker(lock);
			if (data)
				found.Strings++;
			else if (value)
				found.Values++;
			else
				found.Keys++;
			}, false);
		REQUIRE(searcher.WaitForCompletion(1800000));
		INFO((PCSTR)CW2A(name));
		WARN(std::format("{}: walk {} keys, {} names, {} data; search {} keys, {} names, {} data", (PCSTR)CW2A(name),
			expected.Keys, expected.Values, expected.Strings, found.Keys, found.Values, found.Strings));
		// HKEY_CURRENT_USER changes while it's walked (a little)
		CHECK(found.Keys == expected.Keys);
		CHECK(found.Values == expected.Values);
		CHECK(found.Strings == expected.Strings);
	}
}

// how long searches take, for comparing changes; run with: Tests.exe "[benchmark]" (several minutes)
TEST_CASE("Search speed", "[.][benchmark]") {
	auto const all = FindOptions::SearchKeys | FindOptions::SearchValues | FindOptions::SearchData;
	struct {
		PCWSTR Name;
		HKEY hKey;
	} roots[] = {
		{ L"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE },
		{ L"HKEY_CURRENT_USER", HKEY_CURRENT_USER },
		{ L"HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT },
		{ L"HKEY_USERS", HKEY_USERS },
		{ L"HKEY_CURRENT_CONFIG", HKEY_CURRENT_CONFIG },
	};
	// warm the cache, so the first measurement isn't slower for that alone
	TimeSearch(FindOptions::SearchKeys | FindOptions::SearchStdRegistry);

	for (auto& root : roots) {
		Counts counts;
		Count(root.hKey, counts);
		auto ms = TimeSearch(all | FindOptions::SearchSelected, root.Name);
		WARN(std::format("{}: {} keys, {} values ({} strings): {} ms", (PCSTR)CW2A(root.Name), counts.Keys, counts.Values, counts.Strings, ms));
	}
	WARN(std::format("standard Registry, keys: {} ms", TimeSearch(FindOptions::SearchKeys | FindOptions::SearchStdRegistry)));
	WARN(std::format("standard Registry, keys and values: {} ms", TimeSearch(FindOptions::SearchKeys | FindOptions::SearchValues | FindOptions::SearchStdRegistry)));
	WARN(std::format("standard Registry, keys, values and data: {} ms", TimeSearch(all | FindOptions::SearchStdRegistry)));
	WARN(std::format("standard Registry, keys, values and data, one thread: {} ms", TimeSearch(all | FindOptions::SearchStdRegistry, nullptr, 0)));
	WARN(std::format("standard Registry, keys, values and data, skipping duplicate keys: {} ms", TimeSearch(all | FindOptions::SearchStdRegistry | FindOptions::SkipDuplicates)));
	WARN(std::format("standard Registry, keys, values and data, case sensitive: {} ms", TimeSearch(all | FindOptions::SearchStdRegistry | FindOptions::MatchCase)));
}


TEST_CASE("Search speed by threads", "[.][threads]") {
	auto const all = FindOptions::SearchKeys | FindOptions::SearchValues | FindOptions::SearchData | FindOptions::SearchSelected;
	TimeSearch(all, L"HKEY_LOCAL_MACHINE", 4);
	for (int round = 0; round < 2; round++)
		for (int threads : { 0, 1, 2, 4, 8 })
			WARN(std::format("HKEY_LOCAL_MACHINE, {} worker thread(s): {} ms", threads, TimeSearch(all, L"HKEY_LOCAL_MACHINE", threads)));
}
