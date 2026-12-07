#include "pch.h"
#include "Resource.h"
#include "MainFrame.h"
#include "SecurityHelper.h"
#include "AboutDlg.h"
#include "SortHelper.h"
#include "IconHelper.h"
#include "CreateKeyCommand.h"
#include "TreeHelper.h"
#include "FindAllDlg.h"
#include "RenameKeyCommand.h"
#include "CopyKeyCommand.h"
#include "CommandLine.h"
#include "RegAddExport.h"
#include "ClipboardHelper.h"
#include "StringValueDlg.h"
#include "ChangeValueCommand.h"
#include "MultiStringValueDlg.h"
#include "ListViewHelper.h"
#include "NumberValueDlg.h"
#include "BinaryValueDlg.h"
#include "SecurityInformation.h"
#include "CreateValueCommand.h"
#include "RenameValueCommand.h"
#include "CopyValueCommand.h"
#include "ExportDlg.h"
#include "LoadHiveDlg.h"
#include "GotoKeyDlg.h"
#include "WTLHelper.h"
#include "DpiHelper.h"
#include "ToolbarHelper.h"
#include "DarkMode/DarkModeSubclass.h"
#include "ConnectRegistryDlg.h"
#include "Helpers.h"
#include "RegExportImport.h"
#include "ImportRegFileCommand.h"
#include "RestoreKeyCommand.h"
#include "KeyBackup.h"
#include "ValueDecoder.h"
#include "ImportPreviewDlg.h"
#include "CreateLinkDlg.h"
#include "CreateLinkCommand.h"
#include "KeyPropertiesDlg.h"
#include <set>
#include <optional>
#include "ImageIconCache.h"
#include "ManageLocationsDlg.h"

// Registry::Keys entries from this index on are shown only with Options / Show Extra Hives
const size_t ExtraHivesStart = 5;

// timers (2 is the delayed list update)
const UINT_PTR AutoRefreshTimer = 3;
const UINT_PTR HighlightTimer = 4;
// changes are refreshed after this quiet period, so bursts are shown once
const UINT AutoRefreshDelay = 250;
// how long new and changed items stay highlighted
const ULONGLONG HighlightDuration = 3000;

BOOL CMainFrame::PreTranslateMessage(MSG* pMsg) {
	if (m_FindDlg.IsWindowVisible() && ::GetActiveWindow() == m_FindDlg && m_FindDlg.IsDialogMessage(pMsg))
		return TRUE;

	if (m_pFindAll && m_pFindAll->IsDialogMessageW(pMsg))
		return TRUE;

	if (m_Snapshots && m_Snapshots->IsWindow() && m_Snapshots->IsDialogMessageW(pMsg))
		return TRUE;

	if (m_MonitorDlg && m_MonitorDlg->IsWindow() && m_MonitorDlg->IsDialogMessageW(pMsg))
		return TRUE;

	auto hFocus = ::GetFocus();
	WCHAR name[8];
	if (hFocus == m_AddressBar || (::GetClassName(hFocus, name, _countof(name)) && ::_wcsicmp(name, L"EDIT") == 0))
		return FALSE;

	if (CFrameWindowImpl<CMainFrame>::PreTranslateMessage(pMsg))
		return TRUE;

	return FALSE;
}

BOOL CMainFrame::OnIdle() {
	UIUpdateToolBar();
	return 0;
}

DWORD CMainFrame::OnPrePaint(int, LPNMCUSTOMDRAW cd) {
	if (cd->hdr.hwndFrom == m_List)
		return CDRF_NOTIFYITEMDRAW;
	SetMsgHandled(FALSE);
	return CDRF_DODEFAULT;
}

DWORD CMainFrame::OnItemPrePaint(int, LPNMCUSTOMDRAW cd) {
	return cd->hdr.hwndFrom == m_List ? CDRF_NOTIFYSUBITEMDRAW : CDRF_DODEFAULT;
}

DWORD CMainFrame::OnSubItemPrePaint(int, LPNMCUSTOMDRAW cd) {
	auto lv = (NMLVCUSTOMDRAW*)cd;
	DWORD result = CDRF_SKIPPOSTPAINT;
	if (!m_Highlights.empty() && IsHighlighted(m_Items[(int)cd->dwItemSpec])) {
		// recently added or changed by auto refresh
		lv->clrTextBk = WTLHelper::IsDarkMode() ? RGB(96, 76, 24) : RGB(255, 234, 160);
		result |= CDRF_NEWFONT;
	}
	if (GetColumnManager(m_List)->GetColumnTag<ColumnType>(lv->iSubItem) == ColumnType::Details) {
		auto& item = m_Items[(int)cd->dwItemSpec];
		if (!item.Key) {
			CString nodeText;
			m_Tree.GetItemText(m_Tree.GetSelectedItem(), nodeText);
			if ((item.Type == REG_SZ || item.Type == REG_DWORD) &&
				(item.Name.Find(L"Color") >= 0 || item.Name.Find(L"Background") >= 0 || item.Name.Find(L"Foreground") >= 0 || nodeText.Find(L"Color") >= 0)) {
				COLORREF color = CLR_INVALID;
				if (item.Type == REG_DWORD)
					m_CurrentKey.QueryDWORDValue(item.Name, color);
				else
					color = Helpers::ParseColor(Registry::QueryStringValue(m_CurrentKey, item.Name));
				if (color != CLR_INVALID) {
					CRect rc(cd->rc);
					rc.right = rc.left + std::min(rc.Width(), 100);
					CDCHandle dc(cd->hdc);
					dc.FillSolidRect(&rc, color);
					return CDRF_SKIPDEFAULT;
				}
			}
		}
	}
	return result;
}

void CMainFrame::RunOnUiThread(std::function<void()> f) {
	SendMessage(WM_RUN, 0, reinterpret_cast<LPARAM>(&f));
}

void CMainFrame::SetStartKey(const CString& key, bool quiet) {
	m_StartKey = key;
	m_StartKeyQuiet = quiet;
}

void CMainFrame::SetImportFile(const CString& fileName) {
	m_ImportFile = fileName;
}

void CMainFrame::SetStatusText(PCWSTR text) {
	m_StatusBar.SetText((int)StatusPane::Key, m_StatusText = text, SBT_NOBORDERS | (WTLHelper::IsDarkMode() ? SBT_OWNERDRAW : 0));
}

HWND CMainFrame::GetHwnd() const {
	return m_hWnd;
}

LRESULT CMainFrame::OnFindUpdate(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM lParam, BOOL& /*bHandled*/) {
	TreeHelper th(m_Tree);
	HTREEITEM hItem;
	auto fd = reinterpret_cast<FindData*>(lParam);
	if (fd->Path[0] != L'\\') {
		hItem = th.FindItem(m_hStdReg, fd->Path);
	}
	else {
		hItem = th.FindItem(m_hRealReg, fd->Path);
	}
	ATLASSERT(hItem);
	m_Tree.SelectItem(hItem);
	m_Tree.EnsureVisible(hItem);
	if ((fd->Name == nullptr || *fd->Name == 0) && (fd->Data == nullptr || *fd->Data == 0)) {
		m_Tree.SetFocus();
	}
	else {
		UpdateList(true);
		int index = ListViewHelper::FindItem(m_List, fd->Data ? fd->Data : fd->Name, true);
		ATLASSERT(index >= 0);
		m_List.EnsureVisible(index, FALSE);
		m_List.SetItemState(index, LVIS_SELECTED, LVIS_SELECTED);
		m_List.SetSelectionMark(index);
		m_List.SetFocus();
	}
	return 0;
}

void CMainFrame::OnFindNext(PCWSTR path, PCWSTR name, PCWSTR data) {
	ATLTRACE(L"Found: %s, %s, %s\n", path, name, data);
	FindData fd{ path, name, data };
	SendMessage(WM_FIND_UPDATE, 0, reinterpret_cast<LPARAM>(&fd));
}

void CMainFrame::OnFindStart() {
	::SetCursor(AtlLoadSysCursor(IDC_APPSTARTING));
}

void CMainFrame::OnFindEnd(bool cancelled) {
	if (!cancelled) {
		RunOnUiThread([this]() {
			AtlMessageBox(m_hWnd, L"Finished searching the Registry.", IDS_APP_TITLE, MB_ICONINFORMATION);
			});
	}
}

bool CMainFrame::GoToItem(PCWSTR path, PCWSTR name, PCWSTR data) {
	TreeHelper th(m_Tree);
	auto hItem = th.FindItem(path[0] == L'\\' ? m_hRealReg : m_hStdReg, path);
	if (!hItem)
		return false;

	SetActiveWindow();
	m_UpdateNoDelay = true;
	m_Tree.SelectItem(hItem);
	UpdateList(true);
	if (name && *name) {
		int index = m_List.FindItem(name, false);
		if (index >= 0) {
			m_List.SetSelectionMark(index);
			m_List.SetItemState(index, LVIS_SELECTED, LVIS_SELECTED);
			m_List.SetFocus();
		}
	}
	else {
		m_Tree.SetFocus();
	}
	return true;
}

BOOL CMainFrame::TrackPopupMenu(HMENU hMenu, DWORD flags, int x, int y, HWND hWnd) {
	return ShowContextMenu(hMenu, flags, x, y);
}

CString CMainFrame::GetCurrentKeyPath() {
	return GetFullNodePath(m_Tree.GetSelectedItem());
}

CString CMainFrame::GetColumnText(HWND h, int row, int col) const {
	auto& item = m_Items[row];
	CString text;
	switch (GetColumnManager(h)->GetColumnTag<ColumnType>(col)) {
		case ColumnType::Name:
			return item.Name.IsEmpty() ? CString(Helpers::DefaultValueName) : item.Name;

		case ColumnType::Type:
			if (item.Name == L"..")
				return L"";
			return Registry::GetRegTypeAsString(item.Type);

		case ColumnType::Value:
			if (!item.Key) {
				if (item.Value.IsEmpty())
					item.Value = Registry::GetDataAsString(m_CurrentKey, item, AppSettings::Get().DecimalNumbers());
				return item.Value;
			}
			break;

		case ColumnType::Size:
			if (!item.Key) {
				if (item.Size == -1) {
					// recalculate
					item.Size = 0;
					m_CurrentKey.QueryValue(item.Name, nullptr, nullptr, &item.Size);
				}
				text.Format(L"%u", item.Size);
			}
			break;

		case ColumnType::TimeStamp:
			if (item.TimeStamp.dwHighDateTime + item.TimeStamp.dwLowDateTime)
				return CTime(item.TimeStamp).Format(L"%x %X");
			break;

		case ColumnType::Details:
			return item.Key ? GetKeyDetails(item) : GetValueDetails(item);
	}
	return text;
}


int CMainFrame::GetRowImage(HWND h, int row, int) const {
	switch (m_Items[row].Type) {
		case REG_KEY:
			return GetKeyImage(m_Items[row]);
		case REG_KEY_UP:
			return 8;
		case REG_DWORD:
			return 12;
		case REG_QWORD:
			return 13;
		case REG_SZ:
		case REG_EXPAND_SZ:
		case REG_MULTI_SZ:
		case REG_NONE:
			return 10;
	}
	return 9;
}

void CMainFrame::DoSort(const SortInfo* si) {
	if (si == nullptr || si->SortColumn < 0 || m_Items.empty())
		return;

	auto col = GetColumnManager(m_List)->GetColumnTag<ColumnType>(si->SortColumn);
	auto asc = si->SortAscending;
	auto compare = [&](auto& d1, auto& d2) {
		switch (col) {
			case ColumnType::Name: return SortHelper::Sort(d1.Name, d2.Name, asc);
			case ColumnType::Size: return SortHelper::Sort(d1.Size, d2.Size, asc);
			case ColumnType::Type: return SortHelper::Sort(d1.Type, d2.Type, asc);
			case ColumnType::TimeStamp: return SortHelper::Sort(*(ULONGLONG*)&d1.TimeStamp, *(ULONGLONG*)&d2.TimeStamp, asc);
		}
		return false;
	};

	m_Items.Sort(AppSettings::Get().ShowKeysInList() ? 1 : 0, m_Items.size(), compare);
	//std::sort(m_Items.begin() + (AppSettings::Get().ShowKeysInList() ? 1 : 0), m_Items.end(), compare);
}

bool CMainFrame::IsSortable(HWND h, int col) const {
	auto tag = GetColumnManager(h)->GetColumnTag<ColumnType>(col);
	return tag == ColumnType::Name || tag == ColumnType::Size || tag == ColumnType::Type || tag == ColumnType::TimeStamp;
}

BOOL CMainFrame::OnRightClickList(HWND h, int row, int col, const POINT& pt) {
	CMenu menu;
	menu.LoadMenu(IDR_CONTEXT);
	int index = 3;
	if (row >= 0) {
		index = m_Items[row].Key ? 1 : 2;
		if (m_Items[row].Type == REG_KEY_UP)
			return FALSE;
	}
	return ShowContextMenu(menu.GetSubMenu(index), 0, pt.x, pt.y);
}

BOOL CMainFrame::OnDoubleClickList(HWND, int row, int col, const POINT& pt) {
	if (row < 0)
		return FALSE;

	auto& item = m_Items[row];
	if (item.Key) {
		if (item.Type == REG_KEY_UP) {
			m_UpdateNoDelay = true;
			m_Tree.SelectItem(m_Tree.GetParentItem(m_Tree.GetSelectedItem()));
			m_Tree.EnsureVisible(m_Tree.GetSelectedItem());
			m_List.SetSelectionMark(0);
			return TRUE;
		}
		ATLASSERT(item.Type == REG_KEY);
		m_Tree.Expand(m_Tree.GetSelectedItem(), TVE_EXPAND);
		TreeHelper th(m_Tree);
		auto hItem = th.FindChild(m_Tree.GetSelectedItem(), item.Name);
		ATLASSERT(hItem);
		m_UpdateNoDelay = true;
		m_Tree.SelectItem(hItem);
		m_Tree.EnsureVisible(hItem);
		return TRUE;
	}
	else {
		auto ret = ShowValueProperties(item, row);
	}
	return FALSE;
}

bool CMainFrame::DrawItem(LPDRAWITEMSTRUCT dis) {
	if (dis->hwndItem != m_StatusBar) {
		SetMsgHandled(FALSE);
		return false;
	}

	::SetTextColor(dis->hDC, WTLHelper::IsDarkMode() ? DarkMode::getTextColor() : ::GetSysColor(COLOR_WINDOWTEXT));
	::SetBkMode(dis->hDC, TRANSPARENT);
	::DrawText(dis->hDC, m_StatusText, -1, &dis->rcItem, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
	return true;
}

LRESULT CMainFrame::OnDrawItem(UINT, WPARAM, LPARAM lp, BOOL& handled) {
	handled = DrawItem(reinterpret_cast<LPDRAWITEMSTRUCT>(lp));
	return 0;
}

LRESULT CMainFrame::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	KeyBackup::DeleteOrphans();

	::ChangeWindowMessageFilterEx(m_hWnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);

	m_Locations.Load(L"Software\\ScorpioSoftware\\TotalRegistry");
	if (AppSettings::Get().Load(L"Software\\ScorpioSoftware\\TotalRegistry")) {
		m_ReadOnly = AppSettings::Get().ReadOnly();
		m_LastKey = AppSettings::Get().LastKey().c_str();
	}

	InitLocations();

	m_hSingleInstMutex = ::CreateMutex(nullptr, FALSE, L"RegExpSingleInstanceMutex");
	// an import is done by this instance, as it shows its own dialogs
	if (AppSettings::Get().SingleInstance() && m_hSingleInstMutex && m_ImportFile.IsEmpty()) {
		if (::GetLastError() == ERROR_ALREADY_EXISTS) {
			//
			// not first instance
			//
			auto hMainWnd = ::FindWindowEx(GetParent(), m_hWnd, L"RegExpWndClass", nullptr);
			if (hMainWnd) {
				COPYDATASTRUCT cds = { 0 };
				cds.dwData = 0x1000;
				if (!m_StartKey.IsEmpty()) {
					cds.lpData = (PVOID)(PCWSTR)m_StartKey;
					cds.cbData = (m_StartKey.GetLength() + 1) * sizeof(WCHAR);
				}
				::SendMessage(hMainWnd, WM_COPYDATA, reinterpret_cast<WPARAM>(m_hWnd), reinterpret_cast<LPARAM>(&cds));
				return -1;
			}
		}
	}

	CMenuHandle menu = GetMenu();
	if (SecurityHelper::IsRunningElevated()) {
		auto fileMenu = menu.GetSubMenu(0);
		fileMenu.DeleteMenu(0, MF_BYPOSITION);
		fileMenu.DeleteMenu(0, MF_BYPOSITION);
		CString text;
		GetWindowText(text);
		text += L" (Administrator)";
		SetWindowText(text);
	}

	InitMenu(GetMenu());
	UIAddMenu(menu);
	UIAddMenu(IDR_CONTEXT);

	m_Dpi = DpiHelper::GetDpi(m_hWnd);
	CToolBarCtrl tb;
	tb.Create(m_hWnd, nullptr, nullptr, ATL_SIMPLE_TOOLBAR_PANE_STYLE, 0, ATL_IDW_TOOLBAR);
	m_hToolBar = tb;
	InitToolBar(tb);
	UIAddToolBar(tb);

	CreateSimpleReBar(ATL_SIMPLE_REBAR_NOBORDER_STYLE);
	AddSimpleReBarBand(tb, nullptr, TRUE);

	m_QuickFilter.Create(m_hWnd);
	ATLASSERT(m_QuickFilter);
	AddSimpleReBarBand(m_QuickFilter, L"Quick Filter: ", FALSE);

	CReBarCtrl rb(m_hWndToolBar);
	CRect rc;
	tb.GetItemRect(tb.GetButtonCount() - 1, &rc);
	rb.SetBandWidth(0, rc.right + 10);

	CComPtr<IAutoComplete> spAC;
	auto hr = spAC.CoCreateInstance(CLSID_AutoComplete);
	if (SUCCEEDED(hr)) {
		m_AutoCompleteStrings->CreateInstance(&m_AutoCompleteStrings);
		CRect r(0, 0, 800, 20);
		CEdit edit;
		auto hEdit = edit.Create(m_hWnd, &r, nullptr, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_WANTRETURN | WS_CLIPSIBLINGS, WS_EX_CLIENTEDGE);
		hr = spAC->Init(hEdit, m_AutoCompleteStrings->GetUnknown(), nullptr, nullptr);
		if (SUCCEEDED(hr)) {
			spAC->Enable(TRUE);
			CComQIPtr<IAutoComplete2> spAC2(spAC);
			if (spAC2) {
				spAC2->SetOptions(ACO_AUTOSUGGEST | ACO_USETAB | ACO_AUTOAPPEND);
			}
			AddSimpleReBarBand(hEdit, L"Path: ", TRUE, 0, TRUE);
			ATLVERIFY(m_AddressBar.SubclassWindow(hEdit));
		}
		else {
			m_AddressBar.DestroyWindow();
		}
	}

	//CRect r(0, 0, 200, 20);
	//m_QuickSearch.Create(m_hWnd, &r, L"", WS_CHILD | WS_VISIBLE, WS_EX_CLIENTEDGE);
	//AddSimpleReBarBand(m_QuickSearch, L"Quick search: ", TRUE, 200);

	rb.LockBands(true);

	CreateSimpleStatusBar(ATL_IDS_IDLEMESSAGE, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | SBARS_SIZEGRIP | SBT_TOOLTIPS);
	m_StatusBar.SubclassWindow(m_hWndStatusBar);

	m_hWndClient = m_MainSplitter.Create(m_hWnd, rcDefault, nullptr,
		WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0);

	m_Tree.Create(m_MainSplitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN |
		TVS_HASBUTTONS | TVS_LINESATROOT | TVS_HASLINES | TVS_SHOWSELALWAYS | TVS_EDITLABELS | TVS_INFOTIP, 0, TreeId);
	m_Tree.SetExtendedStyle(TVS_EX_DOUBLEBUFFER | TVS_EX_RICHTOOLTIP, 0);


	m_List.Create(m_MainSplitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN
		| LVS_OWNERDATA | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | LVS_EDITLABELS, 0);
	m_List.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
	UpdateImages();

	auto cm = GetColumnManager(m_List);
	cm->AddColumn(L"Name", LVCFMT_LEFT, 220, ColumnType::Name);
	cm->AddColumn(L"Type", LVCFMT_LEFT, 110, ColumnType::Type);
	cm->AddColumn(L"Size", LVCFMT_RIGHT, 70, ColumnType::Size);
	cm->AddColumn(L"Value", LVCFMT_LEFT, 250, ColumnType::Value);
	cm->AddColumn(L"Last Write", LVCFMT_LEFT, 120, ColumnType::TimeStamp);
	cm->AddColumn(L"Details", LVCFMT_LEFT, 250, ColumnType::Details);
	cm->UpdateColumns();

	m_MainSplitter.SetSplitterPanes(m_Tree, m_List);
	m_MainSplitter.SetSplitterPosPct(25);
	m_MainSplitter.UpdateSplitterLayout();

	m_FindDlg.Create(m_hWnd);

	//m_QuickSearch.SetFont(m_Tree.GetFont());

	auto pLoop = _Module.GetMessageLoop();
	ATLASSERT(pLoop != NULL);
	pLoop->AddMessageFilter(this);
	pLoop->AddIdleHandler(this);

	//
	// update UI based on settings
	//
	UISetCheck(ID_OPTIONS_SHOWEXTRAHIVES, AppSettings::Get().ShowExtraHives());
	UISetCheck(ID_VIEW_SHOWKEYSINLIST, AppSettings::Get().ShowKeysInList());
	UISetCheck(ID_OPTIONS_ALWAYSONTOP, AppSettings::Get().AlwaysOnTop());
	UISetCheck(ID_OPTIONS_AUTOREFRESH, AppSettings::Get().AutoRefresh());
	UISetCheck(ID_OPTIONS_SKIPDUPLICATEKEYS, AppSettings::Get().SkipDuplicateKeys());
	UISetCheck(ID_VIEW_DECIMALNUMBERS, AppSettings::Get().DecimalNumbers());
	UISetCheck(ID_OPTIONS_REPLACEREGEDIT, AppSettings::Get().ReplaceRegEdit());
	UpdateRegEditBridge();
	UpdateThemeUI();
	UISetCheck(ID_OPTIONS_PORTABLEMODE, ::GetFileAttributes(GetIniPath()) != INVALID_FILE_ATTRIBUTES);
	UISetCheck(ID_OPTIONS_ALLOWSINGLEINSTANCE, AppSettings::Get().SingleInstance());
	UISetCheck(ID_VIEW_ADDRESSBAR, AppSettings::Get().ViewAddressBar());
	UISetCheck(ID_VIEW_TOOLBAR, AppSettings::Get().ViewToolBar());
	UISetCheck(ID_VIEW_STATUSBAR, AppSettings::Get().ViewStatusBar());
	if (!AppSettings::Get().ViewToolBar())
		ShowBand(ToolBarBand, false);
	if (!AppSettings::Get().ViewAddressBar())
		ShowBand(AddressBarBand, false);
	if (!AppSettings::Get().ViewStatusBar())
		m_StatusBar.ShowWindow(SW_HIDE);

	SetDarkMode(AppSettings::Get().IsDarkTheme());

	auto lf = AppSettings::Get().Font();
	if (lf.lfHeight)
		m_Font.CreateFontIndirect(&lf);
	UpdateFonts();

	UISetCheck(ID_EDIT_READONLY, m_ReadOnly);
	UpdateLayout();
	PostMessage(WM_BUILD_TREE);
	UpdateUI();

	return 0;
}

LRESULT CMainFrame::OnDestroy(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& bHandled) {
	m_Watcher.Stop();
	if (m_RegEditBridge && m_RegEditBridge->IsWindow())
		m_RegEditBridge->DestroyWindow();
	m_RegEditBridge.reset();
	if (m_HandlesDlg)
		m_HandlesDlg.DestroyWindow();
	if (m_pFindAll) {
		// cancels its search; the dialog deletes itself
		m_pFindAll->DestroyWindow();
		m_pFindAll = nullptr;
	}
	// usually destroyed already, as an owned window; destroying it cancels a running job
	if (m_Snapshots && m_Snapshots->IsWindow())
		m_Snapshots->DestroyWindow();
	if (m_MonitorDlg && m_MonitorDlg->IsWindow())
		m_MonitorDlg->DestroyWindow();

	ImageIconCache::Get().Destroy();

	SaveSettings();

	m_FindDlg.Cancel();
	if (m_FindDlg)
		m_FindDlg.DestroyWindow();

	CMessageLoop* pLoop = _Module.GetMessageLoop();
	ATLASSERT(pLoop != NULL);
	pLoop->RemoveMessageFilter(this);
	pLoop->RemoveIdleHandler(this);

	m_Items.clear();

	bHandled = FALSE;
	return 1;
}

LRESULT CMainFrame::OnTimer(UINT, WPARAM id, LPARAM, BOOL&) {
	if (id == 2) {
		KillTimer(2);
		UpdateList(true);
	}
	else if (id == AutoRefreshTimer) {
		KillTimer(AutoRefreshTimer);
		if (CanAutoRefreshNow())
			RefreshWatchedKey();
		else
			SetTimer(AutoRefreshTimer, 1000);	// try again later
	}
	else if (id == HighlightTimer) {
		auto now = ::GetTickCount64();
		std::erase_if(m_Highlights, [=](auto& h) { return h.second <= now; });
		if (m_Highlights.empty())
			KillTimer(HighlightTimer);
		m_List.Invalidate();
	}
	return 0;
}

LRESULT CMainFrame::OnSetFocus(UINT, WPARAM, LPARAM, BOOL&) {
	m_Tree.SetFocus();
	return 0;
}

LRESULT CMainFrame::OnEditPaint(UINT, WPARAM wp, LPARAM, BOOL& handled) {
	CDCHandle dc((HDC)wp);
	CRect rc;
	GetClientRect(&rc);
	dc.FillSolidRect(&rc, 255);
	return 1;
}

LRESULT CMainFrame::OnShowWindow(UINT, WPARAM show, LPARAM, BOOL&) {
	static bool shown = false;
	if (show && !shown) {
		shown = true;
		auto wp = AppSettings::Get().MainWindowPlacement();
		if (wp.showCmd != SW_HIDE) {
			SetWindowPlacement(&wp);
			UpdateLayout();
		}
		if (AppSettings::Get().AlwaysOnTop())
			SetWindowPos(HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	}
	return 0;
}

LRESULT CMainFrame::OnMenuSelect(UINT, WPARAM, LPARAM, BOOL&) {
	return 0;
}

LRESULT CMainFrame::OnExit(WORD, WORD, HWND, BOOL&) {
	PostMessage(WM_CLOSE);
	return 0;
}

LRESULT CMainFrame::OnAbout(WORD, WORD, HWND, BOOL&) {
	CAboutDlg().DoModal();
	return 0;
}

LRESULT CMainFrame::OnBuildTree(UINT, WPARAM, LPARAM, BOOL&) {
	InitTree();
	m_Tree.LockWindowUpdate();

	for (size_t i = 0; i < ExtraHivesStart; i++) {
		auto& k = Registry::Keys[i];
		auto hItem = BuildTree(m_hStdReg, k.hKey, k.text);
		SetNodeData(hItem, NodeType::Key | NodeType::Predefined);
	}
	ShowExtraHives(AppSettings::Get().ShowExtraHives());
	m_Tree.Expand(m_hStdReg, TVE_EXPAND);

	auto hKey = Registry::OpenRealRegistryKey();
	if (hKey) {
		CRegKey key(hKey);
		BuildTree(m_hRealReg, key);
		m_Tree.Expand(m_hRealReg, TVE_EXPAND);
	}
	m_Tree.LockWindowUpdate(FALSE);


	if (!m_StartKey.IsEmpty()) {
		if (m_StartKey.Left(2) == L"\\\\") {
			int start = m_StartKey.Find(L"\\", 2);
			if (start == -1)
				start = m_StartKey.GetLength();

			auto remotename = m_StartKey.Mid(2, start - 2);
			ConnectRemoteRegistry(remotename);
		}

		auto hItem = GotoKey(m_StartKey);
		if (!hItem) {
			if (!m_StartKeyQuiet)
				AtlMessageBox(m_hWnd, (PCWSTR)(L"Failed to locate key " + m_StartKey), IDS_APP_TITLE, MB_ICONWARNING);
			else if (!m_LastKey.IsEmpty())
				GotoKey(m_LastKey);
		}
	}
	else if (!m_LastKey.IsEmpty())
		GotoKey(m_LastKey);

	m_Tree.SetFocus();

	if (!m_ImportFile.IsEmpty()) {
		if (m_ReadOnly)
			AtlMessageBox(m_hWnd, (PCWSTR)(L"Read Only mode is on, so " + m_ImportFile + L" was not imported. Turn off Edit / Read Only, then use File / Import."),
				IDS_APP_TITLE, MB_ICONWARNING);
		else
			ImportRegFile(m_ImportFile);
		UpdateUI();
	}

	return 0;
}

LRESULT CMainFrame::OnTreeSelChanged(int, LPNMHDR hdr, BOOL&) {
	auto tv = (NMTREEVIEW*)hdr;
	if (m_UpdateNoDelay || tv->action != TVC_BYKEYBOARD) {
		m_UpdateNoDelay = false;
		UpdateList(tv->action != TVC_UNKNOWN);
	}
	else if (tv->action == TVC_BYKEYBOARD) {
		//
		// short delay in case the user is scrolling fast
		//
		SetTimer(2, 200, nullptr);
	}
	UpdateUI();
	return 0;
}

void CMainFrame::SaveSettings() {
	WINDOWPLACEMENT wp;
	wp.length = sizeof(wp);
	if (GetWindowPlacement(&wp)) {
		AppSettings::Get().MainWindowPlacement(wp);
	}
	//
	// gather bookmarks
	//
	std::vector<std::wstring> bookmarks;
	for (auto& [name, _] : TreeHelper(m_Tree).GetChildItems(m_hBookmarks))
		bookmarks.push_back((PCWSTR)name);
	AppSettings::Get().Bookmarks(bookmarks);

	AppSettings::Get().ReadOnly(m_ReadOnly);
	AppSettings::Get().Save();
	if (AppSettings::Get().ReplaceRegEdit()) {
		// running RegEdit runs this app, which opens where RegEdit's last key says (tools such as RegJump set it)
		if (auto path = CommandLine::ToRegEditPath(m_CurrentPath); !path.IsEmpty()) {
			CRegKey key;
			if (ERROR_SUCCESS == key.Create(HKEY_CURRENT_USER, CommandLine::RegEditKey, nullptr, 0, KEY_SET_VALUE))
				key.SetStringValue(L"LastKey", path);
		}
	}
	m_Locations.Save();
}

bool CMainFrame::RestartElevated() {
	// the new instance reads the settings as it starts, so save them now
	SaveSettings();
	// it opens at the current key (a remote key needs connecting again, so not that)
	CString parameters;
	if (!m_CurrentPath.IsEmpty() && m_CurrentPath.Left(2) != L"\\\\")
		parameters = L"\"" + m_CurrentPath + L"\"";

	// with Single Instance, the new instance must not hand over to this one
	::CloseHandle(m_hSingleInstMutex);
	m_hSingleInstMutex = nullptr;
	if (SecurityHelper::RunElevated(parameters.IsEmpty() ? nullptr : (PCWSTR)parameters)) {
		PostMessage(WM_CLOSE);
		return true;
	}
	m_hSingleInstMutex = ::CreateMutex(nullptr, FALSE, L"RegExpSingleInstanceMutex");
	return false;
}

bool CMainFrame::OfferElevation(PCWSTR text, HWND hWnd) {
	if (SecurityHelper::IsRunningElevated())
		return false;
	CString message(text);
	message += L"\n\nRestart Total Registry as administrator? It opens at the current key; undo history is not kept.";
	if (IDYES != AtlMessageBox(hWnd ? hWnd : m_hWnd, (PCWSTR)message, IDS_APP_TITLE, MB_ICONWARNING | MB_YESNO))
		return false;
	return RestartElevated();
}

LRESULT CMainFrame::OnRunAsAdmin(WORD, WORD, HWND, BOOL&) {
	RestartElevated();
	return 0;
}

LRESULT CMainFrame::OnListItemChanged(int, LPNMHDR, BOOL&) {
	int selected = m_List.GetSelectionMark();
	if (selected != m_CurrentSelectedItem) {
		m_CurrentSelectedItem = selected;
		UpdateUI();
	}
	return 0;
}

LRESULT CMainFrame::OnViewRefresh(WORD, WORD, HWND, BOOL&) {
	auto path = GetCurrentKeyPath();
	TreeHelper th(m_Tree);
	th.DoForEachItem(m_hStdReg, 0, [this](auto hItem, auto state) {
		RefreshItem(hItem);
		});
	th.DoForEachItem(m_hRealReg, 0, [this](auto hItem, auto state) {
		RefreshItem(hItem);
		});
	GotoKey(path);
	return 0;
}

LRESULT CMainFrame::OnTreeItemExpanding(int, LPNMHDR hdr, BOOL&) {
	auto tv = (NMTREEVIEW*)hdr;
	CString text;
	auto h = tv->itemNew.hItem;
	m_Tree.GetItemText(m_Tree.GetChildItem(h), text);
	if (text == L"\\\\") {
		m_Tree.DeleteItem(m_Tree.GetChildItem(h));

		CWaitCursor wait;
		ExpandItem(h);
	}
	return FALSE;
}

LRESULT CMainFrame::OnShowExtraHives(WORD, WORD id, HWND, BOOL&) {
	auto show = !AppSettings::Get().ShowExtraHives();
	AppSettings::Get().ShowExtraHives(show);
	UISetCheck(id, show);
	ShowExtraHives(show);
	if (m_Tree.GetSelectedItem() == m_hStdReg)
		UpdateList();

	return 0;
}

void CMainFrame::ShowExtraHives(bool show) {
	TreeHelper th(m_Tree);
	for (size_t i = ExtraHivesStart; i < std::size(Registry::Keys); i++) {
		auto& k = Registry::Keys[i];
		auto hItem = th.FindChild(m_hStdReg, k.text);
		if (show && !hItem) {
			hItem = BuildTree(m_hStdReg, k.hKey, k.text);
			SetNodeData(hItem, NodeType::Key | NodeType::Predefined);
		}
		else if (!show && hItem) {
			// don't leave the selection in a removed subtree
			for (auto hSel = m_Tree.GetSelectedItem(); hSel; hSel = m_Tree.GetParentItem(hSel)) {
				if (hSel == hItem) {
					m_Tree.SelectItem(m_hStdReg);
					break;
				}
			}
			m_Tree.DeleteItem(hItem);
		}
	}
}

LRESULT CMainFrame::OnTreeGetInfoTip(int, LPNMHDR hdr, BOOL&) {
	// what HKEY_CURRENT_USER and the other roots that show other keys are; other items keep the default tooltip
	auto tip = reinterpret_cast<NMTVGETINFOTIP*>(hdr);
	if ((GetNodeData(tip->hItem) & (NodeType::Predefined | NodeType::RemoteRegistry)) != NodeType::Predefined)
		return 0;
	CString name;
	m_Tree.GetItemText(tip->hItem, name);
	auto text = Registry::DescribeRootKey(name, Helpers::GetCurrentUserSid());
	if (!text.IsEmpty())
		wcsncpy_s(tip->pszText, tip->cchTextMax, text, _TRUNCATE);
	return 0;
}

LRESULT CMainFrame::OnSkipDuplicateKeys(WORD, WORD id, HWND, BOOL&) {
	// whole-Registry searches leave out keys that are views of or links to others (RegistrySearcher::GetDuplicateKeys);
	// applies to the next search (a paused one can't continue with other options)
	auto on = !AppSettings::Get().SkipDuplicateKeys();
	AppSettings::Get().SkipDuplicateKeys(on);
	UISetCheck(id, on);
	return 0;
}

LRESULT CMainFrame::OnAutoRefresh(WORD, WORD id, HWND, BOOL&) {
	auto on = !AppSettings::Get().AutoRefresh();
	AppSettings::Get().AutoRefresh(on);
	UISetCheck(id, on);
	UpdateWatch();
	// catch up with changes made while it was off (not highlighted, as the watch's baseline is now)
	if (m_Watcher.IsWatching())
		RefreshWatchedKey();
	return 0;
}

LRESULT CMainFrame::OnDecimalNumbers(WORD, WORD id, HWND, BOOL&) {
	auto decimal = !AppSettings::Get().DecimalNumbers();
	AppSettings::Get().DecimalNumbers(decimal);
	UISetCheck(id, decimal);
	for (size_t i = 0; i < m_Items.size(); i++)
		m_Items[i].ResetData();
	m_List.Invalidate();
	return 0;
}

//
// watches the key shown in the list, when auto refresh is on
//
void CMainFrame::UpdateWatch() {
	bool watch = AppSettings::Get().AutoRefresh() && m_CurrentKey && !m_CurrentPath.IsEmpty()
		&& (m_CurrentNodeType & NodeType::Key) == NodeType::Key;
	if (!watch) {
		m_Watcher.Stop();
		m_Snapshot.clear();
		m_Highlights.clear();
		KillTimer(AutoRefreshTimer);
		KillTimer(HighlightTimer);
		m_List.Invalidate();
		return;
	}
	if (m_Watcher.IsWatching() && m_Watcher.GetPath() == m_CurrentPath)
		return;		// the same key was refreshed

	m_Highlights.clear();
	KillTimer(AutoRefreshTimer);
	KillTimer(HighlightTimer);
	// the cookie tells notifications of an earlier key, still in the message queue, from this one's
	auto cookie = ++m_WatchCookie;
	auto hWnd = m_hWnd;
	auto msg = WM_KEY_CHANGED;
	if (m_Watcher.Watch(m_CurrentPath, [=] { ::PostMessage(hWnd, msg, cookie, 0); }))
		m_Snapshot = TakeSnapshot();
	else
		m_Snapshot.clear();	// remote and root keys are not watched
}

LRESULT CMainFrame::OnWatchedKeyChanged(UINT, WPARAM cookie, LPARAM, BOOL&) {
	if (cookie != m_WatchCookie || !m_Watcher.IsWatching())
		return 0;

	// watch for the next change right away; changes until the timer fires are shown together
	if (!m_Watcher.Rearm())
		m_Watcher.Stop();	// e.g. the key was deleted; the refresh moves to a key that exists
	SetTimer(AutoRefreshTimer, AutoRefreshDelay);
	return 0;
}

bool CMainFrame::CanAutoRefreshNow() const {
	// not while a dialog is open, or the user is typing a path or editing a name
	return IsWindowEnabled() && ::GetFocus() != m_AddressBar && !m_Tree.GetEditControl() && !m_List.GetEditControl();
}

void CMainFrame::RefreshWatchedKey() {
	auto hItem = m_Tree.GetSelectedItem();
	if (!hItem || GetFullNodePath(hItem) != m_CurrentPath)
		return;

	auto exists = [&](HTREEITEM h) {
		auto key = Registry::OpenKey(GetFullNodePath(h), KEY_QUERY_VALUE);
		auto error = ::GetLastError();
		return key || (error != ERROR_FILE_NOT_FOUND && error != ERROR_KEY_DELETED);
	};
	if (!exists(hItem)) {
		// deleted: show the nearest ancestor that still exists
		auto hParent = m_Tree.GetParentItem(hItem);
		while (hParent && (GetNodeData(hParent) & NodeType::Key) == NodeType::Key && !exists(hParent))
			hParent = m_Tree.GetParentItem(hParent);
		if (hParent) {
			m_Tree.SelectItem(hParent);
			SyncTreeItem(hParent);
		}
		return;
	}

	SyncTreeItem(hItem);

	//
	// rebuild the list, keeping the selection, focus and scroll position
	//
	std::set<std::pair<bool, CString>> selected;
	for (int i = m_List.GetNextItem(-1, LVNI_SELECTED); i >= 0; i = m_List.GetNextItem(i, LVNI_SELECTED))
		selected.insert({ m_Items[i].Key, m_Items[i].Name });
	std::optional<std::pair<bool, CString>> focused;
	if (auto i = m_List.GetNextItem(-1, LVNI_FOCUSED); i >= 0)
		focused = std::pair(m_Items[i].Key, m_Items[i].Name);
	auto top = m_List.GetTopIndex();
	auto before = std::move(m_Snapshot);

	UpdateList();

	for (int i = 0; i < (int)m_Items.size(); i++) {
		std::pair id(m_Items[i].Key, m_Items[i].Name);
		UINT state = (selected.contains(id) ? LVIS_SELECTED : 0) | (focused == id ? LVIS_FOCUSED : 0);
		if (state)
			m_List.SetItemState(i, state, state);
	}
	if (auto newTop = m_List.GetTopIndex(); newTop != top && m_List.GetItemCount() > 0) {
		CRect rc;
		m_List.GetItemRect(0, &rc, LVIR_BOUNDS);
		m_List.Scroll(CSize(0, (top - newTop) * rc.Height()));
	}

	//
	// highlight values and subkeys that are new or changed
	//
	m_Snapshot = TakeSnapshot();
	auto expiry = ::GetTickCount64() + HighlightDuration;
	for (auto& [name, hash] : m_Snapshot) {
		if (auto it = before.find(name); it == before.end() || it->second != hash)
			m_Highlights[name] = expiry;
	}
	if (!m_Highlights.empty())
		SetTimer(HighlightTimer, 250);
	m_List.Invalidate();
}

//
// a fingerprint of the shown key's subkeys and values, to find what changed: "k:name" -> 0, "v:name" -> hash of type and data
//
std::map<CString, size_t> CMainFrame::TakeSnapshot() const {
	std::map<CString, size_t> snapshot;
	auto key = Registry::OpenKey(m_CurrentPath, KEY_READ);
	if (!key)
		return snapshot;

	Registry::EnumSubKeys(key.Get(), [&](auto name, const auto&) {
		snapshot[CString(L"k:") + name] = 0;
		return true;
		});
	std::vector<BYTE> data;
	Registry::EnumKeyValues(key.Get(), [&](auto type, auto name, auto size) {
		data.resize(size);
		DWORD bytes = size;
		size_t hash = type;
		if (ERROR_SUCCESS == ::RegQueryValueEx(key.Get(), name, nullptr, nullptr, data.data(), &bytes))
			hash ^= std::hash<std::string_view>()(std::string_view((char const*)data.data(), bytes)) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
		snapshot[CString(L"v:") + name] = hash;
		return true;
		});
	return snapshot;
}

bool CMainFrame::IsHighlighted(RegistryItem const& item) const {
	if (item.Type == REG_KEY_UP)
		return false;
	auto it = m_Highlights.find((item.Key ? L"k:" : L"v:") + item.Name);
	return it != m_Highlights.end() && it->second > ::GetTickCount64();
}

LRESULT CMainFrame::OnShowKeysInList(WORD, WORD id, HWND, BOOL&) {
	AppSettings::Get().ShowKeysInList(!AppSettings::Get().ShowKeysInList());
	UISetCheck(id, AppSettings::Get().ShowKeysInList());
	UpdateList();

	return 0;
}

LRESULT CMainFrame::OnAlwaysOnTop(WORD, WORD id, HWND, BOOL&) {
	bool top = !(GetExStyle() & WS_EX_TOPMOST);
	SetWindowPos(top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	AppSettings::Get().AlwaysOnTop(top);
	UISetCheck(id, top);

	return 0;
}

LRESULT CMainFrame::OnFocusChanged(int, LPNMHDR hdr, BOOL&) {
	if (hdr->hwndFrom == m_List || hdr->hwndFrom == m_Tree)
		UpdateUI();
	return 0;
}

LRESULT CMainFrame::OnNewKey(WORD, WORD id, HWND, BOOL&) {
	m_Tree.GetSelectedItem().Expand(TVE_EXPAND);
	auto hItem = InsertKeyItem(m_Tree.GetSelectedItem(), L"(NewKey)");
	hItem.EnsureVisible();
	m_NewKeyItem = hItem;
	m_NewKeyVolatile = id == ID_NEW_VOLATILEKEY;
	if (!m_Tree.EditLabel(hItem)) {
		// editing was refused: don't leave an item for a key that doesn't exist
		m_NewKeyItem = nullptr;
		m_Tree.DeleteItem(hItem);
	}
	return 0;
}

LRESULT CMainFrame::OnNewLink(WORD, WORD, HWND, BOOL&) {
	CCreateLinkDlg dlg;
	if (dlg.DoModal(m_hWnd) != IDOK)
		return 0;

	auto hParent = m_Tree.GetSelectedItem();
	auto cmd = std::make_shared<CreateLinkCommand>(GetFullNodePath(hParent), dlg.GetName(), dlg.GetTarget(), dlg.IsVolatile(),
		CreatedKeyCallback());
	m_Tree.Expand(hParent, TVE_EXPAND);
	if (!m_CmdMgr.AddCommand(cmd))
		DisplayError(L"Failed to create the link");
	UpdateUI();
	return 0;
}

LRESULT CMainFrame::OnEditReadOnly(WORD, WORD id, HWND, BOOL&) {
	m_ReadOnly = !m_ReadOnly;
	UISetCheck(id, m_ReadOnly);
	UpdateUI();

	return 0;
}

LRESULT CMainFrame::OnTreeBeginEdit(int, LPNMHDR hdr, BOOL&) {
	auto tv = (NMTVDISPINFO*)hdr;
	return m_ReadOnly || (GetNodeData(tv->item.hItem) & (NodeType::Key | NodeType::Predefined)) != NodeType::Key;
}

LRESULT CMainFrame::OnTreeEndEdit(int, LPNMHDR hdr, BOOL&) {
	auto& item = ((NMTVDISPINFO*)hdr)->item;
	//
	// creating a key or renaming one is decided by the item being edited, not by state set earlier:
	// state left over from an edit that ended some other way turned renames into creations,
	// so ending a rename without a change deleted the key's item (#91)
	//
	auto op = item.hItem == m_NewKeyItem ? (m_NewKeyVolatile ? Operation::CreateVolatileKey : Operation::CreateKey) : Operation::RenameKey;
	m_NewKeyItem = nullptr;
	if (item.pszText == nullptr) {
		//
		// cancelled
		//
		if (op != Operation::RenameKey)
			m_Tree.DeleteItem(item.hItem);
		return FALSE;
	}
	switch (op) {
		case Operation::CreateKey:
		case Operation::CreateVolatileKey:
		{
			auto hItem = item.hItem;
			auto hParent = m_Tree.GetParentItem(hItem);
			auto cmd = std::make_shared<CreateKeyCommand>(GetFullNodePath(hParent), item.pszText, nullptr,
				op == Operation::CreateVolatileKey ? REG_OPTION_VOLATILE : 0);
			if (!m_CmdMgr.AddCommand(cmd)) {
				DisplayError(L"Failed to create key");
				m_Tree.DeleteItem(hItem);
				return FALSE;
			}
			// the item is already in the tree; later redos add it
			cmd->SetCallback(CreatedKeyCallback());
			//
			// the label is committed only after returning, but selecting the item
			// refreshes the list using the item's text, so set it now
			//
			m_Tree.SetItemText(hItem, item.pszText);
			m_Tree.SelectItem(hItem);
			return TRUE;
		}
		case Operation::RenameKey:
		{
			CString name;
			m_Tree.GetItemText(item.hItem, name);
			auto cb = [this](auto& cmd, bool) {
				auto hParent = FindItemByPath(cmd.GetPath());
				ATLASSERT(hParent);
				TreeHelper th(m_Tree);
				auto hItem = th.FindChild(hParent, cmd.GetName());
				ATLASSERT(hItem);
				m_Tree.SetItemText(hItem, cmd.GetNewName());
				return true;
			};
			auto hParent = m_Tree.GetParentItem(item.hItem);
			auto cmd = std::make_shared<RenameKeyCommand>(GetFullNodePath(hParent), name, item.pszText);
			if (!m_CmdMgr.AddCommand(cmd)) {
				DisplayError(L"Failed to rename key");
				return FALSE;
			}
			cmd->SetCallback(cb);
			return TRUE;
		}
	}
	return FALSE;
}

LRESULT CMainFrame::OnEditUndo(WORD, WORD, HWND, BOOL&) {
	ATLASSERT(m_CmdMgr.CanUndo());
	auto name = m_CmdMgr.GetUndoCommand()->GetCommandName();
	if (!m_CmdMgr.Undo())
		DisplayError(L"Failed to undo " + name);
	UpdateUI();

	return 0;
}

LRESULT CMainFrame::OnEditRedo(WORD, WORD, HWND, BOOL&) {
	ATLASSERT(m_CmdMgr.CanRedo());
	auto name = m_CmdMgr.GetRedoCommand()->GetCommandName();
	if (!m_CmdMgr.Redo())
		DisplayError(L"Failed to redo " + name);
	UpdateUI();

	return 0;
}

LRESULT CMainFrame::OnTreeContextMenu(int, LPNMHDR hdr, BOOL&) {
	CPoint pt;
	::GetCursorPos(&pt);
	CPoint pt2(pt);
	m_Tree.ScreenToClient(&pt);
	UINT flags;
	auto hItem = m_Tree.HitTest(pt, &flags);
	if (hItem) {
		m_Tree.SelectItem(hItem);
		if (hItem == m_hStdReg || hItem == m_hLocalRoot)
			return 0;

		CMenu menu;
		menu.LoadMenu(IDR_CONTEXT);
		UpdateUI();
		int subMenu = -1;
		auto type = GetNodeData(hItem);
		if ((type & NodeType::Bookmark) == NodeType::Bookmark)
			subMenu = 7;
		if (subMenu < 0)
			subMenu = (type & NodeType::RemoteRegistry) == NodeType::RemoteRegistry ? 5 : 0;

		auto hMenu = menu.GetSubMenu(subMenu);
		if ((type & NodeType::Hive) == NodeType::Hive) {
			//
			// add jump to hive file
			//
			hMenu.InsertMenu(0, MF_BYPOSITION, ID_KEY_JUMPTOHIVEFILE, L"Jump &Hive File...");
		}

		hMenu.AppendMenu(MF_SEPARATOR);
		auto path = GetCurrentKeyPath();
		auto currentHive = path.Mid(0, path.Find(L"\\", 0));
		if (currentHive == L"HKEY_CURRENT_USER") {
			auto destination = L"HKEY_LOCAL_MACHINE" + path.Mid(currentHive.GetLength());
			auto key = Registry::OpenKey(destination, KEY_QUERY_VALUE);
			if (key)
				hMenu.AppendMenu(MF_STRING, ID_GOTOHIVE_LOCALMACHINE, L"Goto HKEY_LOCAL_MACHINE");
			if (path.MakeUpper().Find(L"HKEY_CURRENT_USER\\SOFTWARE\\CLASSES") == 0)
				hMenu.AppendMenu(MF_STRING, ID_GOTOHIVE_CLASSESROOT, L"Goto HKEY_CLASSES_ROOT");
		}
		else if (currentHive == L"HKEY_LOCAL_MACHINE") {
			auto destination = L"HKEY_CURRENT_USER" + path.Mid(currentHive.GetLength());
			auto key = Registry::OpenKey(destination, KEY_QUERY_VALUE);
			if (key)
				hMenu.AppendMenu(MF_STRING, ID_GOTOHIVE_CURRENTUSER, L"Goto HKEY_CURRENT_USER");
			if (path.MakeUpper().Find(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\CLASSES") == 0)
				hMenu.AppendMenu(MF_STRING, ID_GOTOHIVE_CLASSESROOT, L"Goto HKEY_CLASSES_ROOT");
		}
		else if (currentHive == L"HKEY_CLASSES_ROOT") {
			auto destination = L"HKEY_LOCAL_MACHINE\\SOFTWARE\\CLASSES" + path.Mid(currentHive.GetLength());
			auto key = Registry::OpenKey(destination, KEY_QUERY_VALUE);
			if (key)
				hMenu.AppendMenu(MF_STRING, ID_GOTOHIVE_LOCALMACHINE, L"Goto HKEY_LOCAL_MACHINE");
			destination = L"HKEY_CURRENT_USER\\SOFTWARE\\CLASSES" + path.Mid(currentHive.GetLength());
			key = Registry::OpenKey(destination, KEY_QUERY_VALUE);
			if (key)
				hMenu.AppendMenu(MF_STRING, ID_GOTOHIVE_CURRENTUSER, L"Goto HKEY_CURRENT_USER");
		}
		auto lastMenuItem = hMenu.GetMenuItemID(hMenu.GetMenuItemCount()-1);
		if (lastMenuItem == 0)
			hMenu.DeleteMenu(hMenu.GetMenuItemCount()-1, MF_BYPOSITION);
		
		ShowContextMenu(hMenu, 0, pt2.x, pt2.y);
	}
	return 0;
}

LRESULT CMainFrame::OnTreeKeyDown(int, LPNMHDR hdr, BOOL&) {
	auto tv = (NMTVKEYDOWN*)hdr;
	switch (tv->wVKey) {
		case VK_TAB:
			m_List.SetFocus();
			if (m_List.GetSelectedCount() == 0)
				m_List.SetItemState(0, LVIS_SELECTED, LVIS_SELECTED);
			return TRUE;

		case VK_APPS:
			CRect rc;
			if (m_Tree.GetItemRect(m_Tree.GetSelectedItem(), &rc, TRUE)) {
				InvokeTreeContextMenu(rc.CenterPoint());
				return TRUE;
			}
			break;
	}
	return 0;
}

LRESULT CMainFrame::OnListKeyDown(int, LPNMHDR hdr, BOOL&) {
	auto lv = (NMLVKEYDOWN*)hdr;
	switch (lv->wVKey) {
		case VK_TAB:
			m_Tree.SetFocus();
			break;

		case VK_RETURN:
			OnDoubleClickList(m_List, m_List.GetSelectionMark(), 0, POINT());
			break;
	}
	return 0;
}

LRESULT CMainFrame::OnEditFind(WORD, WORD, HWND, BOOL&) {
	m_FindDlg.UpdateUI();
	m_FindDlg.ShowWindow(SW_SHOW);

	return 0;
}

LRESULT CMainFrame::OnRunOnUIThread(UINT, WPARAM, LPARAM lp, BOOL&) {
	auto f = reinterpret_cast<std::function<void()>*>(lp);
	(*f)();
	return 0;
}

LRESULT CMainFrame::OnSearchFindNext(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/) {
	m_FindDlg.ShowWindow(SW_SHOW);
	m_FindDlg.SetFocus();
	m_FindDlg.FindNext();

	return 0;
}

LRESULT CMainFrame::OnSearchFindPrevious(WORD, WORD, HWND, BOOL&) {
	m_FindDlg.ShowWindow(SW_SHOW);
	m_FindDlg.SetFocus();
	m_FindDlg.FindPrevious();
	return 0;
}

LRESULT CMainFrame::OnEditRename(WORD, WORD, HWND, BOOL&) {
	if (::GetFocus() == m_Tree) {
		m_Tree.EditLabel(m_Tree.GetSelectedItem());
	}
	else if (::GetFocus() == m_List) {
		auto index = m_List.GetSelectionMark();
		if (index >= 0) {
			m_CurrentOperation = m_Items[index].Key ? Operation::RenameKey : Operation::RenameValue;
			m_List.EditLabel(index);
		}
	}
	return 0;
}

LRESULT CMainFrame::OnEditCopy(WORD, WORD, HWND, BOOL&) {
	if (::GetFocus() == m_Tree) {
		ClipboardItem item;
		item.Key = true;
		item.Path = GetFullParentNodePath(m_Tree.GetSelectedItem());
		m_Tree.GetItemText(m_Tree.GetSelectedItem(), item.Name);
		m_Clipboard.Items.clear();
		m_Clipboard.Items.push_back(item);
		m_Clipboard.Operation = ClipboardOperation::Copy;
	}
	else {
		ATLASSERT(::GetFocus() == m_List);
		auto count = m_List.GetSelectedCount();
		ATLASSERT(count >= 1);
		int index = -1;
		auto path = GetFullNodePath(m_Tree.GetSelectedItem());
		m_Clipboard.Items.clear();
		CString text;		// for standard clipboard
		for (UINT i = 0; i < count; i++) {
			index = m_List.GetNextItem(index, LVIS_SELECTED);
			ATLASSERT(index >= 0);
			text += ListViewHelper::GetRowAsString(m_List, index, L"\t") + L"\n";
			ClipboardItem ci;
			ci.Path = path;
			auto& item = m_Items[index];
			ci.Key = item.Key;
			ci.Name = item.Name;
			m_Clipboard.Items.push_back(ci);
		}
		ClipboardHelper::CopyText(m_hWnd, text);
		m_Clipboard.Operation = ClipboardOperation::Copy;
	}
	UpdateUI();
	return 0;
}

LRESULT CMainFrame::OnEditCut(WORD code, WORD id, HWND hWndCtl, BOOL& bHandled) {
	OnEditCopy(code, id, hWndCtl, bHandled);
	if (m_Clipboard.Operation == ClipboardOperation::Copy)
		m_Clipboard.Operation = ClipboardOperation::Cut;
	return 0;
}

LRESULT CMainFrame::OnEditPaste(WORD, WORD, HWND, BOOL&) {
	ATLASSERT(!m_Clipboard.Items.empty());
	auto cb = [this](auto& cmd, bool) {
		RefreshItem(m_Tree.GetSelectedItem());
		UpdateList();
		return true;
	};

	auto list = std::make_shared<AppCommandList>(nullptr, cb);
	auto path = GetFullNodePath(m_Tree.GetSelectedItem());
	bool cut = m_Clipboard.Operation == ClipboardOperation::Cut;
	if (cut) {
		// moving a key into itself would delete the copy along with the source
		for (auto& item : m_Clipboard.Items) {
			if (item.Key && Registry::IsKeyInTree(path, item.Path + L"\\" + item.Name)) {
				AtlMessageBox(m_hWnd, (PCWSTR)(L"Cannot move the key " + item.Name + L" into itself or into one of its subkeys."),
					IDS_APP_TITLE, MB_ICONERROR);
				return 0;
			}
		}
	}
	for (auto& item : m_Clipboard.Items) {
		// moving an item to where it already is does nothing
		if (cut && Registry::IsSameKey(path, item.Path))
			continue;

		std::shared_ptr<AppCommand> cmd;
		if (item.Key)
			cmd = std::make_shared<CopyKeyCommand>(item.Path, item.Name, path);
		else
			cmd = std::make_shared<CopyValueCommand>(item.Path, item.Name, path);
		list->AddCommand(cmd);
		if (cut) {
			if (item.Key)
				cmd = std::make_shared<DeleteKeyCommand>(item.Path, item.Name, GetDeleteKeyCommandCallback());
			else
				cmd = std::make_shared<DeleteValueCommand>(item.Path, item.Name);
			list->AddCommand(cmd);
		}
	}
	if (list->GetCount() == 0)
		return 0;
	if (list->GetCount() == 1)
		list->SetCommandName(list->GetCommand(0)->GetCommandName());
	else
		list->SetCommandName(L"Paste");
	if (!m_CmdMgr.AddCommand(list))
		DisplayError(L"Paste failed");
	return 0;
}

LRESULT CMainFrame::OnEditDelete(WORD, WORD, HWND, BOOL&) {
	if (::GetFocus() == m_Tree) {
		auto hItem = m_Tree.GetSelectedItem();
		auto path = GetFullParentNodePath(hItem);
		CString name;
		m_Tree.GetItemText(hItem, name);
		auto cmd = std::make_shared<DeleteKeyCommand>(path, name, GetDeleteKeyCommandCallback());
		if (!m_CmdMgr.AddCommand(cmd))
			DisplayError(L"Failed to delete key");
	}
	else if (::GetFocus() == m_List) {
		auto count = m_List.GetSelectedCount();
		ATLASSERT(count >= 1);
		int index = -1;
		auto cb = [this](auto& cmd, auto) {
			auto cmd0 = std::static_pointer_cast<DeleteValueCommand>(cmd.GetCommand(0));
			if (GetFullNodePath(m_Tree.GetSelectedItem()) == cmd0->GetPath()) {
				RefreshItem(m_Tree.GetSelectedItem());
				UpdateList();
				UpdateUI();
			}
			return true;
		};
		auto list = std::make_shared<AppCommandList>(L"", cb);
		auto path = GetFullNodePath(m_Tree.GetSelectedItem());
		for (UINT i = 0; i < count; i++) {
			index = m_List.GetNextItem(index, LVIS_SELECTED);
			ATLASSERT(index >= 0);
			auto& item = m_Items[index];
			if (item.Type == REG_KEY_UP) {
				count--;
				continue;
			}
			std::shared_ptr<AppCommand> cmd;
			if (item.Key) {
				cmd = std::make_shared<DeleteKeyCommand>(path, item.Name);
			}
			else {
				cmd = std::make_shared<DeleteValueCommand>(path, item.Name);
			}
			list->AddCommand(cmd);
		}
		if (count == 0)	// only up key selected
			return 0;

		if (count == 1)
			list->SetCommandName(list->GetCommand(0)->GetCommandName());
		else
			list->SetCommandName(L"Delete");
		if (!m_CmdMgr.AddCommand(list))
			DisplayError(L"Delete failed.");
	}
	return 0;
}

LRESULT CMainFrame::OnTreeRefresh(WORD, WORD, HWND, BOOL&) {
	RefreshItem(m_Tree.GetSelectedItem());
	return 0;
}

LRESULT CMainFrame::OnCopyFullKeyName(WORD, WORD, HWND, BOOL&) {
	ClipboardHelper::CopyText(m_hWnd, GetFullNodePath(m_Tree.GetSelectedItem()));
	return 0;
}

LRESULT CMainFrame::OnCopyAsRegAdd(WORD, WORD, HWND, BOOL&) {
	CString commands;
	bool ok = true;
	if (::GetFocus() == m_List && m_List.GetSelectedCount() > 0) {
		auto path = GetFullNodePath(m_Tree.GetSelectedItem());
		for (int index = -1; (index = m_List.GetNextItem(index, LVIS_SELECTED)) >= 0; ) {
			auto& item = m_Items[index];
			if (item.Type == REG_KEY_UP)
				continue;
			if (item.Key)
				ok &= RegAddExport::AddKey(path.IsEmpty() ? item.Name : path + L"\\" + item.Name, commands);
			else
				ok &= RegAddExport::AddValue(path, item.Name, commands);
		}
	}
	else {
		ok = RegAddExport::AddKey(GetFullNodePath(m_Tree.GetSelectedItem()), commands);
	}

	if (commands.IsEmpty()) {
		AtlMessageBox(m_hWnd, L"There is nothing to copy: reg.exe can't use keys in the real Registry (REGISTRY), or the key can't be opened.",
			IDS_APP_TITLE, MB_ICONWARNING);
		return 0;
	}
	ClipboardHelper::CopyText(m_hWnd, commands);
	int lines = 0;
	for (int i = 0; i < commands.GetLength(); i++)
		lines += commands[i] == L'\n';
	SetStatusText(std::format(L"Copied {} command line(s){}", lines, ok ? L"" : L"; some items could not be read").c_str());
	return 0;
}

LRESULT CMainFrame::OnCopyKeyName(WORD, WORD, HWND, BOOL&) {
	CString text;
	m_Tree.GetItemText(m_Tree.GetSelectedItem(), text);
	ClipboardHelper::CopyText(m_hWnd, text);
	return 0;
}

LRESULT CMainFrame::OnKnownLocation(WORD, WORD id, HWND, BOOL&) {
	// the menu items are numbered in the locations' order (names in different groups may be the same)
	int index = id - ID_LOCATION_FIRST;
	if (index < 0 || index >= m_Locations.GetCount())
		return 0;
	auto path = std::next(m_Locations.begin(), index)->second;
	CString addressBar;
	m_AddressBar.GetWindowText(addressBar);
	if (addressBar.Left(2) == L"\\\\") {
		int start = addressBar.Find(L"\\", 2);
		if (start == -1)
			start = addressBar.GetLength();

		auto remotename = addressBar.Mid(2, start - 2);

		int startPath = path.Find(L"\\", 0);
		auto hkcuKey = path.Mid(0, startPath);

		if (hkcuKey == L"HKEY_CURRENT_USER") {
			start = addressBar.Find(L"\\", start + 2);
			int startUserKey = start + 1;
			start = addressBar.Find(L"\\", start + 2);

			if (start == -1)
				start = addressBar.GetLength();

			auto userKey = addressBar.Mid(startUserKey, start - startUserKey);
			if (userKey.Find(L"S-1-5") == 0) {
				path = "HKEY_USERS\\" + userKey + path.Mid(startPath, path.GetLength());
			}
		}

		GotoKey("\\\\"+ remotename + "\\" + path);

		return 0;
	}
	if (!GotoKey(path))
		AtlMessageBox(m_hWnd, std::format(L"Location {} not found", (PCWSTR)path).c_str(), IDS_APP_TITLE, MB_ICONWARNING);
	return 0;
}

LRESULT CMainFrame::OnFindAll(WORD, WORD, HWND, BOOL&) {
	if (!m_pFindAll) {
		auto dlg = new CFindAllDlg(this);
		dlg->Create(nullptr);
		dlg->ShowWindow(SW_SHOW);
		::SetForegroundWindow(dlg->m_hWnd);
		m_pFindAll = dlg;
	}
	else {
		m_pFindAll->ShowWindow(SW_SHOW);
	}
	return 0;
}

LRESULT CMainFrame::OnSnapshots(WORD, WORD, HWND, BOOL&) {
	if (!m_Snapshots) {
		m_Snapshots = std::make_unique<CSnapshotDlg>(this);
		m_Snapshots->SetKeyPath(GetCurrentKeyPath());
		m_Snapshots->Create(m_hWnd);
	}
	else {
		m_Snapshots->SetKeyPath(GetCurrentKeyPath());
	}
	m_Snapshots->ShowWindow(SW_SHOW);
	m_Snapshots->SetActiveWindow();
	return 0;
}

LRESULT CMainFrame::OnMonitor(WORD, WORD, HWND, BOOL&) {
	if (!m_MonitorDlg) {
		m_MonitorDlg = std::make_unique<CMonitorDlg>(this);
		m_MonitorDlg->Create(m_hWnd);
	}
	m_MonitorDlg->ShowWindow(SW_SHOW);
	m_MonitorDlg->SetActiveWindow();
	return 0;
}

LRESULT CMainFrame::OnKeyPermissions(WORD, WORD, HWND, BOOL&) {
	auto path = GetFullNodePath(m_Tree.GetSelectedItem());
	SecurityHelper::EnablePrivilege(SE_TAKE_OWNERSHIP_NAME, true);
	if (::GetFocus() == m_List) {
		auto& item = m_Items[m_List.GetSelectionMark()];
		ATLASSERT(item.Key);
		path += L"\\" + item.Name;
	}
	auto readonly = m_ReadOnly;
	// changing permissions also updates the subkeys that inherit them, so they're enumerated
	auto key = Registry::OpenKey(path, READ_CONTROL | (readonly ? 0 : (WRITE_DAC | WRITE_OWNER | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE)));
	if (!key && ::GetLastError() == ERROR_ACCESS_DENIED) {
		key = Registry::OpenKey(path, READ_CONTROL);
		readonly = true;
	}
	if (!key && ::GetLastError() == ERROR_ACCESS_DENIED) {
		key = Registry::OpenKey(path, MAXIMUM_ALLOWED);
	}
	if (!key) {
		DisplayError(L"Failed to open key");
	}
	else {
		CSecurityInformation si(key, path, readonly);
		::EditSecurity(m_hWnd, &si);
	}
	SecurityHelper::EnablePrivilege(SE_TAKE_OWNERSHIP_NAME, false);
	return 0;
}

LRESULT CMainFrame::OnNewValue(WORD, WORD id, HWND, BOOL&) {
	static const DWORD types[] = { REG_DWORD, REG_QWORD, REG_SZ, REG_MULTI_SZ, REG_EXPAND_SZ, REG_BINARY };
	ATLASSERT(id - ID_NEW_DWORDVALUE < _countof(types));
	RegistryItem item;
	item.Name = L"NewValue";
	item.Type = types[id - ID_NEW_DWORDVALUE];
	item.Key = false;
	m_Items.push_back(item);
	m_List.SetItemCountEx(m_List.GetItemCount() + 1, LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
	m_CurrentOperation = Operation::CreateValue;
	if (!m_List.EditLabel((int)m_Items.size() - 1))
		RemoveNewValueRow();
	return 0;
}

void CMainFrame::RemoveNewValueRow() {
	// the row OnNewValue added for a value that wasn't created
	m_CurrentOperation = Operation::None;
	if (!m_Items.empty())
		m_Items.erase(m_Items.size() - 1);
	m_List.SetItemCountEx((int)m_Items.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
	m_List.Invalidate();
}

LRESULT CMainFrame::OnListBeginEdit(int /*idCtrl*/, LPNMHDR pnmh, BOOL& /*bHandled*/) {
	if (m_ReadOnly)
		return TRUE;

	// a new value's row is being named; any other edit renames its item, whatever was set before
	auto lv = (NMLVDISPINFO*)pnmh;
	auto& item = m_Items[lv->item.iItem];
	if (m_CurrentOperation != Operation::CreateValue || lv->item.iItem != (int)m_Items.size() - 1)
		m_CurrentOperation = item.Key ? Operation::RenameKey : Operation::RenameValue;
	return FALSE;
}

LRESULT CMainFrame::OnProperties(WORD, WORD, HWND, BOOL&) {
	CString keyPath;
	if (::GetFocus() == m_List) {
		auto index = m_List.GetSelectionMark();
		if (index < 0)
			return 0;
		auto& item = m_Items[index];
		if (!item.Key)
			return (LRESULT)ShowValueProperties(item, index);
		if (item.Type == REG_KEY_UP)
			return 0;
		keyPath = m_CurrentPath.IsEmpty() ? item.Name : m_CurrentPath + L"\\" + item.Name;
	}
	else {
		auto hItem = m_Tree.GetSelectedItem();
		if ((GetNodeData(hItem) & NodeType::Key) != NodeType::Key)
			return 0;
		keyPath = GetFullNodePath(hItem);
	}

	KeyInfo info;
	{
		CWaitCursor wait;
		if (!Registry::GetKeyInfo(keyPath, info)) {
			DisplayError(L"Failed to open " + keyPath);
			return 0;
		}
	}
	CKeyPropertiesDlg dlg(keyPath, info);
	if (dlg.DoModal(m_hWnd) == CKeyPropertiesDlg::IDC_GOTO_SAME)
		GotoKey(dlg.GetSamePath());
	return 0;
}

void CMainFrame::DisplayBackupRestorePrivilegeError() {
	PCWSTR text = L"Exporting, importing, and loading hives require the Backup/Restore privileges, which administrators have.";
	if (!OfferElevation(text) && SecurityHelper::IsRunningElevated())
		AtlMessageBox(m_hWnd, text, IDS_APP_TITLE, MB_ICONERROR);
}

LRESULT CMainFrame::OnExport(WORD, WORD, HWND, BOOL&) {
	CExportDlg dlg;
	dlg.SetKeyPath(GetFullNodePath(m_Tree.GetSelectedItem()));
	if (dlg.DoModal() == IDOK) {
		auto filename = dlg.GetFileName();
		const auto& path = dlg.GetSelectedKey();
		if (filename.Right(4).CompareNoCase(L".reg") == 0) {
			CWaitCursor wait;
			RegExportImport reg;
			if (reg.Export(path, filename))
				AtlMessageBox(m_hWnd, L"Export successful.", IDS_APP_TITLE, MB_ICONINFORMATION);
			else
				AtlMessageBox(m_hWnd, L"Export failed.", IDS_APP_TITLE, MB_ICONERROR);
			return 0;
		}
		if (!SecurityHelper::EnablePrivilege(SE_BACKUP_NAME, true)) {
			DisplayBackupRestorePrivilegeError();
			return 0;
		}
		auto disablePrivilege = wil::scope_exit([] {
			SecurityHelper::EnablePrivilege(SE_BACKUP_NAME, false);
			});

		// RegistryKey does not close predefined keys (e.g. HKEY_CLASSES_ROOT)
		RegistryKey key;
		if (path.IsEmpty())
			key.Attach(Registry::OpenRealRegistryKey());
		else
			key = Registry::OpenKey(path, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
		if (!key)
			DisplayError(L"Failed to open key to export");
		else {
			LSTATUS error;
			CWaitCursor wait;
			::DeleteFile(dlg.GetFileName());
			if (path == "HKEY_CLASSES_ROOT")
				error = ::RegSaveKey(key, filename, nullptr);
			else
				error = ::RegSaveKeyEx(key, filename, nullptr, REG_LATEST_FORMAT);
			::SetLastError(error);
			if (error != ERROR_SUCCESS)
				DisplayError(L"Failed to export key");
			else
				AtlMessageBox(m_hWnd, L"Export successful.", IDS_APP_TITLE, MB_ICONINFORMATION);
		}
	}

	return 0;
}

LRESULT CMainFrame::OnImport(WORD, WORD, HWND, BOOL&) {
	if (m_ReadOnly)
		return 0;

	WTLHelper::SuspendHook();
	CSimpleFileDialog dlg(TRUE, L"reg", nullptr, OFN_FILEMUSTEXIST | OFN_ENABLESIZING | OFN_EXPLORER,
		L"Registry Files (*.reg)\0*.reg\0Hive Files (*.dat;*.hiv)\0*.dat;*.hiv\0All Files\0*.*\0", m_hWnd);
	auto ok = dlg.DoModal() == IDOK;
	WTLHelper::ResumeHook();
	if (!ok)
		return 0;

	//
	// hive files start with "regf", anything else is treated as a .reg file
	//
	CString fileName(dlg.m_szFileName);
	char signature[4]{};
	DWORD bytes = 0;
	wil::unique_hfile hFile(::CreateFile(fileName, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
	if (hFile)
		::ReadFile(hFile.get(), signature, sizeof(signature), &bytes, nullptr);
	hFile.reset();

	if (bytes == sizeof(signature) && memcmp(signature, "regf", sizeof(signature)) == 0)
		ImportHiveFile(fileName);
	else
		ImportRegFile(fileName);
	UpdateUI();

	return 0;
}

void CMainFrame::ImportRegFile(CString const& fileName) {
	std::vector<RegFileKey> keys;
	CString error;
	if (!RegExportImport::Parse(fileName, keys, error)) {
		AtlMessageBox(m_hWnd, (PCWSTR)(L"Failed to import file: " + error), IDS_APP_TITLE, MB_ICONERROR);
		return;
	}

	// show what would change, and import only if confirmed
	std::vector<SnapshotChange> changes;
	{
		CWaitCursor wait;
		changes = RegExportImport::Preview(keys);
	}
	if (changes.empty()) {
		AtlMessageBox(m_hWnd, (PCWSTR)(L"Importing " + fileName + L" would not change the Registry."), IDS_APP_TITLE, MB_ICONINFORMATION);
		return;
	}
	CImportPreviewDlg preview(fileName, std::move(changes));
	if (preview.DoModal(m_hWnd) != IDOK)
		return;

	auto cmd = std::make_shared<ImportRegFileCommand>(fileName, std::move(keys), [this](auto&, auto) {
		SendMessage(WM_COMMAND, ID_VIEW_REFRESH);
		return true;
		});
	CWaitCursor wait;
	auto success = m_CmdMgr.AddCommand(cmd);
	wait.Restore();

	auto& errors = cmd->GetErrors();
	if (errors.empty()) {
		AtlMessageBox(m_hWnd, L"Import successful.", IDS_APP_TITLE, MB_ICONINFORMATION);
		return;
	}

	const size_t maxErrors = 10;
	CString msg(success ? L"Some keys or values could not be imported:\n\n" : L"Failed to import file:\n\n");
	for (size_t i = 0; i < errors.size() && i < maxErrors; i++)
		msg += errors[i] + L"\n";
	if (errors.size() > maxErrors)
		msg.AppendFormat(L"(and %d more)", int(errors.size() - maxErrors));
	AtlMessageBox(m_hWnd, (PCWSTR)msg, IDS_APP_TITLE, success ? MB_ICONWARNING : MB_ICONERROR);
}

void CMainFrame::ImportHiveFile(CString const& fileName) {
	auto hItem = m_Tree.GetSelectedItem();
	if ((GetNodeData(hItem) & NodeType::Key) != NodeType::Key) {
		AtlMessageBox(m_hWnd, L"Select the key to import the hive file into.", IDS_APP_TITLE, MB_ICONINFORMATION);
		return;
	}

	auto path = GetFullNodePath(hItem);
	if (AtlMessageBox(m_hWnd, (PCWSTR)(L"All values and subkeys of\n" + path + L"\nwill be replaced with the contents of the hive file.\n\nContinue?"),
		IDS_APP_TITLE, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
		return;

	auto cmd = std::make_shared<RestoreKeyCommand>(path, fileName, [this](auto&, auto) {
		SendMessage(WM_COMMAND, ID_VIEW_REFRESH);
		return true;
		});
	CWaitCursor wait;
	if (!m_CmdMgr.AddCommand(cmd)) {
		auto error = ::GetLastError();
		wait.Restore();
		if (error == ERROR_PRIVILEGE_NOT_HELD)
			DisplayBackupRestorePrivilegeError();
		else
			DisplayError(L"Failed to import file", nullptr, error);
	}
}

LRESULT CMainFrame::OnLoadHive(WORD, WORD, HWND, BOOL&) {
	if (!SecurityHelper::EnablePrivilege(SE_BACKUP_NAME, true) || !SecurityHelper::EnablePrivilege(SE_RESTORE_NAME, true)) {
		DisplayBackupRestorePrivilegeError();
		return 0;
	}

	CLoadHiveDlg dlg;
	if (dlg.DoModal() == IDOK) {
		auto hKey = dlg.GetSelectedKey();
		auto error = ::RegLoadKey(hKey, dlg.GetName(), dlg.GetFileName());
		if (error != ERROR_SUCCESS)
			DisplayError(L"Failed to load hive", nullptr, error);
		else {
			AtlMessageBox(m_hWnd, L"Hive loaded successfully.", IDS_APP_TITLE, MB_ICONINFORMATION);
			TreeHelper th(m_Tree);
			auto hItem = th.FindChild(m_hStdReg, hKey == HKEY_LOCAL_MACHINE ? L"HKEY_LOCAL_MACHINE" : L"HKEY_USERS");
			RefreshItem(hItem);
			hItem = th.FindChild(hItem, dlg.GetName());
			ATLASSERT(hItem);
			if (hItem) {
				SetNodeData(hItem, GetNodeData(hItem) | NodeType::Hive | NodeType::Loaded);
				m_Tree.SelectItem(hItem);
				m_Tree.EnsureVisible(hItem);
			}
		}
	}
	SecurityHelper::EnablePrivilege(SE_BACKUP_NAME, false);
	SecurityHelper::EnablePrivilege(SE_RESTORE_NAME, false);

	return 0;
}

LRESULT CMainFrame::OnUnloadHive(WORD, WORD, HWND, BOOL&) {
	auto hItem = m_Tree.GetSelectedItem();
	if ((GetNodeData(hItem) & (NodeType::Hive | NodeType::Loaded)) == NodeType::None) {
		AtlMessageBox(m_hWnd, L"Selected key is not a manually-loaded hive", IDS_APP_TITLE, MB_ICONERROR);
		return 0;
	}
	if (!SecurityHelper::EnablePrivilege(SE_BACKUP_NAME, true) || !SecurityHelper::EnablePrivilege(SE_RESTORE_NAME, true)) {
		DisplayBackupRestorePrivilegeError();
		return 0;
	}
	CString name;
	m_Tree.GetItemText(hItem, name);
	m_CurrentKey.Close();
	auto error = ::RegUnLoadKey(GetKeyFromNode(m_Tree.GetParentItem(hItem)), name);
	if (error != ERROR_SUCCESS) {
		DisplayError(L"Failed to unload hive", nullptr, error);
		m_CurrentKey.Attach(Registry::OpenKey(GetFullNodePath(hItem), KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS).Detach());
	}
	else
		m_Tree.DeleteItem(hItem);
	SecurityHelper::EnablePrivilege(SE_BACKUP_NAME, false);
	SecurityHelper::EnablePrivilege(SE_RESTORE_NAME, false);

	return 0;
}

LRESULT CMainFrame::OnReplaceRegEdit(WORD, WORD, HWND, BOOL&) {
	if (!SecurityHelper::IsRunningElevated()) {
		OfferElevation(L"Replacing RegEdit requires administrator rights.");
		return 0;
	}

	auto& settings = AppSettings::Get();
	CRegKey key;
	auto error = key.Open(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options", KEY_WRITE | KEY_READ);
	if (!key) {
		DisplayError(L"Failed to open Image File Execution Options key", nullptr, error);
		return 0;
	}
	CRegKey regEditKey;
	error = regEditKey.Create(key, L"regedit.exe", nullptr, 0, KEY_WRITE);
	if (!regEditKey) {
		DisplayError(L"Failed to create RegEdit key", nullptr, error);
		return 0;
	}
	settings.ReplaceRegEdit(!settings.ReplaceRegEdit());
	if (settings.ReplaceRegEdit()) {
		WCHAR path[MAX_PATH];
		::GetModuleFileName(nullptr, path, _countof(path));
		// quoted, as the path may have spaces
		error = regEditKey.SetStringValue(L"Debugger", L"\"" + CString(path) + L"\"");
	}
	else {
		error = regEditKey.DeleteValue(L"Debugger");
	}
	if (ERROR_SUCCESS != error) {
		DisplayError(L"Failed to replace RegEdit", nullptr, error);
	}
	else {
		UISetCheck(ID_OPTIONS_REPLACEREGEDIT, settings.ReplaceRegEdit());
		UpdateRegEditBridge();
		if (settings.ReplaceRegEdit())
			ImportRegEditFavorites(true);
	}
	return 0;
}

void CMainFrame::UpdateRegEditBridge() {
	if (AppSettings::Get().ReplaceRegEdit()) {
		if (!m_RegEditBridge) {
			// a tool driving RegEdit (e.g. RegJump) selected a key: show it here
			m_RegEditBridge = std::make_unique<CRegEditBridge>([this](auto& path) { GotoKey(path); }, m_hWnd);
			if (!m_RegEditBridge->Create())
				m_RegEditBridge.reset();
		}
	}
	else if (m_RegEditBridge) {
		m_RegEditBridge->DestroyWindow();
		m_RegEditBridge.reset();
	}
}

LRESULT CMainFrame::OnTheme(WORD, WORD id, HWND, BOOL&) {
	auto theme = id == ID_THEME_LIGHT ? AppTheme::Light : id == ID_OPTIONS_DARKMODE ? AppTheme::Dark : AppTheme::System;
	auto& settings = AppSettings::Get();
	settings.DarkMode((int)theme);
	settings.Save();
	SetDarkMode(settings.IsDarkTheme());
	UpdateThemeUI();

	return 0;
}

CString CMainFrame::GetIniPath() {
	WCHAR path[MAX_PATH];
	::GetModuleFileName(nullptr, path, _countof(path));
	CString ini(path);
	return ini.Left(ini.ReverseFind(L'.')) + L".ini";
}

LRESULT CMainFrame::OnPortableMode(WORD, WORD id, HWND, BOOL&) {
	static PCWSTR const registryPath = L"Software\\ScorpioSoftware\\TotalRegistry";
	auto ini = GetIniPath();
	auto& settings = AppSettings::Get();
	bool portable = ::GetFileAttributes(ini) != INVALID_FILE_ATTRIBUTES;
	if (!portable) {
		// the folder must be writable (under Program Files it isn't, unless running elevated)
		wil::unique_hfile hFile(::CreateFile(ini, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
		if (!hFile) {
			DisplayError(L"Failed to create " + ini + L". Portable mode needs a folder you can write to");
			return 0;
		}
		hFile.reset();
		// from now on settings are saved to the file (on exit, too)
		if (!settings.SaveToFile(ini) || !m_Locations.SaveToFile(ini) || !settings.LoadFromFile(ini)) {
			DisplayError(L"Failed to write the settings to " + ini);
			::DeleteFile(ini);
			return 0;
		}
		AtlMessageBox(m_hWnd, (PCWSTR)(L"Settings are now kept in " + ini + L" instead of the Registry."),
			IDS_APP_TITLE, MB_ICONINFORMATION);
	}
	else {
		if (!settings.SaveToKey(registryPath) || !m_Locations.SaveToRegistry(registryPath)) {
			DisplayError(L"Failed to write the settings to the Registry");
			return 0;
		}
		settings.LoadFromKey(registryPath);
		if (!::DeleteFile(ini)) {
			DisplayError(L"Failed to delete " + ini + L"; while it exists, settings are read from it at startup");
			return 0;
		}
		AtlMessageBox(m_hWnd, L"Settings are now kept in the Registry (HKEY_CURRENT_USER\\Software\\ScorpioSoftware\\TotalRegistry).",
			IDS_APP_TITLE, MB_ICONINFORMATION);
	}
	UISetCheck(id, ::GetFileAttributes(ini) != INVALID_FILE_ATTRIBUTES);
	return 0;
}

void CMainFrame::UpdateThemeUI() {
	auto theme = (AppTheme)AppSettings::Get().DarkMode();
	UISetCheck(ID_THEME_LIGHT, theme == AppTheme::Light);
	UISetCheck(ID_OPTIONS_DARKMODE, theme == AppTheme::Dark);
	UISetCheck(ID_THEME_SYSTEM, theme == AppTheme::System);
}

LRESULT CMainFrame::OnSettingChange(UINT, WPARAM wp, LPARAM lp, BOOL& handled) {
	handled = FALSE;
	// the text size (Settings / Accessibility) or other system fonts changed
	if (wp == SPI_SETNONCLIENTMETRICS || wp == SPI_SETICONTITLELOGFONT
		|| (lp && ::wcscmp(reinterpret_cast<PCWSTR>(lp), L"WindowMetrics") == 0))
		UpdateFonts();
	// Windows' light/dark setting changed
	if (lp && ::wcscmp(reinterpret_cast<PCWSTR>(lp), L"ImmersiveColorSet") == 0
		&& (AppTheme)AppSettings::Get().DarkMode() == AppTheme::System) {
		bool dark = AppSettings::Get().IsDarkTheme();
		if (dark != WTLHelper::IsDarkMode())
			SetDarkMode(dark);
	}
	return 0;
}

LRESULT CMainFrame::OnSingleInstance(WORD, WORD id, HWND, BOOL&) {
	auto& settings = AppSettings::Get();
	bool single = !settings.SingleInstance();
	settings.SingleInstance(single);
	UISetCheck(id, single);
	settings.Save();

	return 0;
}

LRESULT CMainFrame::OnGotoKey(WORD, WORD, HWND, BOOL&) {
	CGotoKeyDlg dlg;
	dlg.SetKey(GetFullNodePath(m_Tree.GetSelectedItem()));
	if (dlg.DoModal() == IDOK) {
		CWaitCursor wait;
		auto hItem = GotoKey(dlg.GetKey());
		if (!hItem)
			AtlMessageBox(m_hWnd, L"Failed to locate key", IDS_APP_TITLE, MB_ICONERROR);
	}
	return 0;
}

LRESULT CMainFrame::OnGoToKeyExternal(UINT, WPARAM, LPARAM lp, BOOL&) {
	auto cds = reinterpret_cast<COPYDATASTRUCT*>(lp);
	if (cds->dwData == 0x1000) {
		::SetForegroundWindow(m_hWnd);
		SetActiveWindow();
		if (cds->lpData)
			GotoKey((PCWSTR)cds->lpData);
		return 1;
	}

	return 0;
}

LRESULT CMainFrame::OnEditKeyDown(UINT, WPARAM wp, LPARAM, BOOL& handled) {
	if (wp == VK_RETURN) {
		CString path;
		m_AddressBar.GetWindowText(path);
		GotoKey(path);
	}
	else if (wp == VK_ESCAPE) {
		m_List.SetFocus();
	}
	else {
		handled = FALSE;
	}
	return 0;
}

LRESULT CMainFrame::OnEditAddressBar(WORD, WORD, HWND, BOOL&) {
	if (!AppSettings::Get().ViewAddressBar())
		return 0;

	if (::GetFocus() != m_AddressBar) {
		m_AddressBar.SetSelAll(FALSE);
		m_AddressBar.SetFocus();
	}
	return 0;
}

LRESULT CMainFrame::OnViewAddressBar(WORD, WORD id, HWND, BOOL&) {
	auto& s = AppSettings::Get();
	auto view = !s.ViewAddressBar();
	s.ViewAddressBar(view);
	UISetCheck(id, view);
	ShowBand(AddressBarBand, view);

	return 0;
}

LRESULT CMainFrame::OnViewToolBar(WORD, WORD id, HWND, BOOL&) {
	bool show;
	AppSettings::Get().ViewToolBar(show = !AppSettings::Get().ViewToolBar());
	ShowBand(ToolBarBand, show);
	UISetCheck(id, show);

	return 0;
}

LRESULT CMainFrame::OnViewStatusBar(WORD, WORD id, HWND, BOOL&) {
	bool show;
	AppSettings::Get().ViewStatusBar(show = !AppSettings::Get().ViewStatusBar());
	UISetCheck(id, show);
	m_StatusBar.ShowWindow(show ? SW_SHOW : SW_HIDE);
	UpdateLayout();

	return 0;
}

LRESULT CMainFrame::OnConnectRemote(WORD, WORD, HWND, BOOL&) {
	CConnectRegistryDlg dlg(this);
	if (dlg.DoModal() == IDOK) {
		ConnectRemoteRegistry(dlg.GetComputerName());
	}
	return 0;
}

LRESULT CMainFrame::OnDisconnectRemote(WORD, WORD, HWND, BOOL&) {
	auto hItem = m_Tree.GetSelectedItem();
	if (GetNodeData(hItem) != NodeType::RemoteRegistry)
		return 0;

	CString name;
	m_Tree.GetItemText(hItem, name);
	if (Registry::Disconnect(name))
		m_Tree.DeleteItem(hItem);
	return 0;
}

LRESULT CMainFrame::OnOptionsFont(WORD, WORD, HWND, BOOL&) {
	LOGFONT lf;
	CFontHandle(m_List.GetFont()).GetLogFont(lf);
	WTLHelper::SuspendHook();
	CFontDialog dlg(&lf);
	if (dlg.DoModal() == IDOK) {
		dlg.GetCurrentFont(&lf);
		if (m_Font)
			m_Font.DeleteObject();
		m_Font.CreateFontIndirect(&lf);
		m_List.SetFont(m_Font);
		m_Tree.SetFont(m_Font);
		AppSettings::Get().Font(lf);
	}
	WTLHelper::ResumeHook();
	return 0;
}

LRESULT CMainFrame::OnRestoreDefaultFont(WORD, WORD, HWND, BOOL&) {
	if (m_Font)
		m_Font.DeleteObject();
	UpdateFonts();
	AppSettings::Get().Font(LOGFONT{});

	return 0;
}

LRESULT CMainFrame::OnShowKeysHandles(WORD, WORD, HWND, BOOL&) {
	if (!m_HandlesDlg)
		m_HandlesDlg.Create(nullptr);

	m_HandlesDlg.ShowWindow(SW_SHOW);
	::SetForegroundWindow(m_HandlesDlg);
	m_HandlesDlg.Refresh();

	return 0;
}

LRESULT CMainFrame::OnJumpToHiveFile(WORD, WORD, HWND, BOOL&) {
	auto const& hives = Registry::GetHiveList();
	auto path = GetCurrentKeyPath();
	path = Registry::StdRegPathToRealPath(path);
	auto it = std::find_if(hives.begin(), hives.end(), [&](auto& h) {
		return _wcsicmp(h.Key.c_str(), path) == 0;
		});
	if (it == hives.end()) {
		AtlMessageBox(m_hWnd, L"Hive not found.", IDS_APP_TITLE, MB_ICONERROR);
		return 0;
	}

	WCHAR explorer[MAX_PATH];
	::ExpandEnvironmentStrings(L"%systemroot%\\explorer.exe", explorer, _countof(explorer));

	auto win32Path = Helpers::GetWin32PathFromNTPath(it->Path.c_str());
	::ShellExecute(nullptr, L"open", explorer,
		L"/select,\"" + win32Path + L"\"", nullptr, SW_SHOWNORMAL);

	return 0;
}

LRESULT CMainFrame::OnQuickFind(WORD, WORD, HWND, BOOL&) {
	m_QuickFilter.SetFocus();
	return 0;
}

LRESULT CMainFrame::OnViewGoBack(WORD, WORD, HWND, BOOL&) {
	auto hItem = m_Navigation.GoBack();
	//auto hItem = FindItemByPath(path);
	if (hItem) {
		m_Tree.SelectItem(hItem);
		m_Tree.EnsureVisible(hItem);
		UpdateUI();
	}
	return 0;
}

LRESULT CMainFrame::OnViewGoForward(WORD, WORD, HWND, BOOL&) {
	auto hItem = m_Navigation.GoForward();
	//auto hItem = FindItemByPath(path);
	if (hItem) {
		m_Tree.SelectItem(hItem);
		m_Tree.EnsureVisible(hItem);
		UpdateUI();
	}
	return 0;
}

LRESULT CMainFrame::OnViewGoUp(WORD, WORD, HWND, BOOL&) {
	auto hItem = m_Tree.GetParentItem(m_Tree.GetSelectedItem());
	if (hItem) {
		m_NewLocation = true;
		m_Tree.SelectItem(hItem);
		m_Tree.EnsureVisible(hItem);
	}
	return 0;
}

LRESULT CMainFrame::OnAddBookmark(WORD, WORD, HWND, BOOL&) {
	auto item = AddBookmark(m_Tree.GetSelectedItem());
	m_NewLocation = true;
	item.EnsureVisible();
	item.Select();

	return 0;
}

LRESULT CMainFrame::OnDeleteBookmark(WORD, WORD, HWND, BOOL&) {
	auto hItem = m_Tree.GetSelectedItem();
	ATLASSERT((GetNodeData(hItem) & NodeType::Bookmark) == NodeType::Bookmark);
	m_Tree.DeleteItem(hItem);

	return 0;
}

LRESULT CMainFrame::OnImportRegEditFavorites(WORD, WORD, HWND, BOOL&) {
	ImportRegEditFavorites(false);
	return 0;
}

int CMainFrame::ImportRegEditFavorites(bool quiet) {
	CRegKey key;
	int added = 0;
	if (ERROR_SUCCESS == key.Open(HKEY_CURRENT_USER, CString(CommandLine::RegEditKey) + L"\\Favorites", KEY_QUERY_VALUE))
		added = m_Locations.ImportRegEditFavorites(key);
	if (added > 0) {
		m_Locations.Save();
		InitLocations();
		AtlMessageBox(m_hWnd, (PCWSTR)std::format(L"Added {} RegEdit favorite(s) to Locations / {}.", added, LocationManager::RegEditFavoritesGroup).c_str(),
			IDS_APP_TITLE, MB_ICONINFORMATION);
	}
	else if (!quiet) {
		AtlMessageBox(m_hWnd, key ? L"All RegEdit favorites are already in Locations." : L"RegEdit has no favorites.",
			IDS_APP_TITLE, MB_ICONINFORMATION);
	}
	return added;
}

LRESULT CMainFrame::OnManageLocations(WORD, WORD, HWND, BOOL&) {
	CManageLocationsDlg dlg(this, m_Locations);
	if (IDOK == dlg.DoModal()) {
		InitLocations();
	}
	return 0;
}

LRESULT CMainFrame::OnViewSelectAll(WORD, WORD, HWND, BOOL&) {
	m_List.SelectAllItems(true);
	if (!m_Items.empty() && m_Items[0].Name == L"..")
		m_List.SetItemState(0, 0, LVIS_SELECTED);

	return 0;
}

LRESULT CMainFrame::OnListEndEdit(int /*idCtrl*/, LPNMHDR pnmh, BOOL& /*bHandled*/) {
	auto lv = (NMLVDISPINFO*)pnmh;
	auto op = std::exchange(m_CurrentOperation, Operation::None);
	if (lv->item.pszText == nullptr) {
		// cancelled
		if (op == Operation::CreateValue)
			RemoveNewValueRow();
		return FALSE;
	}

	std::shared_ptr<AppCommand> cmd;
	auto hItem = m_Tree.GetSelectedItem();
	auto index = lv->item.iItem;
	auto& item = m_Items[index];
	auto path = GetFullNodePath(hItem);
	switch (op) {
		case Operation::RenameKey:
			cmd = std::make_shared<RenameKeyCommand>(path, item.Name, lv->item.pszText);
			break;

		case Operation::RenameValue:
			cmd = std::make_shared<RenameValueCommand>(GetFullNodePath(hItem), item.Name, lv->item.pszText);
			break;

		case Operation::CreateValue:
		{
			CString text(lv->item.pszText);
			if (text.IsEmpty()) {
				// default value
			}
			auto cb = [this](auto cmd, auto) {
				if (m_CurrentOperation == Operation::None && cmd.GetPath() == GetFullNodePath(m_Tree.GetSelectedItem())) {
					UpdateList(true);
				}
				return true;
			};
			cmd = std::make_shared<CreateValueCommand>(path, text, item.Type, cb);
			break;
		}

		case Operation::CreateKey:
			cmd = std::make_shared<CreateKeyCommand>(path, lv->item.pszText);
			break;
	}
	LRESULT rv = FALSE;
	ATLASSERT(cmd);
	if (cmd) {
		if (!m_CmdMgr.AddCommand(cmd)) {
			DisplayError(L"Failed to " + cmd->GetCommandName());
			if (op == Operation::CreateValue)
				RemoveNewValueRow();
		}
		else {
			switch (op) {
				case Operation::CreateValue:
					item.Size = std::static_pointer_cast<CreateValueCommand>(cmd)->GetSize();
					break;

				case Operation::RenameKey:
				case Operation::RenameValue:
					item.Name = lv->item.pszText;
					break;
			}

			m_List.RedrawItems(index, index);
			m_List.SetSelectionMark(index);
			m_List.EnsureVisible(index, FALSE);
			rv = TRUE;
		}
	}
	UpdateUI();
	return rv;
}

void CMainFrame::ConnectRemoteRegistry(CString hostname) {
	hostname = hostname.MakeUpper();

	if (TreeHelper(m_Tree).FindChild(m_Tree.GetRootItem(), hostname)) {
		AtlMessageBox(m_hWnd, (PCWSTR)(L"Already connected to computer '" + hostname + L"'. Disconnect first if you'd like to reconnect."),
			IDS_APP_TITLE, MB_ICONWARNING);
		return;
	}
	CWaitCursor wait;
	if (!Registry::ConnectRegistry(hostname)) {
		DisplayError(L"Failed to connect to remote computer");
		return;
	}

	auto hComputer = InsertTreeItem(hostname, 14, NodeType::RemoteRegistry, TVI_ROOT, TVI_LAST);
	auto Item = InsertKeyItem(hComputer, L"HKEY_LOCAL_MACHINE", NodeType::Predefined | NodeType::Key);
	Item = InsertKeyItem(hComputer, L"HKEY_USERS", NodeType::Predefined | NodeType::Key);
	m_Tree.Expand(hComputer, TVE_EXPAND);
	m_Tree.SelectItem(hComputer);
	m_Tree.EnsureVisible(hComputer);
}

void CMainFrame::InitMenu(HMENU hMenu) {
	MenuItemData cmds[] = {
		{ ID_FILE_RUNASADMIN, 0, IconHelper::GetShieldIcon() },
		{ ID_EDIT_COPY, IDI_COPY },
		{ ID_VIEW_REFRESH, IDI_REFRESH },
		{ ID_EDIT_COPY2, IDI_COPY },
		{ ID_TREE_REFRESH, IDI_REFRESH },
		{ ID_EDIT_CUT, IDI_CUT },
		{ ID_EDIT_PASTE, IDI_PASTE },
		{ ID_EDIT_UNDO, IDI_UNDO },
		{ ID_EDIT_REDO, IDI_REDO },
		{ ID_EDIT_DELETE, IDI_DELETE },
		{ ID_EDIT_FIND, IDI_FIND },
		{ ID_SEARCH_QUICKFIND, IDI_QUICKFIND },
		{ ID_SEARCH_FINDALL, IDI_FINDALL },
		{ ID_SEARCH_FINDNEXT, IDI_FIND_NEXT },
		{ ID_EDIT_READONLY, IDI_LOCK },
		{ ID_EDIT_RENAME, IDI_RENAME },
		{ ID_NEW_KEY, IDI_FOLDER_NEW },
		{ ID_VIEW_SHOWKEYSINLIST, IDI_FOLDER_VIEW },
		{ ID_KEY_PERMISSIONS, IDI_PERM },
		{ ID_KEY_PERMISSIONS2, IDI_PERM },
		{ ID_FILE_EXPORT, IDI_EXPORT },
		{ ID_FILE_IMPORT, IDI_IMPORT },
		{ ID_KEY_PROPERTIES, IDI_PROPERTIES },
		{ ID_FILE_LOADHIVE, IDI_FOLDER_LOAD },
		{ ID_KEY_GOTO, IDI_GOTO },
		{ ID_FILE_CONNECTREMOTEREGISTRY, IDI_REGREMOTE },
		{ ID_NEW_DWORDVALUE, IDI_NUM4 },
		{ ID_NEW_BINARYVALUE, IDI_BINARY },
		{ ID_NEW_QWORDVALUE, IDI_NUM8 },
		{ ID_NEW_STRINGVALUE, IDI_TEXT },
		{ ID_HANDLES_CLOSEHANDLES, IDI_DELETE },
		{ ID_VIEW_BACK, IDI_BACK },
		{ ID_VIEW_FORWARD, IDI_FORWARD },
		{ ID_VIEW_UP, IDI_FOLDER_UP },
		{ ID_KEY_ADDBOOKMARK, IDI_BOOKMARK_ADD },
		{ ID_DELETE_BOOKMARK, IDI_BOOKMARK_DELETE },
	};
	WTLHelper::InitMenu(hMenu, cmds, _countof(cmds), DpiHelper::SmallIconSize(m_hWnd));
}

BOOL CMainFrame::ShowContextMenu(HMENU hMenu, DWORD flags, int x, int y, HWND hWnd) {
	InitMenu(hMenu);
	return ::TrackPopupMenu(hMenu, flags, x, y, 0, hWnd ? hWnd : m_hWnd, nullptr);
}

namespace {
	const ToolBarButtonInfo MainToolBarButtons[] = {
		{ ID_VIEW_BACK, IDI_BACK },
		{ ID_VIEW_FORWARD, IDI_FORWARD },
		{ ID_VIEW_UP, IDI_FOLDER_UP },
		{ 0 },
		{ ID_EDIT_READONLY, IDI_LOCK },
		{ ID_VIEW_REFRESH, IDI_REFRESH },
		{ ID_VIEW_SHOWKEYSINLIST, IDI_FOLDER_VIEW },
		{ ID_KEY_PROPERTIES, IDI_PROPERTIES },
		{ 0 },
		{ ID_EDIT_UNDO, IDI_UNDO },
		{ ID_EDIT_COPY, IDI_COPY },
		{ ID_EDIT_PASTE, IDI_PASTE },
		{ 0 },
		{ ID_EDIT_DELETE, IDI_DELETE },
		{ 0 },
		{ ID_EDIT_FIND, IDI_FIND },
		{ ID_SEARCH_FINDNEXT, IDI_FIND_NEXT },
		{ ID_SEARCH_FINDALL, IDI_FINDALL },
		{ 0 },
		{ ID_KEY_GOTO, IDI_GOTO },
	};
	// at 96 DPI
	constexpr int ToolBarImageSize = 24;
}

void CMainFrame::InitToolBar(CToolBarCtrl& tb) {
	// one image for each button with one, in order, in the size for the tool bar's DPI
	ToolbarHelper::UpdateToolBarImages(tb, MainToolBarButtons, _countof(MainToolBarButtons), ToolBarImageSize);
	int image = 0;
	for (auto& b : MainToolBarButtons) {
		if (b.id == 0)
			tb.AddSeparator(0);
		else
			tb.AddButton(b.id, b.style, TBSTATE_ENABLED, image++, b.text, 0);
	}
}

void CMainFrame::UpdateImages() {
	static const UINT icons[] = {
		IDR_MAINFRAME, IDI_COMPUTER, IDI_FOLDER, IDI_FOLDER_CLOSED, IDI_FOLDER_LINK,
		IDI_FOLDER_ACCESSDENIED, IDI_HIVE, IDI_HIVE_ACCESSDENIED, IDI_FOLDER_UP, IDI_BINARY,
		IDI_TEXT, IDI_REAL_REG, IDI_NUM4, IDI_NUM8, IDI_REGREMOTE,
		IDI_BOOKMARKS,
	};
	int size = DpiHelper::SmallIconSize(m_hWnd);
	CImageList images;
	images.Create(size, size, ILC_COLOR32 | ILC_MASK, _countof(icons), 4);
	for (auto icon : icons) {
		CIcon hIcon(IconHelper::Load((int)icon, size));
		images.AddIcon(hIcon);
	}
	// neither control owns them (the list shares them)
	m_Tree.SetImageList(images, TVSIL_NORMAL);
	m_List.SetImageList(images, LVSIL_SMALL);
	if (m_Images)
		m_Images.Destroy();
	m_Images.Attach(images.Detach());
}

void CMainFrame::UpdateFonts() {
	// Windows' font at the window's DPI, which also follows Settings / Accessibility / Text size
	CFont font(DpiHelper::CreateControlFont(DpiHelper::GetDpi(m_hWnd)));
	m_Tree.SetFont(m_Font ? m_Font : font);
	m_List.SetFont(m_Font ? m_Font : font);
	if (m_AddressBar)
		m_AddressBar.SetFont(font);
	// the bands' labels (Path, Quick Filter)
	CReBarCtrl(m_hWndToolBar).SetFont(font);
	if (m_UIFont)
		m_UIFont.DeleteObject();
	m_UIFont.Attach(font.Detach());
	m_List.RedrawWindow(nullptr, nullptr, RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_INTERNALPAINT | RDW_INVALIDATE);
	UpdateBars();
}

void CMainFrame::UpdateBars() {
	auto dpi = DpiHelper::GetDpi(m_hWnd);
	int panes[] = { DpiHelper::Scale(24, dpi), -1 };
	m_StatusBar.SetParts(_countof(panes), panes);

	// the bands' heights: the address bar fits its font, the others their windows
	CReBarCtrl rb(m_hWndToolBar);
	if (!rb)
		return;
	int editHeight = 0;
	if (m_AddressBar) {
		CClientDC dc(m_AddressBar);
		auto old = dc.SelectFont(m_UIFont);
		TEXTMETRIC tm;
		dc.GetTextMetrics(&tm);
		dc.SelectFont(old);
		editHeight = tm.tmHeight + 2 * DpiHelper::GetSystemMetrics(SM_CYEDGE, dpi) + DpiHelper::Scale(4, dpi);
	}
	for (UINT i = 0; i < rb.GetBandCount(); i++) {
		REBARBANDINFO rbi{ sizeof(rbi), RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE };
		rb.GetBandInfo(i, &rbi);
		CRect rc;
		if (rbi.hwndChild == m_hToolBar) {
			CToolBarCtrl tb(m_hToolBar);
			tb.AutoSize();
			tb.GetItemRect(tb.GetButtonCount() - 1, &rc);
			rbi.cyMinChild = rc.bottom;
			rbi.cx = rc.right + DpiHelper::Scale(10, dpi);
		}
		else if (rbi.hwndChild == m_AddressBar.m_hWnd && editHeight) {
			rbi.cyMinChild = editHeight;
			m_AddressBar.SetWindowPos(nullptr, 0, 0, rbi.cxMinChild ? rbi.cxMinChild : 100, editHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
			rbi.fMask &= ~RBBIM_SIZE;
		}
		else {
			::GetWindowRect(rbi.hwndChild, &rc);
			rbi.cyMinChild = rc.Height();
			rbi.fMask &= ~RBBIM_SIZE;
		}
		rbi.fMask &= ~RBBIM_CHILD;
		rb.SetBandInfo(i, &rbi);
	}
	UpdateLayout();
}

LRESULT CMainFrame::OnDpiChanged(UINT, WPARAM wp, LPARAM lp, BOOL&) {
	UINT dpi = LOWORD(wp);
	// a font chosen in Options / Font keeps its size in points
	if (m_Font && dpi != m_Dpi) {
		CFont scaled(DpiHelper::ScaleFont(m_Font, dpi, m_Dpi));
		if (scaled) {
			m_Font.DeleteObject();
			m_Font.Attach(scaled.Detach());
		}
	}
	m_Dpi = dpi;

	auto rc = reinterpret_cast<RECT const*>(lp);
	SetWindowPos(nullptr, rc, SWP_NOZORDER | SWP_NOACTIVATE);

	UpdateImages();
	ToolbarHelper::UpdateToolBarImages(m_hToolBar, MainToolBarButtons, _countof(MainToolBarButtons), ToolBarImageSize);
	UpdateFonts();
	InitMenu(GetMenu());
	DrawMenuBar();
	return 0;
}

CTreeItem CMainFrame::InsertTreeItem(PCWSTR text, int image, NodeType type, HTREEITEM hParent, HTREEITEM hAfter) {
	return InsertTreeItem(text, image, image, type, hParent, hAfter);
}
CTreeItem CMainFrame::InsertTreeItem(PCWSTR text, int image, int selectedImage, NodeType type, HTREEITEM hParent, HTREEITEM hAfter) {
	auto item = m_Tree.InsertItem(text, image, selectedImage, hParent, hAfter);
	item.SetData(static_cast<DWORD_PTR>(type));
	return item;
}

HTREEITEM CMainFrame::BuildTree(HTREEITEM hRoot, HKEY hKey, PCWSTR name) {
	if (name) {
		hRoot = m_Tree.InsertItem(name, 3, 2, hRoot, TVI_SORT);
		auto path = GetFullNodePath(hRoot);
		if (Registry::IsHiveKey(path)) {
			m_Tree.SetItemImage(hRoot, 6, 6);
			SetNodeData(hRoot, GetNodeData(hRoot) | NodeType::Hive);
		}
		auto subkeys = Registry::GetSubKeyCount(hKey);
		if (subkeys) {
			m_Tree.InsertItem(L"\\\\", hRoot, TVI_LAST);
		}
	}
	else {
		CRegKey key(hKey);
		Registry::EnumSubKeys(key, [&](auto name, const auto& ft) {
			TreeHelper th(m_Tree);
			//auto hItem = th.FindChild(hRoot, name);

			//if(!hItem)
			auto hItem = m_Tree.InsertItem(name, 3, 2, hRoot, TVI_SORT);

			SetNodeData(hItem, NodeType::Key);
			CRegKey subKey;
			auto error = subKey.Open(hKey, name, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
			if (error == ERROR_SUCCESS) {
				DWORD subkeys = Registry::GetSubKeyCount(subKey);
				if (subkeys) {
					//auto hItem2 = th.FindChild(hItem, L"\\\\");

					//if (!hItem2)
					m_Tree.InsertItem(L"\\\\", hItem, TVI_SORT);
				}
				subKey.Close();
				CString linkPath;
				if (Registry::IsKeyLink(key, name, linkPath)) {
					m_Tree.SetItemImage(hItem, 4, 4);
				}
			}
			else if (error == ERROR_ACCESS_DENIED) {
				SetNodeData(hItem, GetNodeData(hItem) | NodeType::AccessDenied);
				m_Tree.SetItemImage(hItem, 5, 5);
			}
			auto path = GetFullNodePath(hItem);
			if (Registry::IsHiveKey(path)) {
				int image = error == ERROR_ACCESS_DENIED ? 7 : 6;
				m_Tree.SetItemImage(hItem, image, image);
				SetNodeData(hItem, GetNodeData(hItem) | NodeType::Hive);
			}
			return true;
			});
		key.Detach();
	}

	return hRoot;
}

void CMainFrame::InitTree() {
	WCHAR name[32];
	DWORD len = _countof(name);
	::GetComputerName(name, &len);
	m_hLocalRoot = InsertTreeItem(name + CString(L" (Local)"), 1, NodeType::Machine, TVI_ROOT, TVI_LAST);
	m_hBookmarks = InsertTreeItem(L"Bookmarks", 15, NodeType::Bookmarks, m_hLocalRoot, TVI_LAST);
	for (auto& bm : AppSettings::Get().Bookmarks()) {
		InsertKeyItem(m_hBookmarks, bm.c_str(), NodeType::Key | NodeType::Bookmark);
	}
	m_hStdReg = InsertTreeItem(L"Standard Registry", 0, NodeType::StandardRoot, m_hLocalRoot, TVI_LAST);
	m_hRealReg = InsertTreeItem(L"REGISTRY", 11, NodeType::RegistryRoot | NodeType::Predefined | NodeType::Key, m_hLocalRoot, TVI_LAST);
	m_hLocalRoot.Expand(TVE_EXPAND);
	m_Tree.SelectItem(m_hStdReg);
}

CString CMainFrame::GetFullNodePath(HTREEITEM hItem) const {
	auto type = GetNodeData(hItem);
	if ((type & NodeType::Bookmark) == NodeType::Bookmark) {
		CString text;
		m_Tree.GetItemText(hItem, text);
		return text;
	}

	CString path;
	auto hPrev = hItem;
	CString text;
	while (hItem && ((GetNodeData(hItem) & (NodeType::Predefined | NodeType::Key)) != NodeType::None)) {
		ATLVERIFY(m_Tree.GetItemText(hItem, text));
		path = text + L"\\" + path;
		hPrev = hItem;
		hItem = m_Tree.GetParentItem(hItem);
	}
	path.TrimRight(L"\\");
	if (path.Left(8) == L"REGISTRY")
		path = L"\\" + path;
	if ((GetNodeData(hItem) & NodeType::RemoteRegistry) == NodeType::RemoteRegistry) {
		CString name;
		m_Tree.GetItemText(hItem, name);
		path = L"\\\\" + name + (path.IsEmpty() ? L"" : L"\\") + path;
	}
	return path;
}

CString CMainFrame::GetFullParentNodePath(HTREEITEM hItem) const {
	auto path = GetFullNodePath(hItem);
	auto index = path.ReverseFind(L'\\');
	if (index < 0)
		return L"";

	return path.Left(index);
}

NodeType CMainFrame::GetNodeData(HTREEITEM hItem) const {
	return static_cast<NodeType>(m_Tree.GetItemData(hItem));
}

void CMainFrame::SetNodeData(HTREEITEM hItem, NodeType type) {
	m_Tree.SetItemData(hItem, static_cast<DWORD_PTR>(type));
}

void CMainFrame::ExpandItem(HTREEITEM hItem) {
	auto path = GetFullNodePath(hItem);
	auto key = Registry::OpenKey(path, KEY_ENUMERATE_SUB_KEYS);

	if (key) {
		m_Tree.SetRedraw(FALSE);
		BuildTree(hItem, key.Get());
		m_Tree.SetRedraw(TRUE);
	}
}

void CMainFrame::RefreshFull(HTREEITEM hItem) {
	for (hItem = m_Tree.GetChildItem(hItem); hItem; hItem = m_Tree.GetNextSiblingItem(hItem))
		SyncTreeItem(hItem);
}

//
// brings an item's children in line with the key's subkeys, without collapsing it
//
void CMainFrame::SyncTreeItem(HTREEITEM hItem) {
	TreeHelper th(m_Tree);
	auto setChildren = [&](int children) {
		TVITEM tvi;
		tvi.hItem = hItem;
		tvi.mask = TVIF_CHILDREN;
		tvi.cChildren = children;
		m_Tree.SetItem(&tvi);
	};

	auto state = m_Tree.GetItemState(hItem, TVIS_EXPANDED | TVIS_EXPANDEDONCE);
	if (state) {
		if (state == TVIS_EXPANDEDONCE) {
			CString text;
			if (m_Tree.GetChildItem(hItem) && m_Tree.GetItemText(m_Tree.GetChildItem(hItem), text) && text != L"\\\\") {
				// not expanded now, delete all items and insert a dummy item
				th.DeleteChildren(hItem);
				m_Tree.InsertItem(L"\\\\", hItem, TVI_LAST);
			}
		}
		else {
			// really expanded
			auto key = Registry::OpenKey(GetFullNodePath(hItem), KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
			if (key) {
				auto keys = th.GetChildItems(hItem);
				Registry::EnumSubKeys(key.Get(), [&](auto name, const auto&) {
					if (!th.FindChild(hItem, name)) {
						// new sub key
						InsertKeyItem(hItem, name);
					}
					else {
						keys.erase(name);
					}
					return true;
					});
				for (auto& [name, h] : keys)
					m_Tree.DeleteItem(h);

				if (m_Tree.GetChildItem(hItem) == nullptr)
					setChildren(0);		// remove children indicator
				else
					m_Tree.SortChildren(hItem);
			}
		}
	}
	else if ((GetNodeData(hItem) & NodeType::AccessDenied) == NodeType::None) {
		// never expanded: only a dummy child marks that subkeys exist
		auto key = Registry::OpenKey(GetFullNodePath(hItem), KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
		if (!key)
			return;
		auto hasSubKeys = Registry::GetSubKeyCount(key.Get()) > 0;
		auto hChild = m_Tree.GetChildItem(hItem);
		if (hasSubKeys && hChild == nullptr) {
			m_Tree.InsertItem(L"\\\\", hItem, TVI_LAST);
			setChildren(1);
		}
		else if (!hasSubKeys && hChild) {
			th.DeleteChildren(hItem);
			setChildren(0);
		}
	}
}

HKEY CMainFrame::GetKeyFromNode(HTREEITEM hItem) const {
	while (hItem && (GetNodeData(hItem) & NodeType::Predefined) != NodeType::Predefined)
		hItem = m_Tree.GetParentItem(hItem);

	CString text;
	m_Tree.GetItemText(hItem, text);
	if (text == L"REGISTRY")
		return Registry::OpenRealRegistryKey();
	for (auto& k : Registry::Keys)
		if (wcscmp(k.text, text) == 0)
			return k.hKey;
	return nullptr;
}

CTreeItem CMainFrame::InsertKeyItem(HTREEITEM hParent, PCWSTR name, NodeType type) {
	bool accessDenied = (type & NodeType::AccessDenied) == NodeType::AccessDenied;
	auto item = InsertTreeItem(name, accessDenied ? 5 : 3, accessDenied ? 5 : 2, type, hParent, TVI_SORT);
	if ((type & NodeType::Key) == NodeType::Key) {
		auto key = Registry::OpenKey(GetFullNodePath(item), KEY_QUERY_VALUE);
		if (key) {
			if (Registry::GetSubKeyCount(key.Get()) > 0)
				m_Tree.InsertItem(L"\\\\", item, TVI_LAST);
		}
	}
	return item;
}

HTREEITEM CMainFrame::FindItemByPath(PCWSTR path) const {
	CTreeItem item;
	if (path[0] == L'\\') {
		// real registry
		item = m_hRealReg;
	}
	else {
		// standard registry
		item = m_hStdReg;
	}
	CString spath(path);
	int start = 0;
	while (true) {
		auto token = spath.Tokenize(L"\\", start);
		if (token.IsEmpty())
			break;
		TreeHelper th(m_Tree);
		item = th.FindChild(item, token);
	}
	return item;
}

void CMainFrame::InvokeTreeContextMenu(const CPoint& pt) {
	CPoint pt2(pt);
	m_Tree.ClientToScreen(&pt2);
	CMenu menu;
	menu.LoadMenu(IDR_CONTEXT);
	UpdateUI();
	ShowContextMenu(menu.GetSubMenu(0), 0, pt2.x, pt2.y);
}

CString CMainFrame::GetKeyDetails(const RegistryItem& item) const {
	if (item.Type == REG_KEY_UP)
		return L"";

	RegistryKey key;
	if (!m_CurrentKey)
		key = Registry::OpenKey(m_CurrentPath + (m_CurrentPath.IsEmpty() ? L"" : L"\\") + item.Name, KEY_QUERY_VALUE);
	else
		key.Open(m_CurrentKey.Get(), item.Name, KEY_QUERY_VALUE);
	CString text;
	if (key) {
		DWORD values = 0;
		auto subkeys = Registry::GetSubKeyCount(key, &values);
		text.Format(L"Subkeys: %u, Values: %u", subkeys, values);
	}
	return text;
}

CString CMainFrame::GetValueDetails(const RegistryItem& item) const {
	ATLASSERT(!item.Key);
	if (!item.HasDetails) {
		item.Details = ComputeValueDetails(item);
		item.HasDetails = true;
	}
	return item.Details;
}

CString CMainFrame::ComputeValueDetails(const RegistryItem& item) const {
	CString text;
	switch (item.Type) {
		case REG_EXPAND_SZ:
			if (item.Value.IsEmpty())
				item.Value = Registry::GetDataAsString(m_CurrentKey, item, AppSettings::Get().DecimalNumbers());
			if (item.Value.Find(L"%") >= 0)
				text = Registry::ExpandStrings(item.Value);
			return text;

		case REG_SZ:
			if (item.Value.IsEmpty())
				item.Value = Registry::GetDataAsString(m_CurrentKey, item, AppSettings::Get().DecimalNumbers());
			if (item.Value[0] == L'@') {
				static const CString paths[] = {
					L"",
					Helpers::GetSystemDirectory(),
					Helpers::GetSystemDirectory() + CString(L"\\Drivers"),
					Helpers::GetWindowsDirectory(),
				};
				WCHAR buffer[512];
				for (auto& path : paths) {
					auto error = ::RegLoadMUIString(m_CurrentKey.Get(), item.Name, buffer, sizeof(buffer),
						nullptr, REG_MUI_STRING_TRUNCATE, path.IsEmpty() ? nullptr : (PCWSTR)path);
					if (error == ERROR_FILE_NOT_FOUND)
						continue;
					if (error == ERROR_SUCCESS)
						text = buffer;
					break;
				}
			}
			return text;

		case REG_LINK:
			return text;
	}

	// everything else is decoded from the data; large values are not worth guessing about
	if (!m_CurrentKey)
		return text;
	ULONG size = 0;
	if (ERROR_SUCCESS != m_CurrentKey.QueryValue(item.Name, nullptr, nullptr, &size) || size > (1 << 16))
		return text;
	std::vector<BYTE> data(size);
	if (ERROR_SUCCESS != m_CurrentKey.QueryValue(item.Name, nullptr, data.data(), &size))
		return text;
	return ValueDecoder::Decode(item.Name, item.Type, data.data(), size);
}

bool CMainFrame::RefreshItem(HTREEITEM hItem) {
	auto expanded = m_Tree.GetItemState(hItem, TVIS_EXPANDED | TVIS_EXPANDEDONCE);
	if (expanded == 0)
		return false;

	m_Tree.SetRedraw(FALSE);
	m_Tree.Expand(hItem, TVE_COLLAPSE | TVE_COLLAPSERESET);
	TreeHelper th(m_Tree);
	th.DeleteChildren(hItem);
	m_Tree.InsertItem(L"\\\\", hItem, TVI_LAST);
	if (expanded & TVIS_EXPANDED)
		m_Tree.Expand(hItem, TVE_EXPAND);
	m_Tree.SetRedraw();
	UpdateList();
	return true;
}

bool CMainFrame::DeleteItems(std::vector<RegistryItemRef> const& items, HWND hWnd) {
	if (m_ReadOnly) {
		AtlMessageBox(hWnd, L"Read Only mode is on. Turn off Edit / Read Only to delete.", IDS_APP_TITLE, MB_ICONWARNING);
		return false;
	}
	if (items.empty())
		return false;

	// the keys whose contents change; the deleted items may be anywhere, so the tree isn't expanded to show them
	std::vector<CString> keys;
	for (auto& item : items)
		keys.push_back(item.Path);
	auto cb = [this, keys](auto&, bool) {
		TreeHelper th(m_Tree);
		for (auto& path : keys)
			SyncTreeItem(th.FindLoadedItem(path[0] == L'\\' ? m_hRealReg : m_hStdReg, path));
		UpdateList();
		return true;
	};

	auto list = std::make_shared<AppCommandList>(L"Delete", cb);
	for (auto& item : items) {
		if (item.Key)
			list->AddCommand(std::make_shared<DeleteKeyCommand>(item.Path, item.Name));
		else
			list->AddCommand(std::make_shared<DeleteValueCommand>(item.Path, item.Name));
	}
	if (list->GetCount() == 1)
		list->SetCommandName(list->GetCommand(0)->GetCommandName());
	auto ok = m_CmdMgr.AddCommand(list);
	if (!ok)
		DisplayError(L"Delete failed", hWnd);
	UpdateUI();
	return ok;
}

void CMainFrame::DisplayError(PCWSTR msg, HWND hWnd, DWORD error) const {
	CString text(msg);
	if (error != ERROR_SUCCESS)
		text.AppendFormat(L" (%s)", (PCWSTR)Helpers::GetErrorText(error));
	// running elevated may help (but not with a remote computer's Registry)
	if ((error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD) && !SecurityHelper::IsRunningElevated()
		&& m_CurrentPath.Left(2) != L"\\\\") {
		const_cast<CMainFrame*>(this)->OfferElevation(text, hWnd);
		return;
	}
	AtlMessageBox(hWnd ? hWnd : m_hWnd, (PCWSTR)text, IDS_APP_TITLE, MB_ICONERROR);
}

void CMainFrame::QuickFilter(PCWSTR text) {
	CString stext(text);
	m_QuickFilterText = stext;
	UpdateFilter();
	m_List.SetItemCountEx((int)m_Items.size(), LVSICF_NOINVALIDATEALL);
}

int CMainFrame::GetKeyImage(const RegistryItem& item) const {
	int image = 3;
	if (!m_CurrentKey)
		return image;

	CString linkPath;
	if (Registry::IsKeyLink(m_CurrentKey.Get(), item.Name, linkPath))
		return 4;

	RegistryKey key;
	auto error = key.Open(m_CurrentKey.Get(), item.Name, READ_CONTROL);
	if (Registry::IsHiveKey(GetFullNodePath(m_Tree.GetSelectedItem()) + L"\\" + item.Name))
		image = error == ERROR_ACCESS_DENIED ? 7 : 6;
	else if (error == ERROR_ACCESS_DENIED)
		image = 5;

	return image;
}

INT_PTR CMainFrame::ShowValueProperties(RegistryItem& item, int index) {
	auto cb = [this](auto& cmd, bool) {
		if (GetFullNodePath(m_Tree.GetSelectedItem()) == cmd.GetPath()) {
			int index = m_List.FindItem(cmd.GetName(), false);
			ATLASSERT(index >= 0);
			if (index >= 0) {
				m_Items[index].ResetData();
				m_Items[index].Size = -1;
				m_List.RedrawItems(index, index);
				m_List.SetItemState(index, LVIS_SELECTED, LVIS_SELECTED);
			}
		}
		UpdateUI();
		return true;
	};
	bool success = false;
	bool result = false;
	switch (item.Type) {
		case REG_LINK:
			AtlMessageBox(m_hWnd, L"No special properties available for a symbolic link", IDS_APP_TITLE, MB_ICONINFORMATION);
			return 0;

		case REG_SZ:
		case REG_EXPAND_SZ:
		{
			CStringValueDlg dlg(m_CurrentKey, item.Name, m_ReadOnly);
			result = dlg.DoModal() == IDOK && dlg.IsModified();
			if (result) {
				auto hItem = m_Tree.GetSelectedItem();
				auto cmd = std::make_shared<ChangeValueCommand>(
					GetFullNodePath(hItem), item.Name, dlg.GetType(), (PVOID)(PCWSTR)dlg.GetValue(), (1 + dlg.GetValue().GetLength()) * (LONG)sizeof(WCHAR));
				success = m_CmdMgr.AddCommand(cmd);
				if (success) {
					cmd->SetCallback(cb);
					item.ResetData();
					item.Size = -1;
					m_List.RedrawItems(index, index);
				}
			}
			break;
		}

		case REG_MULTI_SZ:
		{
			CMultiStringValueDlg dlg(m_CurrentKey, item.Name, m_ReadOnly);
			result = dlg.DoModal() == IDOK && dlg.IsModified();
			if (result) {
				auto hItem = m_Tree.GetSelectedItem();
				auto value = dlg.GetValue();
				value.TrimRight(L"\r\n");
				value.Replace(L"\r\n", L"\n");
				auto len = value.GetLength();
				for (int i = 0; i < len; i++)
					if (value[i] == L'\n')
						value.SetAt(i, 0);

				auto cmd = std::make_shared<ChangeValueCommand>(
					GetFullNodePath(hItem), item.Name, REG_MULTI_SZ, (PVOID)(PCWSTR)value, (1 + len) * (LONG)sizeof(WCHAR));
				success = m_CmdMgr.AddCommand(cmd);
				if (success)
					cmd->SetCallback(cb);
			}
			break;
		}
		case REG_DWORD:
		case REG_QWORD:
		{
			CNumberValueDlg dlg(m_CurrentKey, item.Name, item.Type, m_ReadOnly);
			result = dlg.DoModal() == IDOK && dlg.IsModified();
			if (result) {
				auto hItem = m_Tree.GetSelectedItem();
				auto value = dlg.GetValue();
				auto cmd = std::make_shared<ChangeValueCommand>(
					GetFullNodePath(hItem), item.Name, item.Type, &value, dlg.GetType() == REG_DWORD ? 4 : 8);
				success = m_CmdMgr.AddCommand(cmd);
				if (success)
					cmd->SetCallback(cb);
			}
			break;
		}
		case REG_BINARY:
		case REG_FULL_RESOURCE_DESCRIPTOR:
		case REG_RESOURCE_REQUIREMENTS_LIST:
		case REG_RESOURCE_LIST:
		{
			CBinaryValueDlg dlg(m_CurrentKey, item.Name, m_ReadOnly, this);
			result = dlg.DoModal() == IDOK && dlg.IsModified();
			if (result) {
				auto hItem = m_Tree.GetSelectedItem();
				auto cmd = std::make_shared<ChangeValueCommand>(
					GetFullNodePath(hItem), item.Name, item.Type, (const PVOID)dlg.GetValue().data(), (LONG)dlg.GetValue().size());
				success = m_CmdMgr.AddCommand(cmd);
				if (success) {
					cmd->SetCallback(cb);
					item.Size = (DWORD)dlg.GetValue().size();
				}
			}
			break;
		}
	}
	if (!result)
		return 0;

	if (!success) {
		DisplayError(L"Failed to change value");
	}
	else {
		item.ResetData();
		auto index = m_List.GetSelectionMark();
		m_List.RedrawItems(index, index);
		UpdateUI();
	}
	return 0;
}

void CMainFrame::SetDarkMode(bool dark) {
	WTLHelper::SwitchToMode(dark ? DarkModeKind::Dark : DarkModeKind::Light, m_hWnd);

	//
	// the find dialog is an owned top-level window (not a descendant), so it's not updated by SwitchToMode
	//
	if (m_FindDlg) {
		DarkMode::setDarkTitleBarEx(m_FindDlg, true);
		DarkMode::setChildCtrlsTheme(m_FindDlg);
		m_FindDlg.SendMessageToDescendants(WTLHelper::ThemeChangedMessage, 0, static_cast<LPARAM>(WTLHelper::DarkModeType()));
		m_FindDlg.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
	}

	auto back = dark ? DarkMode::getBackgroundColor() : ::GetSysColor(COLOR_WINDOW);
	auto text = dark ? DarkMode::getTextColor() : ::GetSysColor(COLOR_WINDOWTEXT);
	m_List.SetBkColor(back);
	m_List.SetTextBkColor(back);
	m_List.SetTextColor(text);

	m_Tree.SetBkColor(back);
	m_Tree.SetTextColor(text);

	CReBarCtrl rb(m_hWndToolBar);
	::SetWindowTheme(rb, dark ? L" " : nullptr, dark ? L"" : nullptr);
	rb.SetBkColor(dark ? back : CLR_INVALID);
	REBARBANDINFO rbi = { sizeof(rbi) };
	rbi.fMask = RBBIM_COLORS | RBBIM_CHILD;
	for (UINT i = 0; i < rb.GetBandCount(); i++) {
		if (rb.GetBandInfo(i, &rbi)) {
			ATLASSERT(rbi.hwndChild);
			rbi.clrBack = dark ? back : ::GetSysColor(COLOR_MENU);
			rbi.clrFore = dark ? text : ::GetSysColor(COLOR_WINDOWTEXT);
			rb.SetBandInfo(i, &rbi);
		}
	}

	::EnumThreadWindows(::GetCurrentThreadId(), [](auto h, auto) {
		::RedrawWindow(h, nullptr, nullptr, RDW_ERASENOW | RDW_INTERNALPAINT | RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
		return TRUE;
		}, 0);

	SetStatusText(m_StatusText);
	InitMenu(GetMenu());
	DrawMenuBar();

	m_StatusBar.SetBkColor(back);
}

HTREEITEM CMainFrame::GotoKey(const CString& path, bool knownToExist) {
	auto spath = Helpers::NormalizePath(path);
	auto hItem = TreeHelper(m_Tree).FindItem(spath[0] == L'\\' ? m_hRealReg : m_hStdReg, spath);
	if (!hItem || knownToExist) {
		auto key = Registry::OpenKey(path, KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE);
		hItem = BuildKeyPath(path, key.Get() != nullptr);
	}

	if (hItem) {
		m_Tree.SelectItem(hItem);
		m_Tree.EnsureVisible(hItem);
		m_Tree.SetFocus();
	}
	return hItem;
}

void CMainFrame::ShowBand(UINT id, bool show) {
	CReBarCtrl rb(m_hWndToolBar);
	// AddSimpleReBarBand numbers the bands from ATL_IDW_BAND_FIRST in the order they're added
	if (auto index = rb.IdToIndex(ATL_IDW_BAND_FIRST + id); index >= 0)
		rb.ShowBand(index, show);
	UpdateLayout();
}

void CMainFrame::InitLocations() {
	CMenuHandle menu = GetMenu();
	menu = menu.GetSubMenu(5);
	// Manage, Import RegEdit Favorites, separator, then the locations
	while (menu.DeleteMenu(3, MF_BYPOSITION))
		;

	if (m_Locations.GetCount() == 0) {
		const struct {
			PCWSTR name;
			PCWSTR path;
		} locations[] = {
			{ L"Services", LR"(HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services)" },
			{ L"Hardware", LR"(HKEY_LOCAL_MACHINE\System\CurrentControlSet\Enum)" },
			{ L"Device Classes", LR"(HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\Class)" },
			{ L"Hive List", LR"(HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\hivelist)" },
			{ L"Image File Execution Options", LR"(HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Image File Execution Options)" },
			{ L"Known DLLs", LR"(HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\Session Manager\KnownDLLs)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\*\shell)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\*\shellex)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\AllFileSystemObjects\ShellEx\ContextMenuHandlers)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\Folder\shell)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\Folder\shellex\ContextMenuHandlers)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\Directory\shell)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\Directory\Background\shell)" },
			{ LR"(Explorer Context Menu/HKEY_CLASSES_ROOT\Directory\Background\shellex\ContextMenuHandlers)" },
			{ L"Current Version", LR"(HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion)" },
			{ L"Current Version (32 bit)", LR"(HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Microsoft\Windows NT\CurrentVersion)" },
			{ L"Software (Current User)", LR"(HKEY_CURRENT_USER\SOFTWARE)" },
			{ L"Software (Current User) (32-bit)", LR"(HKEY_CURRENT_USER\SOFTWARE\Wow6432Node)" },
			{ L"Software (Local Machine)", LR"(HKEY_LOCAL_MACHINE\SOFTWARE)" },
			{ L"Software (Local Machine) (32-bit)", LR"(HKEY_LOCAL_MACHINE\SOFTWARE\Wow6432Node)" },
		};

		for (auto [name, path] : locations) {
			if (path == nullptr)
				path = wcschr(name, L'/') + 1;
			m_Locations.Add(name, path);
		}
	}

	// "Group/Name" goes into a Group submenu (names are sorted, so a group's names are together)
	int i = 0;
	CMenuHandle hSubMenu{ nullptr };
	CString group;
	for (auto& [name, _] : m_Locations) {
		if (ID_LOCATION_FIRST + i > ID_LOCATION_LAST)
			break;
		auto slash = name.Find(L'/');
		if (slash >= 0) {
			if (!hSubMenu || name.Left(slash).CompareNoCase(group) != 0) {
				group = name.Left(slash);
				hSubMenu.CreatePopupMenu();
				menu.AppendMenu(MF_POPUP, hSubMenu, group);
			}
			hSubMenu.AppendMenu(MF_BYPOSITION, ID_LOCATION_FIRST + i, name.Mid(slash + 1));
		}
		else {
			hSubMenu.Detach();
			menu.AppendMenu(MF_BYPOSITION, ID_LOCATION_FIRST + i, name);
		}
		i++;
	}
}

HTREEITEM CMainFrame::BuildKeyPath(const CString& path, bool accessible) {
	auto hItem = path[0] == L'\\' ? m_hRealReg : m_hStdReg;
	CString name;

	int start = path[0] == L'\\' ? 9 : 0;

	if (path.Left(2) == L"\\\\") {
		// remote Registry
		start = path.Find(L"\\", 2);
		auto remotename = path.Mid(2, start - 2);
		hItem = m_Tree.GetRootItem().GetNextSibling();
		
		while (hItem) {
			CString text;
			m_Tree.GetItemText(hItem, text);
			if (text.CompareNoCase(remotename) == 0)
				break;
			
			hItem = m_Tree.GetNextSiblingItem(hItem);
		}

		if(!hItem)
			return nullptr;
	}

	TreeHelper th(m_Tree);
	while (!(name = path.Tokenize(L"\\", start)).IsEmpty()) {
		auto hChild = th.FindChild(hItem, name);
		if (hChild) {
			hItem = hChild;
			continue;
		}
		hItem = InsertKeyItem(hItem, name, NodeType::Key | (accessible ? NodeType::None : NodeType::AccessDenied));
	}
	return hItem;
}

CTreeItem CMainFrame::AddBookmark(HTREEITEM hItem) {
	auto path = GetFullNodePath(hItem);
	int image = 4, selectedImage = 4;
	m_Tree.GetItemImage(hItem, image, selectedImage);
	return InsertKeyItem(m_hBookmarks, path, NodeType::Key | NodeType::Bookmark);
}


AppCommandCallback<DeleteKeyCommand> CMainFrame::GetDeleteKeyCommandCallback() {
	static const auto cb = [this](auto& cmd, bool execute) {
		TreeHelper th(m_Tree);
		auto real = cmd.GetPath()[0] == L'\\';
		auto hParent = th.FindItem(real ? m_hRealReg : m_hStdReg, cmd.GetPath());
		ATLASSERT(hParent);
		if (!hParent)
			return true;
		if (execute) {
			// never delete a null item: that deletes the whole tree
			if (auto hItem = th.FindChild(hParent, cmd.GetName()))
				m_Tree.DeleteItem(hItem);
		}
		else {
			//
			// create the item
			//
			auto hItem = InsertKeyItem(hParent, cmd.GetName());
		}
		return true;
	};

	return cb;
}

void CMainFrame::UpdateUI() {
	UIEnable(ID_EDIT_UNDO, !m_ReadOnly && m_CmdMgr.CanUndo());
	if (m_CmdMgr.CanUndo())
		UISetText(ID_EDIT_UNDO, L"&Undo " + m_CmdMgr.GetUndoCommand()->GetCommandName() + L"\tCtrl+Z");
	UIEnable(ID_EDIT_REDO, !m_ReadOnly && m_CmdMgr.CanRedo());
	if (m_CmdMgr.CanRedo())
		UISetText(ID_EDIT_REDO, L"&Redo " + m_CmdMgr.GetRedoCommand()->GetCommandName() + L"\tCtrl+Y");

	UIEnable(ID_VIEW_BACK, m_Navigation.CanGoBack());
	UIEnable(ID_VIEW_FORWARD, m_Navigation.CanGoForward());
	UIEnable(ID_VIEW_UP, (m_CurrentNodeType & NodeType::Key) == NodeType::Key);
	UIEnable(ID_KEY_ADDBOOKMARK, (m_CurrentNodeType & (NodeType::Key | NodeType::Bookmark | NodeType::Predefined)) == NodeType::Key);
	UIEnable(ID_DELETE_BOOKMARK, (m_CurrentNodeType & NodeType::Bookmark) == NodeType::Bookmark);

	int listItem = m_List.GetSelectionMark();
	bool listFocus = ::GetFocus() == m_List;
	bool treeFocus = ::GetFocus() == m_Tree;
	auto node = GetNodeData(m_Tree.GetSelectedItem());

	auto properKey = (node & (NodeType::Key | NodeType::Predefined | NodeType::AccessDenied)) == NodeType::Key;
	UIEnable(ID_NEW_KEY, !m_ReadOnly && (node & NodeType::Key) == NodeType::Key);
	UIEnable(ID_NEW_VOLATILEKEY, !m_ReadOnly && (node & NodeType::Key) == NodeType::Key);
	UIEnable(ID_NEW_LINK, !m_ReadOnly && (node & NodeType::Key) == NodeType::Key);
	if (treeFocus) {
		UIEnable(ID_EDIT_DELETE, !m_ReadOnly && properKey);
		UIEnable(ID_EDIT_CUT, !m_ReadOnly && properKey);
		UIEnable(ID_EDIT_RENAME, !m_ReadOnly && properKey);
		UIEnable(ID_EDIT_COPY, properKey);
		UIEnable(ID_EDIT_COPYASREGADD, (node & NodeType::Key) == NodeType::Key);
		bool allowPaste = !m_ReadOnly && !m_Clipboard.Items.empty() && (node & NodeType::Key) == NodeType::Key;
		UIEnable(ID_EDIT_PASTE, allowPaste);
		ATLTRACE(L"Allow paste: %d\n", (int)allowPaste);
		UIEnable(ID_KEY_PERMISSIONS, (node & NodeType::Key) == NodeType::Key);
		UIEnable(ID_KEY_PROPERTIES, (node & NodeType::Key) == NodeType::Key);
	}
	else if (listFocus) {
		UIEnable(ID_EDIT_DELETE, !m_ReadOnly && listItem >= 0);
		UIEnable(ID_EDIT_CUT, !m_ReadOnly && listItem >= 0);
		UIEnable(ID_EDIT_COPY, listItem >= 0);
		UIEnable(ID_EDIT_COPYASREGADD, listItem >= 0 && m_Items[listItem].Type != REG_KEY_UP);
		UIEnable(ID_KEY_PERMISSIONS, listItem >= 0 && m_Items[listItem].Key && m_Items[listItem].Type != REG_KEY_UP);
		UIEnable(ID_EDIT_RENAME, !m_ReadOnly && listItem >= 0);
		UIEnable(ID_EDIT_PASTE, !m_Clipboard.Items.empty());
		UIEnable(ID_KEY_PROPERTIES, listItem >= 0 && m_Items[listItem].Type != REG_KEY_UP);
	}
	else {
		UIEnable(ID_KEY_PERMISSIONS, FALSE);
		UIEnable(ID_KEY_PROPERTIES, FALSE);
	}
	UIEnable(ID_FILE_DISCONNECT, node == NodeType::RemoteRegistry);
	UIEnable(ID_KEY_JUMPTOHIVEFILE, (GetNodeData(m_Tree.GetSelectedItem()) & NodeType::Hive) == NodeType::Hive);

	for (auto id = ID_NEW_DWORDVALUE; id <= ID_NEW_BINARYVALUE; id++)
		UIEnable(id, !m_ReadOnly);
	UIEnable(ID_FILE_IMPORT, !m_ReadOnly);
	UIEnable(ID_SEARCH_FINDNEXT, m_FindDlg.IsFindNextAvailable());
	UIEnable(ID_SEARCH_FINDPREVIOUS, m_FindDlg.IsFindPreviousAvailable());
}

void CMainFrame::UpdateFilter() {
	CString stext(m_QuickFilterText);
	stext.MakeLower();
	if (stext.IsEmpty())
		m_Items.Filter(nullptr);
	else {
		auto filter = [&](auto& item, size_t index) {
			if (index == 0 && AppSettings::Get().ShowKeysInList())
				return true;

			CString sname(item.Name);
			sname.MakeLower();
			if (sname.Find(stext) >= 0)
				return true;

			return false;
		};
		m_Items.Filter(filter);
	}
}

void CMainFrame::UpdateList(bool newLocation) {
	// watch the key now shown (if auto refresh is on); the list has early returns
	auto updateWatch = wil::scope_exit([this] { UpdateWatch(); });

	m_Items.clear();
	m_List.SetItemCount(0);

	auto hItem = m_Tree.GetSelectedItem();
	m_CurrentNodeType = GetNodeData(hItem);
	m_CurrentPath = GetFullNodePath(hItem);
	if (newLocation || m_NewLocation)
		m_Navigation.Add(hItem);
	m_NewLocation = false;
	auto& path = m_CurrentPath;
	AppSettings::Get().LastKey((PCWSTR)path);

	SetStatusText(path);

	m_AddressBar.SetWindowText(path);
	int image;
	m_Tree.GetItemImage(hItem, image, image);
	m_StatusBar.SetText((int)StatusPane::Icon, L"", SBT_NOBORDERS);
	m_StatusBar.SetIcon((int)StatusPane::Icon, m_Tree.GetImageList(TVSIL_NORMAL).GetIcon(image));

	m_CurrentKey.Close();

	if (hItem == m_hLocalRoot)
		return;

	if (hItem == m_hRealReg)
		m_CurrentKey.Attach(Registry::OpenRealRegistryKey());

	if (AppSettings::Get().ShowKeysInList() && (hItem == m_hStdReg || hItem == m_hRealReg || (GetNodeData(hItem) & NodeType::RemoteRegistry) == NodeType::RemoteRegistry)) {
		// special case for root of registry
		for (hItem = m_Tree.GetChildItem(hItem); hItem; hItem = m_Tree.GetNextSiblingItem(hItem)) {
			RegistryItem item;
			CString name;
			m_Tree.GetItemText(hItem, name);
			item.Name = name;
			if (m_CurrentPath[0] == L'\\')
				name = m_CurrentPath + L"\\" + name;
			auto key = Registry::OpenKey(name, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
			if (key) {
				Registry::GetSubKeyCount(key.Get(), nullptr, &item.TimeStamp);
			}
			item.Key = true;
			item.Type = REG_KEY;
			m_Items.push_back(std::move(item));
		}
		m_List.SetItemCount(static_cast<int>(m_Items.size()));
		DoSort(GetSortInfo(m_List));

		return;
	}

	if (!m_CurrentPath.IsEmpty()) {
		m_CurrentKey = Registry::OpenKey(m_CurrentPath, KEY_QUERY_VALUE | (AppSettings::Get().ShowKeysInList() ? KEY_ENUMERATE_SUB_KEYS : 0));
		ATLASSERT(m_CurrentKey.IsValid());
	}

	if (AppSettings::Get().ShowKeysInList()) {
		//
		// insert up directory
		//
		RegistryItem up;
		up.Name = L"..";
		up.Type = REG_KEY_UP;
		up.Key = true;
		m_Items.push_back(up);

		if (m_CurrentKey) {
			Registry::EnumSubKeys(m_CurrentKey.Get(), [&](auto name, const auto& ft) {
				RegistryItem item;
				item.Name = name;
				item.TimeStamp = ft;
				item.Key = true;
				item.Type = REG_KEY;
				m_Items.push_back(std::move(item));
				return true;
				});
		}
	}

	if (m_CurrentKey) {
		Registry::EnumKeyValues(m_CurrentKey.Get(), [&](auto type, auto name, auto size) {
			RegistryItem item;
			item.Name = name;
			item.Type = type;
			item.Size = size;
			m_Items.push_back(item);
			return true;
			});
	}

	auto parentPath = GetFullParentNodePath(hItem);
	if (!parentPath.IsEmpty()) {
		auto temp = Registry::OpenKey(parentPath, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
		if (temp) {
			CString name, linkPath;
			m_Tree.GetItemText(hItem, name);
			if (Registry::IsKeyLink(temp.Get(), name, linkPath)) {
				RegistryItem item;
				item.Name = L"SymbolicLinkName";
				item.Type = REG_LINK;
				item.Size = (linkPath.GetLength() + 1) * sizeof(WCHAR);
				item.Value = linkPath;
				m_Items.push_back(item);
			}
		}
	}

	UpdateFilter();
	m_List.SetItemCount(static_cast<int>(m_Items.size()));
	DoSort(GetSortInfo(m_List));
	m_List.RedrawItems(m_List.GetTopIndex(), m_List.GetTopIndex() + m_List.GetCountPerPage());
}

LRESULT CMainFrame::OnGotoHive(WORD wNotifyCode, WORD wID, HWND hWndCtl, BOOL& bHandled) {
	auto path = GetCurrentKeyPath();
	CString currentHive = path.Mid(0, path.Find(L"\\", 0));
	CString destinationHive = L"";

	if (wID == ID_GOTOHIVE_CURRENTUSER) {
		destinationHive = L"HKEY_CURRENT_USER";
	}
	else if (wID == ID_GOTOHIVE_LOCALMACHINE) {
		destinationHive = L"HKEY_LOCAL_MACHINE";
	}
	else {
		ATLASSERT(wID == ID_GOTOHIVE_CLASSESROOT);
		destinationHive = L"HKEY_CLASSES_ROOT";
	}

	if (currentHive == L"HKEY_CLASSES_ROOT" && (destinationHive == L"HKEY_CURRENT_USER" || destinationHive == L"HKEY_LOCAL_MACHINE")) {
		destinationHive += L"\\SOFTWARE\\CLASSES";
	}

	if (destinationHive == L"HKEY_CLASSES_ROOT" && (currentHive == L"HKEY_CURRENT_USER" || currentHive == L"HKEY_LOCAL_MACHINE")) {
		currentHive += L"\\SOFTWARE\\CLASSES";
	}

	path = destinationHive + path.Mid(currentHive.GetLength());
	if (currentHive != destinationHive) {
		GotoKey(path, false);
	}

	return 0;
}
