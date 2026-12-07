#include "pch.h"
#include <catch2/catch_test_macros.hpp>
#include "TestHelpers.h"
#include "RegAddExport.h"

using namespace TestHelpers;

namespace {
	// runs a line as if pasted into a Command Prompt; returns the exit code
	DWORD RunInCmd(CString const& line) {
		WCHAR system[MAX_PATH];
		::GetSystemDirectory(system, _countof(system));
		CString cmdLine = L"\"" + CString(system) + L"\\cmd.exe\" /d /s /c \"" + line + L" >nul 2>&1\"";
		STARTUPINFO si{ sizeof(si) };
		PROCESS_INFORMATION pi;
		if (!::CreateProcess(nullptr, cmdLine.GetBuffer(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
			return (DWORD)-1;
		::WaitForSingleObject(pi.hProcess, 30000);
		DWORD code = (DWORD)-1;
		::GetExitCodeProcess(pi.hProcess, &code);
		::CloseHandle(pi.hProcess);
		::CloseHandle(pi.hThread);
		return code;
	}

	std::vector<CString> Lines(CString const& text) {
		std::vector<CString> lines;
		int pos = 0;
		for (auto line = text.Tokenize(L"\r\n", pos); pos >= 0; line = text.Tokenize(L"\r\n", pos))
			lines.push_back(line);
		return lines;
	}

	void SetBytes(ScratchKey const& key, PCWSTR sub, PCWSTR name, DWORD type, std::vector<BYTE> const& data) {
		key.SetValue(sub, name, type, data.data(), (DWORD)data.size());
	}

	void SetMulti(ScratchKey const& key, PCWSTR sub, PCWSTR name, std::initializer_list<PCWSTR> strings) {
		std::wstring data;
		for (auto s : strings) {
			data += s;
			data += L'\0';
		}
		data += L'\0';
		key.SetValue(sub, name, REG_MULTI_SZ, data.c_str(), (DWORD)(data.size() * sizeof(WCHAR)));
	}
}

TEST_CASE("REG ADD: paths and quoting", "[regadd]") {
	CHECK(RegAddExport::RegPath(L"HKEY_CURRENT_USER\\Software\\X") == L"HKCU\\Software\\X");
	CHECK(RegAddExport::RegPath(L"HKEY_LOCAL_MACHINE") == L"HKLM");
	CHECK(RegAddExport::RegPath(L"hkcu\\Software") == L"HKCU\\Software");
	CHECK(RegAddExport::RegPath(L"\\\\SERVER\\HKEY_LOCAL_MACHINE\\SOFTWARE") == L"\\\\SERVER\\HKLM\\SOFTWARE");
	CHECK(RegAddExport::RegPath(L"\\REGISTRY\\MACHINE\\SOFTWARE").IsEmpty());

	CHECK(RegAddExport::Quote(L"plain") == L"\"plain\"");
	CHECK(RegAddExport::Quote(L"a\"b") == L"\"a\"\"b\"");
	CHECK(RegAddExport::Quote(L"%PATH%") == L"\"\"^%\"PATH\"^%\"\"");
	CHECK(RegAddExport::Quote(L"C:\\dir\\") == L"\"C:\\dir\\\\\"");
	CHECK(RegAddExport::Quote(L"C:\\dir\\x") == L"\"C:\\dir\\x\"");
}

TEST_CASE("REG ADD commands recreate a key when run in a Command Prompt", "[regadd]") {
	ScratchKey scratch;
	scratch.CreateKey(L"source");
	auto S = L"source";
	scratch.SetString(S, L"", L"the default value");
	scratch.SetString(S, L"plain", L"hello world");
	scratch.SetString(S, L"empty", L"");
	scratch.SetString(S, L"quotes", L"say \"hi\" & bye");
	scratch.SetString(S, L"cmd chars", L"a & b | c < d > e ^ f ( g ) h ! i");
	scratch.SetString(S, L"percents", L"%SystemRoot% and %USERNAME and 50% and %%");
	scratch.SetString(S, L"trailing backslash", L"C:\\Program Files\\");
	scratch.SetString(S, L"backslash quote", L"a\\\"b\\\\\"c");
	scratch.SetString(S, L"backslash percent", L"C:\\%TEMP%\\x");
	scratch.SetString(S, L"unicode", L"\u05e9\u05dc\u05d5\u05dd \u00fc \u4e2d");
	scratch.SetString(S, L"we\"ird & %name%", L"value");
	scratch.SetString(S, L"expand", L"%SystemRoot%\\System32", REG_EXPAND_SZ);
	SetMulti(scratch, S, L"multi", { L"one", L"two|with bar", L"three \"q\" %x%" });
	SetMulti(scratch, S, L"multi empty", {});
	scratch.SetDword(S, L"dword", 0xDEADBEEF);
	ULONGLONG qword = 0x0123456789ABCDEFull;
	scratch.SetValue(S, L"qword", REG_QWORD, &qword, sizeof(qword));
	SetBytes(scratch, S, L"binary", REG_BINARY, { 0, 1, 0x7f, 0x80, 0xff });
	SetBytes(scratch, S, L"binary empty", REG_BINARY, {});
	scratch.SetString(S, L"none string", L"text", REG_NONE);
	scratch.CreateKey(L"source\\Sub Key\\Deeper");
	scratch.SetString(L"source\\Sub Key", L"x", L"y");

	CString commands;
	REQUIRE(RegAddExport::AddKey(scratch / L"source", commands));
	auto lines = Lines(commands);
	for (auto& line : lines) {
		INFO(CW2A(line, CP_UTF8).m_psz);
		CHECK(line.Left(4) == L"reg ");
	}

	auto from = RegAddExport::Quote(RegAddExport::RegPath(scratch / L"source"));
	auto to = RegAddExport::Quote(RegAddExport::RegPath(scratch / L"target"));
	for (auto line : lines) {
		REQUIRE(line.Replace(from.Left(from.GetLength() - 1), to.Left(to.GetLength() - 1)) == 1);
		INFO(CW2A(line, CP_UTF8).m_psz);
		CHECK(RunInCmd(line) == 0);
	}
	CHECK(scratch.Dump(L"target") == scratch.Dump(L"source"));
}

TEST_CASE("REG ADD: what reg.exe can't recreate becomes a rem line", "[regadd]") {
	ScratchKey scratch;
	scratch.SetString(nullptr, L"two lines", L"one\r\ntwo");
	SetBytes(scratch, nullptr, L"resources", REG_RESOURCE_LIST, { 1, 2, 3 });
	SetBytes(scratch, nullptr, L"odd dword", REG_DWORD, { 1, 2 });
	SetBytes(scratch, nullptr, L"none bytes", REG_NONE, { 1, 2, 3 });
	SetMulti(scratch, nullptr, L"all separators", { L"|;,~#!@$^*+=:" });
	scratch.SetString(nullptr, L"ok", L"fine");

	CString commands;
	REQUIRE(RegAddExport::AddKey(scratch.Path(), commands));
	auto lines = Lines(commands);
	REQUIRE(lines.size() == 6);
	int rems = 0;
	for (auto& line : lines) {
		if (line.Left(4) == L"rem ") {
			rems++;
			// cmd.exe ignores it
			CHECK(RunInCmd(line) == 0);
		}
	}
	CHECK(rems == 5);

	// a value on its own
	commands.Empty();
	REQUIRE(RegAddExport::AddValue(scratch.Path(), L"ok", commands));
	CHECK(commands == L"reg add " + RegAddExport::Quote(RegAddExport::RegPath(scratch.Path())) + L" /v \"ok\" /t REG_SZ /d \"fine\" /f\r\n");
	CHECK_FALSE(RegAddExport::AddValue(scratch.Path(), L"missing", commands));
}

TEST_CASE("REG ADD: an empty key and links", "[regadd]") {
	ScratchKey scratch;
	scratch.CreateKey(L"empty");
	CString commands;
	REQUIRE(RegAddExport::AddKey(scratch / L"empty", commands));
	auto path = RegAddExport::Quote(RegAddExport::RegPath(scratch / L"empty"));
	CHECK(commands == L"reg add " + path + L" /f\r\nreg delete " + path + L" /ve /f\r\n");

	CHECK_FALSE(RegAddExport::AddKey(L"\\REGISTRY\\MACHINE", commands));
}
