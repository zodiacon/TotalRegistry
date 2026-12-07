#include "pch.h"
#include "RegAddExport.h"
#include "Registry.h"

namespace {
	struct Root {
		PCWSTR Name, Short;
	};
	Root const Roots[] = {
		{ L"HKEY_LOCAL_MACHINE", L"HKLM" },
		{ L"HKEY_CURRENT_USER", L"HKCU" },
		{ L"HKEY_CLASSES_ROOT", L"HKCR" },
		{ L"HKEY_USERS", L"HKU" },
		{ L"HKEY_CURRENT_CONFIG", L"HKCC" },
	};

	// names are quoted like in commands, so characters such as & or > don't reach cmd.exe outside quotes
	CString Rem(CString const& regPath, CString const& name, PCWSTR why) {
		return L"rem not recreated: " + RegAddExport::Quote(regPath) + (name.IsEmpty() ? CString(L" (default value)") : L" value " + RegAddExport::Quote(name))
			+ L": " + why;
	}

	CString RemKey(CString const& regPath, PCWSTR why) {
		return L"rem not recreated: " + RegAddExport::Quote(regPath) + L": " + why;
	}

	CString Hex(BYTE const* data, DWORD size) {
		CString text;
		auto p = text.GetBuffer(size * 2 + 1);
		static PCWSTR const digits = L"0123456789ABCDEF";
		for (DWORD i = 0; i < size; i++) {
			*p++ = digits[data[i] >> 4];
			*p++ = digits[data[i] & 15];
		}
		text.ReleaseBuffer(size * 2);
		return text;
	}

	// the string in the data, if the data is exactly a string (and its terminating NUL, which may be missing)
	bool GetString(BYTE const* data, DWORD size, CString& text) {
		if (size % sizeof(WCHAR))
			return false;
		auto chars = size / sizeof(WCHAR);
		auto p = reinterpret_cast<PCWSTR>(data);
		if (chars > 0 && p[chars - 1] == 0)
			chars--;
		if (std::find(p, p + chars, L'\0') != p + chars)
			return false;
		text = CString(p, (int)chars);
		return true;
	}

	bool HasLineBreaks(CString const& text) {
		return text.FindOneOf(L"\r\n") >= 0;
	}

	void AddLine(CString& commands, CString const& line) {
		commands += line;
		commands += L"\r\n";
	}

	bool AddValues(HKEY hKey, CString const& regPath, CString& commands) {
		DWORD values = 0, maxName = 0, maxData = 0;
		if (ERROR_SUCCESS != ::RegQueryInfoKey(hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &values, &maxName, &maxData, nullptr, nullptr))
			return false;
		auto name = std::make_unique<WCHAR[]>(maxName + 1);
		std::vector<BYTE> data(maxData + sizeof(WCHAR));
		bool any = false;
		for (DWORD i = 0; ; i++) {
			DWORD nameLen = maxName + 1, size = (DWORD)data.size(), type = 0;
			auto error = ::RegEnumValue(hKey, i, name.get(), &nameLen, nullptr, &type, data.data(), &size);
			if (error == ERROR_NO_MORE_ITEMS)
				break;
			if (error != ERROR_SUCCESS)
				continue;
			AddLine(commands, RegAddExport::ValueCommand(regPath, CString(name.get(), nameLen), type, data.data(), size));
			any = true;
		}
		return any;
	}

	void AddKeyTree(HKEY hKey, CString const& regPath, CString& commands) {
		if (!AddValues(hKey, regPath, commands)) {
			// reg add sets an empty default value in the key it creates
			AddLine(commands, L"reg add " + RegAddExport::Quote(regPath) + L" /f");
			AddLine(commands, L"reg delete " + RegAddExport::Quote(regPath) + L" /ve /f");
		}

		std::vector<CString> names;
		Registry::EnumSubKeys(hKey, [&](auto name, auto const&) {
			names.push_back(name);
			return true;
			});
		for (auto& name : names) {
			CString link;
			if (Registry::IsKeyLink(hKey, name, link)) {
				AddLine(commands, RemKey(regPath + L"\\" + name, L"a link, not followed"));
				continue;
			}
			CRegKey subKey;
			if (ERROR_SUCCESS != subKey.Open(hKey, name, KEY_READ)) {
				AddLine(commands, RemKey(regPath + L"\\" + name, L"can't be opened"));
				continue;
			}
			AddKeyTree(subKey, regPath + L"\\" + name, commands);
		}
	}
}

CString RegAddExport::RegPath(CString const& path) {
	CString rest(path), prefix;
	if (rest.Left(2) == L"\\\\") {
		// \\computer\HKEY_LOCAL_MACHINE\...: reg.exe takes the same form, with HKLM or HKU
		auto bs = rest.Find(L'\\', 2);
		if (bs < 0)
			return L"";
		prefix = rest.Left(bs + 1);
		rest = rest.Mid(bs + 1);
	}
	else if (rest.Left(1) == L"\\") {
		return L"";
	}
	auto bs = rest.Find(L'\\');
	auto root = bs < 0 ? rest : rest.Left(bs);
	for (auto& r : Roots) {
		if (root.CompareNoCase(r.Name) == 0 || root.CompareNoCase(r.Short) == 0)
			return prefix + r.Short + (bs < 0 ? CString() : rest.Mid(bs));
	}
	return L"";
}

CString RegAddExport::Quote(CString const& text) {
	CString result(L"\"");
	int backslashes = 0;
	auto flush = [&](bool beforeQuote) {
		// backslashes before a quote are doubled, or reg.exe takes them as escaping it
		for (int i = 0; i < (beforeQuote ? backslashes * 2 : backslashes); i++)
			result += L'\\';
		backslashes = 0;
	};
	for (int i = 0; i < text.GetLength(); i++) {
		auto ch = text[i];
		switch (ch) {
			case L'\\':
				backslashes++;
				break;

			case L'"':
				flush(true);
				result += L"\"\"";
				break;

			case L'%':
				// outside the quotes, so cmd.exe can be told not to expand it
				flush(true);
				result += L"\"^%\"";
				break;

			default:
				flush(false);
				result += ch;
				break;
		}
	}
	flush(true);
	result += L'"';
	return result;
}

CString RegAddExport::ValueCommand(CString const& regPath, CString const& name, DWORD type, BYTE const* data, DWORD size) {
	CString typeName, value;
	bool hasData = true;
	switch (type) {
		case REG_SZ:
		case REG_EXPAND_SZ:
			if (!GetString(data, size, value))
				return Rem(regPath, name, L"data that isn't a single string");
			if (HasLineBreaks(value))
				return Rem(regPath, name, L"line breaks in the data");
			typeName = type == REG_SZ ? L"REG_SZ" : L"REG_EXPAND_SZ";
			value = Quote(value);
			break;

		case REG_MULTI_SZ:
		{
			std::vector<CString> strings;
			if (size % sizeof(WCHAR))
				return Rem(regPath, name, L"data that isn't strings");
			auto p = reinterpret_cast<PCWSTR>(data);
			auto end = p + size / sizeof(WCHAR);
			while (p < end && *p) {
				auto len = std::find(p, end, L'\0') - p;
				strings.push_back(CString(p, (int)len));
				p += len + 1;
			}
			// pick a separator that isn't in the strings
			WCHAR separator = 0;
			for (auto ch : std::wstring_view(L"|;,~#!@$^*+=:")) {
				if (std::ranges::none_of(strings, [&](auto& s) { return s.Find(ch) >= 0; })) {
					separator = ch;
					break;
				}
			}
			if (separator == 0)
				return Rem(regPath, name, L"no separator character is free");
			CString joined;
			for (auto& s : strings) {
				if (s.IsEmpty() || HasLineBreaks(s))
					return Rem(regPath, name, s.IsEmpty() ? L"an empty string in the list" : L"line breaks in the data");
				if (!joined.IsEmpty())
					joined += separator;
				joined += s;
			}
			typeName = L"REG_MULTI_SZ";
			value = Quote(joined) + L" /s " + Quote(CString(separator));
			break;
		}

		case REG_DWORD:
			if (size != sizeof(DWORD))
				return Rem(regPath, name, L"a DWORD that isn't 4 bytes");
			typeName = L"REG_DWORD";
			value = std::format(L"0x{:08x}", *reinterpret_cast<DWORD const*>(data)).c_str();
			break;

		case REG_QWORD:
			if (size != sizeof(ULONGLONG))
				return Rem(regPath, name, L"a QWORD that isn't 8 bytes");
			typeName = L"REG_QWORD";
			value = std::format(L"0x{:016x}", *reinterpret_cast<ULONGLONG const*>(data)).c_str();
			break;

		case REG_BINARY:
			typeName = L"REG_BINARY";
			value = Quote(Hex(data, size));
			break;

		case REG_NONE:
			// reg.exe writes REG_NONE data as a string, and no data as an empty string
			typeName = L"REG_NONE";
			if (size == 0) {
				hasData = false;
				break;
			}
			if (!GetString(data, size, value) || size % sizeof(WCHAR) || reinterpret_cast<PCWSTR>(data)[size / sizeof(WCHAR) - 1] != 0)
				return Rem(regPath, name, L"REG_NONE data reg.exe can't write");
			if (HasLineBreaks(value))
				return Rem(regPath, name, L"line breaks in the data");
			value = Quote(value);
			break;

		default:
			return Rem(regPath, name, L"a type reg.exe doesn't support");
	}

	auto command = L"reg add " + Quote(regPath) + (name.IsEmpty() ? CString(L" /ve") : L" /v " + Quote(name)) + L" /t " + typeName;
	if (hasData)
		command += L" /d " + value;
	command += L" /f";
	if (command.GetLength() > MaxCommandLine)
		return Rem(regPath, name, L"too long for a command line");
	return command;
}

bool RegAddExport::AddKey(CString const& path, CString& commands) {
	auto regPath = RegPath(path);
	if (regPath.IsEmpty())
		return false;
	auto key = Registry::OpenKey(path, KEY_READ);
	if (!key)
		return false;
	AddKeyTree(key.Get(), regPath, commands);
	return true;
}

bool RegAddExport::AddValue(CString const& path, CString const& name, CString& commands) {
	auto regPath = RegPath(path);
	if (regPath.IsEmpty())
		return false;
	auto key = Registry::OpenKey(path, KEY_QUERY_VALUE);
	if (!key)
		return false;
	DWORD size = 0, type = 0;
	if (ERROR_SUCCESS != ::RegQueryValueEx(key.Get(), name, nullptr, &type, nullptr, &size))
		return false;
	std::vector<BYTE> data(size + sizeof(WCHAR));
	if (ERROR_SUCCESS != ::RegQueryValueEx(key.Get(), name, nullptr, &type, data.data(), &size))
		return false;
	AddLine(commands, ValueCommand(regPath, name, type, data.data(), size));
	return true;
}
