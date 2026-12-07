#pragma once

//
// what TotalReg is asked to do when it starts: by itself (TotalReg.exe [key]),
// or in place of RegEdit (Options / Replace RegEdit), where Windows runs
// TotalReg.exe "C:\Windows\regedit.exe" [RegEdit's arguments]
//
struct CommandLine {
	// the key to show, if one was given
	CString StartKey;
	// a .reg file to import: regedit.exe file.reg (double-clicking a .reg file), or TotalReg.exe file.reg
	CString ImportFile;
	// TotalReg.exe /s file.reg or regedit.exe /s file.reg: import without asking, and exit (exit code 0 on success)
	bool Silent{ false };
	// started in place of regedit.exe
	bool AsRegEdit{ false };
	// a RegEdit option TotalReg doesn't support (e.g. /e: export); nothing is done then
	CString Unsupported;

	static CommandLine Parse(PCWSTR commandLine);

	// RegEdit's last key value ("Computer\HKEY_LOCAL_MACHINE\SOFTWARE", the first part localized), which tools
	// such as Sysinternals RegJump set before running RegEdit, as a standard path; empty if it doesn't name a key
	static CString FromRegEditPath(CString const& path);
	// a standard path as RegEdit's last key value; empty for paths RegEdit can't show (the real Registry, remote keys)
	static CString ToRegEditPath(CString const& path);

	static inline PCWSTR RegEditKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit";
};
