#include "pch.h"
#include "CommandLine.h"

namespace {
	bool IsRegEdit(CString const& arg) {
		auto name = arg.Mid(arg.ReverseFind(L'\\') + 1);
		return name.CompareNoCase(L"regedit.exe") == 0 || name.CompareNoCase(L"regedit") == 0;
	}

	bool IsRootName(CString const& name) {
		static PCWSTR const abbreviations[] = { L"HKLM", L"HKCU", L"HKCR", L"HKU", L"HKCC" };
		if (name.Left(5).CompareNoCase(L"HKEY_") == 0)
			return true;
		for (auto abbreviation : abbreviations)
			if (name.CompareNoCase(abbreviation) == 0)
				return true;
		return false;
	}

	CString FirstPart(CString const& path) {
		auto bs = path.Find(L'\\');
		return bs < 0 ? path : path.Left(bs);
	}
}

CommandLine CommandLine::Parse(PCWSTR commandLine) {
	CommandLine result;
	CString text(commandLine);
	text.Trim();
	if (text.IsEmpty())
		return result;

	//
	// split like RegEdit (and the C runtime) does; CommandLineToArgvW has its own rules for
	// the first argument (the program's name), so a placeholder takes its place
	//
	std::vector<CString> args;
	int count = 0;
	if (auto argv = ::CommandLineToArgvW(L"x " + text, &count)) {
		for (int i = 1; i < count; i++)
			args.push_back(argv[i]);
		::LocalFree(argv);
	}

	if (!args.empty() && IsRegEdit(args[0])) {
		result.AsRegEdit = true;
		std::vector<CString> files;
		for (size_t i = 1; i < args.size(); i++) {
			auto& arg = args[i];
			if (arg.IsEmpty())
				continue;
			if (arg[0] == L'/' || arg[0] == L'-') {
				auto option = arg.Mid(1);
				if (option.CompareNoCase(L"s") == 0)
					result.Silent = true;
				else if (option.CompareNoCase(L"m") != 0)	// another instance: always allowed
					result.Unsupported = arg;
				continue;
			}
			files.push_back(arg);
		}
		// other options (e.g. /e: export) give file names that must not be imported
		if (result.Unsupported.IsEmpty() && !files.empty())
			result.ImportFile = files[0];
		return result;
	}

	// TotalReg.exe /s file.reg: import silently, like regedit /s (e.g. in deployment scripts)
	if (!args.empty() && (args[0].CompareNoCase(L"/s") == 0 || args[0].CompareNoCase(L"-s") == 0)) {
		result.Silent = true;
		if (args.size() > 1)
			result.ImportFile = args[1];
		return result;
	}

	// TotalReg.exe [key]: the key may have spaces, without quotes
	text.Trim(L" \"");
	if (text.GetLength() > 4 && text.Right(4).CompareNoCase(L".reg") == 0 && ::GetFileAttributes(text) != INVALID_FILE_ATTRIBUTES)
		result.ImportFile = text;
	else
		result.StartKey = text;
	return result;
}

CString CommandLine::FromRegEditPath(CString const& path) {
	CString result(path);
	result.Trim();
	if (!IsRootName(FirstPart(result))) {
		// "Computer", in the user's language
		auto bs = result.Find(L'\\');
		if (bs < 0)
			return L"";
		result = result.Mid(bs + 1);
		if (!IsRootName(FirstPart(result)))
			return L"";
	}
	return result;
}

CString CommandLine::ToRegEditPath(CString const& path) {
	if (path.Left(5).CompareNoCase(L"HKEY_") != 0)
		return L"";
	return L"Computer\\" + path;
}
