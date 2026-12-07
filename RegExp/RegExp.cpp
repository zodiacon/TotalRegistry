
#include "pch.h"
#include "RegExp.h"
#include "MainFrame.h"
#include "WTLHelper.h"
#include "SecurityHelper.h"
#include "AppSettings.h"
#include "CommandLine.h"
#include "RegExportImport.h"
#include "ImportRegFileCommand.h"

CAppModule _Module;
AppSettings _Settings;

namespace {
	// TotalReg.exe /s file.reg (or regedit.exe /s), run by scripts: import without any UI, like RegEdit;
	// the exit code is 0 if everything was imported
	int ImportSilently(CString const& fileName) {
		if (fileName.IsEmpty())
			return 1;
		std::vector<RegFileKey> keys;
		CString error;
		if (!RegExportImport::Parse(fileName, keys, error))
			return 1;
		ImportRegFileCommand cmd(fileName, std::move(keys));
		return cmd.Execute() && cmd.GetErrors().empty() ? 0 : 1;
	}

	// where RegEdit would open; tools such as Sysinternals RegJump set it before running RegEdit
	CString GetRegEditLastKey() {
		CRegKey key;
		if (ERROR_SUCCESS != key.Open(HKEY_CURRENT_USER, CommandLine::RegEditKey, KEY_QUERY_VALUE))
			return L"";
		WCHAR path[2048];
		ULONG chars = _countof(path);
		if (ERROR_SUCCESS != key.QueryStringValue(L"LastKey", path, &chars))
			return L"";
		return CommandLine::FromRegEditPath(path);
	}
}

int Run(LPTSTR lpstrCmdLine = nullptr, int nCmdShow = SW_SHOWDEFAULT) {
	auto args = CommandLine::Parse(lpstrCmdLine);
	if (!args.Unsupported.IsEmpty()) {
		AtlMessageBox(nullptr, (PCWSTR)(L"The RegEdit option " + args.Unsupported + L" is not supported by Total Registry."),
			IDS_APP_TITLE, MB_ICONWARNING);
		return 1;
	}
	if (args.Silent)
		return ImportSilently(args.ImportFile);

	CMessageLoop theLoop;
	_Module.AddMessageLoop(&theLoop);

	CMainFrame wndMain;
	if (args.AsRegEdit && args.ImportFile.IsEmpty())
		wndMain.SetStartKey(GetRegEditLastKey(), true);
	else
		wndMain.SetStartKey(args.StartKey);
	wndMain.SetImportFile(args.ImportFile);

	if (wndMain.CreateEx() == nullptr) {
		ATLTRACE(_T("Main window creation failed!\n"));
		return 0;
	}

	wndMain.ShowWindow(nCmdShow);

	int nRet = theLoop.Run();

	_Module.RemoveMessageLoop();
	return nRet;
}

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow) {
	HRESULT hRes = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	ATLASSERT(SUCCEEDED(hRes));

	AtlInitCommonControls(ICC_COOL_CLASSES | ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES);

	hRes = _Module.Init(nullptr, hInstance);
	ATLASSERT(SUCCEEDED(hRes));

	::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
	if (AppSettings::Get().Load(L"Software\\ScorpioSoftware\\TotalRegistry"))
		WTLHelper::InitDarkMode(AppSettings::Get().IsDarkTheme() ? DarkModeKind::Dark : DarkModeKind::Light);
	else 
		WTLHelper::InitDarkMode();

	int nRet = Run(lpCmdLine, nCmdShow);

	_Module.Term();
	::CoUninitialize();

	// /s imports report failure in the exit code
	return nRet;
}


