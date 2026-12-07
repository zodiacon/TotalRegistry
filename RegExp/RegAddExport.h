#pragma once

//
// reg.exe commands (reg add) that recreate keys and values, for pasting into a Command Prompt
// (not a batch file, where % is escaped differently). Lines end with CRLF; what reg.exe can't
// recreate (e.g. REG_RESOURCE_LIST values, data with line breaks, links) becomes a rem line saying so.
//
struct RegAddExport {
	// the commands for a key with its values and subkeys (links are not followed); false if the key can't be opened
	static bool AddKey(CString const& path, CString& commands);
	// the command for one value of a key (name empty: the default value); false if it can't be read
	static bool AddValue(CString const& path, CString const& name, CString& commands);

	// a key path as reg.exe names it ("HKCU\Software"); empty if reg.exe can't use it (the real Registry)
	static CString RegPath(CString const& path);
	// the command for a value with this data, or a rem line saying why there isn't one
	static CString ValueCommand(CString const& regPath, CString const& name, DWORD type, BYTE const* data, DWORD size);
	// an argument quoted for reg.exe and escaped for cmd.exe, which would otherwise expand %VAR%
	static CString Quote(CString const& text);

	// longest line cmd.exe accepts
	static constexpr int MaxCommandLine = 8191;
};
